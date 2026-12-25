/* Separate ordinary indexed/depth/textured diagnostic; NOT the game or strict P5 runtime. */
#include "ordinary_surface.h"
#include "gx_surface_shaders.h"
#include <deko3d.h>
#include <switch.h>
#include <stdint.h>
#include <string.h>

#define WIDTH 1280u
#define HEIGHT 720u
#define NIMG 2u /* swapchain only */
#define NIMAGE 4u /* 2 color, shared depth, texture */
#define NCMD 3u /* 2 draw lists plus one upload */
#define TEX 64u
#define TEX_BYTES (TEX*TEX*4u)
#define UBO_OFF 0u
#define VERT_OFF 256u
#define INDEX_OFF 512u
#define IMAGE_DESC_OFF 544u
#define SAMPLER_DESC_OFF 576u
#define SMALL 65536u
#define MAX_IMAGE (8u*1024u*1024u)
#define MAX_FRAMES 600u
#define WAIT_NS INT64_C(50000000)
#define WAIT_COUNT 20u
enum { IMAGE0,IMAGE1,DEPTH,TEXTURE,VCODE,FCODE,DATA,STAGING,CMD0,CMD1,UPLOADCMD,NBLOCK };
enum { UPLOAD=2 };
_Static_assert(NIMAGE==VCODE&&NCMD==UPLOAD+1&&TEX_BYTES<=SMALL,"owned inventory");
_Static_assert(UBO_OFF%DK_UNIFORM_BUF_ALIGNMENT==0&&IMAGE_DESC_OFF%DK_IMAGE_DESCRIPTOR_ALIGNMENT==0&&SAMPLER_DESC_OFF%DK_SAMPLER_DESCRIPTOR_ALIGNMENT==0,"descriptor and uniform offsets");
_Static_assert(sizeof(DkImageDescriptor)==32&&sizeof(DkSamplerDescriptor)==32,"public descriptor size");
_Static_assert(DK_MEMBLOCK_ALIGNMENT==4096&&DK_UNIFORM_BUF_ALIGNMENT==256&&DK_SHADER_CODE_ALIGNMENT==256&&DK_SHADER_CODE_UNUSABLE_SIZE==0x400,"pinned public deko3d contract");
_Static_assert(SMALL%DK_MEMBLOCK_ALIGNMENT==0&&SMALL%DK_CMDMEM_ALIGNMENT==0,"own allocations");
_Static_assert(sizeof(float)==4&&sizeof(DkVtxAttribState)==4&&sizeof(DkVtxBufferState)==8,"own reflected vertex layout");
struct Block {
    DkMemBlock handle; void *cpu; DkGpuAddr gpu; uint32_t bytes;
};
struct Native {
    DkDevice dev; DkQueue queue; DkSwapchain chain;
    DkImage image[NIMAGE];DkShader vs,fs;
    struct Block block[NBLOCK];DkCmdBuf cmd[NCMD];DkCmdList list[NCMD];
    DkFence fence,drain,upload_fence;
    Handle owner;Thread *thread;uint32_t image_align[NIMAGE],upload_done;
    uint32_t slot,attempted,present_calls,polls,acquired;GxSurfacePhase phase;
};
/* Separate ordinary homebrew proof, NOT a strict P5 runtime admission.
 * Own data/code/commands immutable after prepare; one frame outstanding.
 * Only a fully normal, healthy lifecycle may invoke the documented cleanup. */
static struct Native g;
static GxSurfaceResult fault(void){g.phase=GX_SURFACE_FAULT;return GX_SURFACE_QUARANTINED;}
static int owner(void){return g.attempted&&g.thread==threadGetSelf()&&g.owner==threadGetCurHandle();}
static int healthy(void){return g.queue&&g.chain&&!dkQueueIsInErrorState(g.queue);}
static int extent(uint64_t a,uint64_t n,uint32_t align){
    return a&&a!=DK_GPU_ADDR_INVALID&&n&&align&&!(align&(align-1))&&!(a&(align-1))&&a<=UINT64_MAX-n;
}
static int separate(uint64_t a,uint64_t n,uint64_t b,uint64_t m){return a+n<=b||b+m<=a;}
static int block_size(uint64_t layout,uint32_t minimum,uint32_t cap,uint32_t align,uint32_t*out){
    if(layout<minimum||layout>cap||!align||(align&(align-1))||align>cap)return 0;
    uint32_t unit=align>SMALL?align:SMALL; /* conservative 64 KiB backing rounding */
    if(layout>UINT64_MAX-(unit-1u))return 0;
    uint64_t n=(layout+unit-1u)&~(uint64_t)(unit-1u);
    if(!n||n>cap||n>UINT32_MAX)return 0;
    *out=(uint32_t)n;return 1;
}
/* Query only our own exposed CPU allocation; no raw ioctl, no mapping changes.
 * Reject missing uncached observation, borrowed/IPC/locked memory, wrong
 * permissions or incomplete queried span. This is not GPU mapping attestation. */
static int mapped_uncached(const struct Block*b){
    if(!extent((uintptr_t)b->cpu,b->bytes,DK_MEMBLOCK_ALIGNMENT))return 0;
    MemoryInfo q={0};uint32_t page=0;
    Result r=svcQueryMemory(&q,&page,(uintptr_t)b->cpu);
    if(R_FAILED(r)||q.perm!=Perm_Rw||!(q.attr&MemAttr_IsUncached)||
        (q.attr&~(MemAttr_IsUncached|MemAttr_IsDeviceMapped))!=0||
        !q.size||q.addr>UINT64_MAX-q.size)return 0;
    const uint64_t a=(uintptr_t)b->cpu;
    return a>=q.addr&&a+b->bytes<=q.addr+q.size;
}
static int alloc_block(uint32_t idx,uint32_t bytes,uint32_t flags){
    struct Block*b=&g.block[idx];DkMemBlockMaker m;
    dkMemBlockMakerDefaults(&m,g.dev,bytes);m.flags=flags;
    b->handle=dkMemBlockCreate(&m);if(!b->handle)return 0;
    b->bytes=dkMemBlockGetSize(b->handle);if(b->bytes!=bytes)return 0;
    b->cpu=dkMemBlockGetCpuAddr(b->handle);b->gpu=dkMemBlockGetGpuAddr(b->handle);
    if(!extent(b->gpu,b->bytes,DK_MEMBLOCK_ALIGNMENT))return 0;
    if(idx>=VCODE&&!mapped_uncached(b))return 0;
    if(idx<VCODE&&b->cpu)return 0; /* GPU-only image storage */
    return 1;
}
static int distinct_blocks(void){
    for(uint32_t i=0;i<NBLOCK;i++){
        const struct Block*a=&g.block[i];
        if(!a->handle||!extent(a->gpu,a->bytes,DK_MEMBLOCK_ALIGNMENT))return 0;
        for(uint32_t j=0;j<i;j++){
            const struct Block*b=&g.block[j];
            if(a->handle==b->handle||!separate(a->gpu,a->bytes,b->gpu,b->bytes))return 0;
            if(a->cpu&&b->cpu&&!separate((uintptr_t)a->cpu,a->bytes,(uintptr_t)b->cpu,b->bytes))return 0;
        }
    }
    /* Image GPU virtual addresses can be distinct tiled mappings. Verify those
       actual returned ranges against every other exposed GPU interval. */
    for(uint32_t i=0;i<NIMAGE;i++){
        DkGpuAddr a=dkImageGetGpuAddr(&g.image[i]);
        if(!extent(a,g.block[i].bytes,g.image_align[i]))return 0;
        for(uint32_t j=0;j<NBLOCK;j++){
            if(j==i)continue;
            if(!separate(a,g.block[i].bytes,g.block[j].gpu,g.block[j].bytes))return 0;
        }
        for(uint32_t j=0;j<i;j++)
            if(!separate(a,g.block[i].bytes,dkImageGetGpuAddr(&g.image[j]),g.block[j].bytes))return 0;
    }
    return 1;
}
static void barrier_cpu(void){__asm__ volatile("dsb sy" ::: "memory");}
/* Build input is the exact own, already compiler-verified UAM pair. We do not
 * accept arbitrary shader data. Separate control (read-only ELF) and code
 * storage. Code memory has required unused tail. */
static int shader_load(DkShader*s,const struct Block*b,const uint8_t*dksh,DkStage stage){
    if(!mapped_uncached(b)||b->bytes<512u+DK_SHADER_CODE_UNUSABLE_SIZE)return 0;
    memset(b->cpu,0,b->bytes);memcpy(b->cpu,dksh+256,512);barrier_cpu();
    DkShaderMaker m;dkShaderMakerDefaults(&m,b->handle,0);m.control=dksh;
    dkShaderInitialize(s,&m);
    return dkShaderIsValid(s)&&dkShaderGetStage(s)==stage;
}
/* Column-major orthographic transform with shear/rotation-like XY mixing and Z.
 * In overlap, front depth is lower than back depth for all x/y in both planes.
 * Front drawn first; rear drawn last, hence overlap exercises depth rejection. */
static const float transform[16]={
    0.80f,-0.14f,0.12f,0.0f, 0.18f,0.88f,0.08f,0.0f,
    0.10f,0.08f,0.65f,0.0f, 0.0f,0.0f,0.20f,1.0f
};
struct Vertex {float p[3],uv[2],tint[3];};
static const struct Vertex vertices[8]={
    {{-0.65f,-0.50f,0.12f},{0,0},{1.0f,0.55f,0.28f}},
    {{ 0.35f,-0.50f,0.12f},{1,0},{1.0f,0.55f,0.28f}},
    {{ 0.35f, 0.60f,0.12f},{1,1},{1.0f,0.55f,0.28f}},
    {{-0.65f, 0.60f,0.12f},{0,1},{1.0f,0.55f,0.28f}},
    {{-0.35f,-0.70f,0.62f},{0,0},{0.28f,0.80f,1.0f}},
    {{ 0.80f,-0.70f,0.62f},{1,0},{0.28f,0.80f,1.0f}},
    {{ 0.80f, 0.45f,0.62f},{1,1},{0.28f,0.80f,1.0f}},
    {{-0.35f, 0.45f,0.62f},{0,1},{0.28f,0.80f,1.0f}}
};
static const uint16_t indices[12]={0,1,2,0,2,3,4,5,6,4,6,7};
_Static_assert(sizeof(transform)==64&&sizeof(struct Vertex)==32&&sizeof(vertices)==256&&sizeof(indices)==24,"reflected own layout");
_Static_assert(UBO_OFF+sizeof(transform)<=VERT_OFF&&VERT_OFF+sizeof(vertices)<=INDEX_OFF&&INDEX_OFF+sizeof(indices)<=IMAGE_DESC_OFF&&IMAGE_DESC_OFF+sizeof(DkImageDescriptor)<=SAMPLER_DESC_OFF&&SAMPLER_DESC_OFF+sizeof(DkSamplerDescriptor)<=SMALL,"non-overlapping data spans");
static int prepare_data(void){
    const struct Block*b=&g.block[DATA],*st=&g.block[STAGING];
    if(!mapped_uncached(b)||!mapped_uncached(st))return 0;
    memset(b->cpu,0,b->bytes);memset(st->cpu,0,st->bytes);
    memcpy((uint8_t*)b->cpu+UBO_OFF,transform,sizeof transform);
    memcpy((uint8_t*)b->cpu+VERT_OFF,vertices,sizeof vertices);
    memcpy((uint8_t*)b->cpu+INDEX_OFF,indices,sizeof indices);
    /* Entire 64x64 RGBA8 staging texture generated locally. 8x8 checker,
       per-axis gradient, opaque alpha; no file/asset input. */
    uint8_t*p=st->cpu;
    for(uint32_t y=0;y<TEX;y++)for(uint32_t x=0;x<TEX;x++){
        uint32_t k=4*(y*TEX+x),base=((x/8u)^(y/8u))&1u?192u:64u;
        p[k]=(uint8_t)(base+x);p[k+1]=(uint8_t)(base+y);
        p[k+2]=(uint8_t)(base+((x+y)/2u));p[k+3]=255;
    }
    DkImageView view;dkImageViewDefaults(&view,&g.image[TEXTURE]);
    DkImageDescriptor id;dkImageDescriptorInitialize(&id,&view,false,false);
    DkSampler samp;dkSamplerDefaults(&samp);
    samp.minFilter=DkFilter_Nearest;samp.magFilter=DkFilter_Nearest;samp.mipFilter=DkMipFilter_None;
    samp.wrapMode[0]=samp.wrapMode[1]=samp.wrapMode[2]=DkWrapMode_ClampToEdge;
    samp.lodClampMax=0.0f;
    DkSamplerDescriptor sd;dkSamplerDescriptorInitialize(&sd,&samp);
    memcpy((uint8_t*)b->cpu+IMAGE_DESC_OFF,&id,sizeof id);
    memcpy((uint8_t*)b->cpu+SAMPLER_DESC_OFF,&sd,sizeof sd);
    barrier_cpu();return 1;
}
static DkCmdBuf make_commands(uint32_t slot,uint32_t block){
    if(slot>=NCMD||block>=NBLOCK||!mapped_uncached(&g.block[block]))return NULL;
    DkCmdBufMaker m;dkCmdBufMakerDefaults(&m,g.dev);
    DkCmdBuf c=dkCmdBufCreate(&m);if(!c)return NULL;
    g.cmd[slot]=c;dkCmdBufAddMemory(c,g.block[block].handle,0,SMALL);
    return c;
}
static int record_upload(void){
    if(!mapped_uncached(&g.block[STAGING]))return 0;
    DkCmdBuf c=make_commands(UPLOAD,UPLOADCMD);if(!c)return 0;
    const DkCopyBuf src={.addr=g.block[STAGING].gpu,.rowLength=TEX*4u,.imageHeight=TEX_BYTES};
    DkImageView dst;dkImageViewDefaults(&dst,&g.image[TEXTURE]);
    const DkImageRect rect={0,0,0,TEX,TEX,1};
    dkCmdBufBarrier(c,DkBarrier_Full,DkInvalidateFlags_L2Cache);
    dkCmdBufCopyBufferToImage(c,&src,&dst,&rect,0);
    dkCmdBufBarrier(c,DkBarrier_Full,DkInvalidateFlags_L2Cache|DkInvalidateFlags_Image|DkInvalidateFlags_Descriptors);
    g.list[UPLOAD]=dkCmdBufFinishList(c);barrier_cpu();return g.list[UPLOAD]!=0;
}
static __attribute__((noinline)) int upload_once(void){
    if(g.upload_done||!healthy()||!g.list[UPLOAD])return 0;
    dkQueueSubmitCommands(g.queue,g.list[UPLOAD]);if(!healthy())return 0;
    dkQueueSignalFence(g.queue,&g.upload_fence,true);if(!healthy())return 0;
    dkQueueFlush(g.queue);if(!healthy())return 0;
    for(uint32_t i=0;i<WAIT_COUNT;i++){
        DkResult r=dkFenceWait(&g.upload_fence,WAIT_NS);
        if(!healthy())return 0;
        if(r==DkResult_Success){g.upload_done=1;return 1;}
        if(r!=DkResult_Timeout)return 0;
    }
    return 0; /* ambiguous; never draw or normal cleanup */
}
static int record_surface(uint32_t i){
    if(i>=NIMG)return 0;
    const struct Block*cmb=&g.block[CMD0+i],*data=&g.block[DATA];
    if(!mapped_uncached(cmb)||!mapped_uncached(data))return 0;
    DkCmdBuf c=make_commands(i,CMD0+i);if(!c)return 0;
    DkImageView view,zview;
    dkImageViewDefaults(&view,&g.image[i]);dkImageViewDefaults(&zview,&g.image[DEPTH]);
    const DkImageView*target[1]={&view};const DkShader*sh[2]={&g.vs,&g.fs};
    DkViewport viewport={0,0,(float)WIDTH,(float)HEIGHT,0,1};
    DkScissor scissor={0,0,WIDTH,HEIGHT};
    DkRasterizerState raster={0};dkRasterizerStateDefaults(&raster);raster.cullMode=DkFace_None;
    DkColorState color={0};dkColorStateDefaults(&color);
    DkColorWriteState write={0};dkColorWriteStateDefaults(&write);write.masks=0;dkColorWriteStateSetMask(&write,0,DkColorMask_RGBA);
    DkDepthStencilState depth={0};dkDepthStencilStateDefaults(&depth);depth.depthTestEnable=true;depth.depthWriteEnable=true;depth.depthCompareOp=DkCompareOp_Less;
    DkMultisampleState ms={0};dkMultisampleStateDefaults(&ms);
    const DkVtxAttribState attrs[3]={
        {.bufferId=0,.offset=0,.size=DkVtxAttribSize_3x32,.type=DkVtxAttribType_Float},
        {.bufferId=0,.offset=12,.size=DkVtxAttribSize_2x32,.type=DkVtxAttribType_Float},
        {.bufferId=0,.offset=20,.size=DkVtxAttribSize_3x32,.type=DkVtxAttribType_Float}};
    const DkVtxBufferState stride={sizeof(struct Vertex),0};
    const DkBufExtents ub0={data->gpu+UBO_OFF,256},vb={data->gpu+VERT_OFF,sizeof(vertices)};
    const DkResHandle handle=dkMakeTextureHandle(0,0);
    const float bg[4]={0.035f,0.055f,0.09f,1.0f};
    dkCmdBufBarrier(c,DkBarrier_Full,DkInvalidateFlags_Shader|DkInvalidateFlags_L2Cache|DkInvalidateFlags_Image|DkInvalidateFlags_Descriptors|DkInvalidateFlags_Zcull);
    dkCmdBufBindRenderTargets(c,target,1,&zview);
    dkCmdBufSetViewports(c,0,&viewport,1);dkCmdBufSetScissors(c,0,&scissor,1);
    dkCmdBufBindRasterizerState(c,&raster);dkCmdBufBindColorState(c,&color);
    dkCmdBufBindColorWriteState(c,&write);dkCmdBufBindDepthStencilState(c,&depth);dkCmdBufBindMultisampleState(c,&ms);
    dkCmdBufClearColor(c,0,DkColorMask_RGBA,bg);
    dkCmdBufClearDepthStencil(c,true,1.0f,0,0);
    dkCmdBufBindShaders(c,DkStageFlag_GraphicsMask,sh,2);
    dkCmdBufBindUniformBuffers(c,DkStage_Vertex,0,&ub0,1);
    dkCmdBufBindImageDescriptorSet(c,data->gpu+IMAGE_DESC_OFF,1);
    dkCmdBufBindSamplerDescriptorSet(c,data->gpu+SAMPLER_DESC_OFF,1);
    dkCmdBufBindTextures(c,DkStage_Fragment,0,&handle,1);
    dkCmdBufBindVtxAttribState(c,attrs,3);dkCmdBufBindVtxBufferState(c,&stride,1);dkCmdBufBindVtxBuffers(c,0,&vb,1);
    dkCmdBufBindIdxBuffer(c,DkIdxFormat_Uint16,data->gpu+INDEX_OFF);
    dkCmdBufSetPrimitiveRestart(c,false,0);
    dkCmdBufDrawIndexed(c,DkPrimitive_Triangles,6,1,0,0,0);
    dkCmdBufDrawIndexed(c,DkPrimitive_Triangles,6,1,6,0,0);
    dkCmdBufBarrier(c,DkBarrier_Full,0);
    g.list[i]=dkCmdBufFinishList(c);barrier_cpu();return g.list[i]!=0;
}
static int prepare_native(NWindow*w){
    DkDeviceMaker dm;dkDeviceMakerDefaults(&dm);g.dev=dkDeviceCreate(&dm);if(!g.dev)return 0;
    DkImageLayout layout[NIMAGE];uint32_t size[NIMAGE];uint64_t budget=(NBLOCK-NIMAGE)*(uint64_t)SMALL;
    for(uint32_t i=0;i<NIMAGE;i++){
        DkImageLayoutMaker lm;dkImageLayoutMakerDefaults(&lm,g.dev);
        lm.format=i==DEPTH?DkImageFormat_ZF32:DkImageFormat_RGBA8_Unorm;
        lm.flags=i<NIMG?DkImageFlags_UsageRender|DkImageFlags_UsagePresent:i==DEPTH?DkImageFlags_UsageRender:0u;
        lm.dimensions[0]=i==TEXTURE?TEX:WIDTH;lm.dimensions[1]=i==TEXTURE?TEX:HEIGHT;lm.dimensions[2]=1;
        uint32_t format=dkImageFormatGetFlags(lm.format);
        if((format&lm.flags)!=lm.flags||(i==DEPTH&&!(format&DkImageFormatFlags_IsDepth)))return 0;
        dkImageLayoutInitialize(&layout[i],&lm);
        g.image_align[i]=dkImageLayoutGetAlignment(&layout[i]);
        uint32_t minimum=lm.dimensions[0]*lm.dimensions[1]*4u;
        if(!block_size(dkImageLayoutGetSize(&layout[i]),minimum,i==TEXTURE?SMALL:MAX_IMAGE,g.image_align[i],&size[i]))return 0;
        budget+=size[i];
    }
    if(budget>3u*(uint64_t)MAX_IMAGE+8u*(uint64_t)SMALL)return 0;
    for(uint32_t i=0;i<NIMAGE;i++){
        if(!alloc_block(i,size[i],DkMemBlockFlags_GpuCached|DkMemBlockFlags_Image))return 0;
        dkImageInitialize(&g.image[i],&layout[i],g.block[i].handle,0);
    }
    for(uint32_t i=VCODE;i<NBLOCK;i++){
        const uint32_t flags=DkMemBlockFlags_CpuUncached|DkMemBlockFlags_GpuCached|(i==VCODE||i==FCODE?DkMemBlockFlags_Code:0u);
        if(!alloc_block(i,SMALL,flags))return 0;
    }
    if(!distinct_blocks()||!shader_load(&g.vs,&g.block[VCODE],own_vert,DkStage_Vertex)||
        !shader_load(&g.fs,&g.block[FCODE],own_frag,DkStage_Fragment)||!prepare_data()||!record_upload())return 0;
    for(uint32_t i=0;i<NIMG;i++)if(!record_surface(i))return 0;
    /* All lists remain immutable (and separately backed) for entire lifetime. */
    for(uint32_t i=0;i<NCMD;i++)for(uint32_t j=0;j<i;j++)if(g.cmd[i]==g.cmd[j]||g.list[i]==g.list[j])return 0;
    for(uint32_t i=VCODE;i<NBLOCK;i++)if(!mapped_uncached(&g.block[i]))return 0;
    barrier_cpu();
    /* Ordinary public API continuation per official sample. A successful
       return is NOT attestation of every internal GPU mapping. */
    DkQueueMaker qm;dkQueueMakerDefaults(&qm,g.dev);qm.flags=DkQueueFlags_Graphics;
    g.queue=dkQueueCreate(&qm);if(!g.queue||dkQueueIsInErrorState(g.queue))return 0;
    const DkImage*images[NIMG]={&g.image[0],&g.image[1]};
    DkSwapchainMaker sm;dkSwapchainMakerDefaults(&sm,g.dev,w,images,NIMG);
    g.chain=dkSwapchainCreate(&sm);return healthy()&&upload_once();
}
static GxSurfaceResult open_graphics(void){
    if(g.attempted||appletGetAppletType()!=AppletType_Application)return GX_SURFACE_REFUSED;
    NWindow*w=nwindowGetDefault();Handle me=threadGetCurHandle();Thread*self=threadGetSelf();
    if(!w||!nwindowIsValid(w)||!me||!self)return GX_SURFACE_REFUSED;
    g.owner=me;g.thread=self;g.attempted=1;g.phase=GX_SURFACE_OPENING;
    if(!prepare_native(w))return fault();
    g.phase=GX_SURFACE_IDLE;return GX_SURFACE_OK;
}
static GxSurfaceResult submit_frame(void){
    if(!owner()||g.phase!=GX_SURFACE_IDLE||g.acquired||!g.upload_done||g.present_calls>=MAX_FRAMES)return GX_SURFACE_REFUSED;
    if(!healthy())return fault();
    g.phase=GX_SURFACE_ACQUIRING;int slot=dkQueueAcquireImage(g.queue,g.chain);
    if(slot<0||(uint32_t)slot>=NIMG||!healthy()||!g.list[slot])return fault();
    g.slot=(uint32_t)slot;g.acquired=1;g.polls=0;
    dkQueueSubmitCommands(g.queue,g.list[g.slot]);if(!healthy())return fault();
    dkQueueSignalFence(g.queue,&g.fence,true);if(!healthy())return fault();
    dkQueueFlush(g.queue);if(!healthy())return fault();
    g.phase=GX_SURFACE_IN_FLIGHT;return GX_SURFACE_OK;
}
static GxSurfaceResult poll_frame(void){
    if(!owner()||g.phase!=GX_SURFACE_IN_FLIGHT||!g.acquired)return GX_SURFACE_REFUSED;
    if(!healthy()||g.polls>=WAIT_COUNT)return fault();
    g.polls++;DkResult r=dkFenceWait(&g.fence,WAIT_NS);if(!healthy())return fault();
    if(r==DkResult_Timeout)return g.polls==WAIT_COUNT?fault():GX_SURFACE_TIMEOUT;
    if(r!=DkResult_Success)return fault();
    g.phase=GX_SURFACE_READY;return GX_SURFACE_OK;
}
static GxSurfaceResult present_frame(void){
    if(!owner()||g.phase!=GX_SURFACE_READY||!g.acquired||g.slot>=NIMG)return GX_SURFACE_REFUSED;
    if(!healthy())return fault();
    dkQueuePresentImage(g.queue,g.chain,(int)g.slot);if(!healthy())return fault();
    g.acquired=0;g.present_calls++;g.phase=GX_SURFACE_IDLE;return GX_SURFACE_OK; /* API returned, not displayed frame attestation */
}
static GxSurfaceResult begin_retire(void){
    if(!owner()||g.phase!=GX_SURFACE_IDLE||g.acquired)return GX_SURFACE_REFUSED;
    if(!healthy())return fault();
    dkQueueSignalFence(g.queue,&g.drain,true);if(!healthy())return fault();
    dkQueueFlush(g.queue);if(!healthy())return fault();
    g.polls=0;g.phase=GX_SURFACE_DRAIN_PENDING;return GX_SURFACE_OK;
}
static GxSurfaceResult poll_retire(void){
    if(!owner()||g.phase!=GX_SURFACE_DRAIN_PENDING)return GX_SURFACE_REFUSED;
    if(!healthy()||g.polls>=WAIT_COUNT)return fault();
    g.polls++;DkResult r=dkFenceWait(&g.drain,WAIT_NS);if(!healthy())return fault();
    if(r==DkResult_Timeout)return g.polls==WAIT_COUNT?fault():GX_SURFACE_TIMEOUT;
    if(r!=DkResult_Success)return fault();
    g.phase=GX_SURFACE_GPU_FENCE_DONE_WINDOW_OWNS;return GX_SURFACE_OK;
}

/* Documented standard libnx diagnostic abort; no retry or normal loader
 * return after a possibly partial/ambiguous native operation. This is not
 * evidence of compositor/GPU release or an error-recovery mechanism.
 * The pinned deko3d release also calls diagAbortWithResult on DK_ERROR. */
static NX_NORETURN void abnormal(uint32_t description){
    g.phase=GX_SURFACE_FAULT;
    diagAbortWithResult(MAKERESULT(Module_Libnx,description));
}
static int full_inventory(void){
    if(!owner()||!g.dev||!g.queue||!g.chain||g.acquired||!g.upload_done)return 0;
    for(uint32_t i=0;i<NBLOCK;i++)if(!g.block[i].handle)return 0;
    for(uint32_t i=0;i<NCMD;i++)if(!g.cmd[i]||!g.list[i])return 0;
    return 1;
}
static void forget_block_after_normal_destroy(uint32_t i){
    dkMemBlockDestroy(g.block[i].handle);
    /* Recorded API return and relinquishment of our handle only. */
    g.block[i]=(struct Block){0};
}
/* Normal documented cleanup order (official deko_basic), entered only after
 * positive fresh retirement-fence observation with no acquired image and a
 * healthy graphics queue. No invocation on partial create, timeout or queue
 * fault. WaitIdle/Destroy are conventional synchronous APIs and may block
 * on a late fault; no hidden NvMap/compositor result is asserted. */
static __attribute__((noinline)) void normal_cleanup(void){
    if(g.phase!=GX_SURFACE_GPU_FENCE_DONE_WINDOW_OWNS||!full_inventory()||!healthy())
        abnormal(LibnxError_BadGfxEventWait);
    g.phase=GX_SURFACE_NORMAL_CLOSING;
    dkQueueWaitIdle(g.queue);
    if(!healthy())abnormal(LibnxError_BadGfxEventWait);
    dkQueueDestroy(g.queue);g.queue=NULL;
    for(uint32_t i=0;i<NCMD;i++){
        dkCmdBufDestroy(g.cmd[i]);g.cmd[i]=NULL;g.list[i]=0;
    }
    forget_block_after_normal_destroy(UPLOADCMD);
    forget_block_after_normal_destroy(CMD1);
    forget_block_after_normal_destroy(CMD0);
    forget_block_after_normal_destroy(STAGING);
    forget_block_after_normal_destroy(DATA);
    forget_block_after_normal_destroy(FCODE);
    forget_block_after_normal_destroy(VCODE);
    forget_block_after_normal_destroy(TEXTURE);
    forget_block_after_normal_destroy(DEPTH);
    /* Per official ordinary normal API sequence, chain before backing images. */
    dkSwapchainDestroy(g.chain);g.chain=NULL;
    forget_block_after_normal_destroy(IMAGE1);
    forget_block_after_normal_destroy(IMAGE0);
    dkDeviceDestroy(g.dev);g.dev=NULL;
    g.phase=GX_SURFACE_NORMAL_CLOSED;
}
static __attribute__((noinline)) void draw_one(void){
    if(submit_frame()!=GX_SURFACE_OK)abnormal(LibnxError_BadGfxDequeueBuffer);
    GxSurfaceResult r;
    do r=poll_frame();while(r==GX_SURFACE_TIMEOUT);
    if(r!=GX_SURFACE_OK)abnormal(LibnxError_BadGfxEventWait);
    if(present_frame()!=GX_SURFACE_OK)abnormal(LibnxError_BadGfxQueueBuffer);
}
static __attribute__((noinline)) void retire_and_close(void){
    if(begin_retire()!=GX_SURFACE_OK)abnormal(LibnxError_BadGfxEventWait);
    GxSurfaceResult r;
    do r=poll_retire();while(r==GX_SURFACE_TIMEOUT);
    if(r!=GX_SURFACE_OK)abnormal(LibnxError_BadGfxEventWait);
    normal_cleanup();
}
int main(void){
    /* Before creating anything, refuse applet mode or an already-ending/
       unfocused ordinary Application. Never take over another renderer. */
    if(appletGetAppletType()!=AppletType_Application)return 1;
    if(!appletMainLoop()||appletGetFocusState()!=AppletFocusState_InFocus)return 0;
    PadState pad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);
    GxSurfaceResult ready=open_graphics();
    if(ready==GX_SURFACE_REFUSED&&!g.attempted)return 2;
    if(ready!=GX_SURFACE_OK)abnormal(LibnxError_BadGfxInit);
    /* A normal frame always finishes acquisition/submission/fence/present
       before the next applet/input gate. No acquire after exit/focus/Plus. */
    while(g.present_calls<MAX_FRAMES&&appletMainLoop()){
        if(appletGetFocusState()!=AppletFocusState_InFocus)break;
        padUpdate(&pad);
        if(padGetButtonsDown(&pad)&HidNpadButton_Plus)break;
        draw_one();
    }
    retire_and_close();
    if(g.phase!=GX_SURFACE_NORMAL_CLOSED||g.acquired||g.queue||g.chain||g.dev)
        abnormal(LibnxError_BadGfxInit);
    for(uint32_t i=0;i<NBLOCK;i++)if(g.block[i].handle)abnormal(LibnxError_BadGfxInit);
    for(uint32_t i=0;i<NCMD;i++)if(g.cmd[i]||g.list[i])abnormal(LibnxError_BadGfxInit);
    return 0;
}
