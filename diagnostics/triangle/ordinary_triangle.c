/* Separate conventional normal-path diagnostic. NOT the game or gated P5 runtime. */
#include "ordinary_triangle.h"
#include "gx_triangle_shaders.h"
#include <deko3d.h>
#include <switch.h>
#include <stdint.h>
#include <string.h>

#define WIDTH 1280u
#define HEIGHT 720u
#define NIMG 2u
#define SMALL 65536u
#define MAX_IMAGE (8u*1024u*1024u)
#define MAX_FRAMES 600u
#define WAIT_NS INT64_C(50000000)
#define WAIT_COUNT 20u
enum { IMAGE0,IMAGE1,VCODE,FCODE,DATA,CMD0,CMD1,NBLOCK };
_Static_assert(DK_MEMBLOCK_ALIGNMENT==4096&&DK_UNIFORM_BUF_ALIGNMENT==256&&DK_SHADER_CODE_ALIGNMENT==256&&DK_SHADER_CODE_UNUSABLE_SIZE==0x400,"pinned public deko3d contract");
_Static_assert(SMALL%DK_MEMBLOCK_ALIGNMENT==0&&SMALL%DK_CMDMEM_ALIGNMENT==0,"own allocations");
_Static_assert(sizeof(float)==4&&sizeof(DkVtxAttribState)==4&&sizeof(DkVtxBufferState)==8,"own reflected vertex layout");
struct Block {
    DkMemBlock handle; void *cpu; DkGpuAddr gpu; uint32_t bytes;
};
struct Native {
    DkDevice dev; DkQueue queue; DkSwapchain chain;
    DkImage image[NIMG];DkShader vs,fs;
    struct Block block[NBLOCK];DkCmdBuf cmd[NIMG];DkCmdList list[NIMG];
    DkFence fence,drain;
    Handle owner;Thread *thread;uint32_t image_align;
    uint32_t slot,attempted,present_calls,polls,acquired;GxTriPhase phase;
};
/* Separate ordinary homebrew proof, NOT a strict P5 runtime admission.
 * Own data/code/commands immutable after prepare; one frame outstanding.
 * Only a fully normal, healthy lifecycle may invoke the documented cleanup. */
static struct Native g;
static GxTriResult fault(void){g.phase=GX_TRI_FAULT;return GX_TRI_QUARANTINED;}
static int owner(void){return g.attempted&&g.thread==threadGetSelf()&&g.owner==threadGetCurHandle();}
static int healthy(void){return g.queue&&g.chain&&!dkQueueIsInErrorState(g.queue);}
static int extent(uint64_t a,uint64_t n,uint32_t align){
    return a&&a!=DK_GPU_ADDR_INVALID&&n&&align&&!(align&(align-1))&&!(a&(align-1))&&a<=UINT64_MAX-n;
}
static int separate(uint64_t a,uint64_t n,uint64_t b,uint64_t m){return a+n<=b||b+m<=a;}
static int block_size(uint64_t layout,uint32_t align,uint32_t*out){
    if(layout<(uint64_t)WIDTH*HEIGHT*4u||layout>MAX_IMAGE||!align||(align&(align-1))||align>MAX_IMAGE)return 0;
    uint32_t unit=align>SMALL?align:SMALL; /* conservative 64 KiB backing rounding */
    if(layout>UINT64_MAX-(unit-1u))return 0;
    uint64_t n=(layout+unit-1u)&~(uint64_t)(unit-1u);
    if(!n||n>MAX_IMAGE||n>UINT32_MAX)return 0;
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
    for(uint32_t i=0;i<NIMG;i++){
        DkGpuAddr a=dkImageGetGpuAddr(&g.image[i]);
        if(!extent(a,g.block[i].bytes,g.image_align))return 0;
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
    if(!mapped_uncached(b)||b->bytes<256u+DK_SHADER_CODE_UNUSABLE_SIZE)return 0;
    memset(b->cpu,0,b->bytes);memcpy(b->cpu,dksh+256,256);barrier_cpu();
    DkShaderMaker m;dkShaderMakerDefaults(&m,b->handle,0);m.control=dksh;
    dkShaderInitialize(s,&m);
    return dkShaderIsValid(s)&&dkShaderGetStage(s)==stage;
}
static int prepare_data(void){
    static const float ub0[4]={0.8f,0.8f,0.0f,0.0f};
    static const float ub1[4]={1.0f,1.0f,1.0f,1.0f};
    static const float vtx[3][6]={{-0.8f,-0.6f,1.0f,0.2f,0.2f,1.0f},{0.8f,-0.6f,0.2f,1.0f,0.2f,1.0f},{0.0f,0.8f,0.2f,0.2f,1.0f,1.0f}};
    _Static_assert(sizeof(vtx)==72,"3 position2/color4 vertices");
    const struct Block*b=&g.block[DATA];if(!mapped_uncached(b))return 0;
    memset(b->cpu,0,b->bytes);memcpy(b->cpu,ub0,sizeof ub0);
    memcpy((uint8_t*)b->cpu+256,ub1,sizeof ub1);memcpy((uint8_t*)b->cpu+512,vtx,sizeof vtx);barrier_cpu();return 1;
}
static int record_triangle(uint32_t i){
    if(i>=NIMG)return 0;
    const struct Block*cmb=&g.block[CMD0+i],*data=&g.block[DATA];
    if(!mapped_uncached(cmb)||!mapped_uncached(data))return 0;
    DkCmdBufMaker maker;dkCmdBufMakerDefaults(&maker,g.dev);
    DkCmdBuf c=dkCmdBufCreate(&maker);if(!c)return 0;g.cmd[i]=c;
    dkCmdBufAddMemory(c,cmb->handle,0,SMALL);
    DkImageView view;dkImageViewDefaults(&view,&g.image[i]);
    const DkImageView*target[1]={&view};const DkShader*sh[2]={&g.vs,&g.fs};
    DkViewport viewport={0,0,(float)WIDTH,(float)HEIGHT,0,1};
    DkScissor scissor={0,0,WIDTH,HEIGHT};
    DkRasterizerState raster={0};dkRasterizerStateDefaults(&raster);raster.cullMode=DkFace_None;
    DkColorState color={0};dkColorStateDefaults(&color);
    DkColorWriteState write={0};dkColorWriteStateDefaults(&write);write.masks=0;dkColorWriteStateSetMask(&write,0,DkColorMask_RGBA);
    DkDepthStencilState depth={0};dkDepthStencilStateDefaults(&depth);depth.depthTestEnable=false;depth.depthWriteEnable=false;
    DkMultisampleState ms={0};dkMultisampleStateDefaults(&ms);
    const DkVtxAttribState attrs[2]={{.bufferId=0,.offset=0,.size=DkVtxAttribSize_2x32,.type=DkVtxAttribType_Float},
                                   {.bufferId=0,.offset=8,.size=DkVtxAttribSize_4x32,.type=DkVtxAttribType_Float}};
    const DkVtxBufferState stride={24,0};
    const DkBufExtents ub0={data->gpu,256},ub1={data->gpu+256,256},vb={data->gpu+512,72};
    const float bg[4]={0.035f,0.055f,0.09f,1.0f};
    dkCmdBufBarrier(c,DkBarrier_Full,DkInvalidateFlags_Shader|DkInvalidateFlags_L2Cache);
    dkCmdBufBindRenderTargets(c,target,1,NULL);
    dkCmdBufSetViewports(c,0,&viewport,1);dkCmdBufSetScissors(c,0,&scissor,1);
    dkCmdBufBindRasterizerState(c,&raster);dkCmdBufBindColorState(c,&color);
    dkCmdBufBindColorWriteState(c,&write);dkCmdBufBindDepthStencilState(c,&depth);dkCmdBufBindMultisampleState(c,&ms);
    dkCmdBufClearColor(c,0,DkColorMask_RGBA,bg);
    dkCmdBufBindShaders(c,DkStageFlag_GraphicsMask,sh,2);
    dkCmdBufBindUniformBuffers(c,DkStage_Vertex,0,&ub0,1);dkCmdBufBindUniformBuffers(c,DkStage_Fragment,1,&ub1,1);
    dkCmdBufBindVtxAttribState(c,attrs,2);dkCmdBufBindVtxBufferState(c,&stride,1);dkCmdBufBindVtxBuffers(c,0,&vb,1);
    dkCmdBufDraw(c,DkPrimitive_Triangles,3,1,0,0);
    dkCmdBufBarrier(c,DkBarrier_Full,0);
    g.list[i]=dkCmdBufFinishList(c);barrier_cpu();return g.list[i]!=0;
}
static int prepare_native(NWindow*w){
    DkDeviceMaker dm;dkDeviceMakerDefaults(&dm);g.dev=dkDeviceCreate(&dm);if(!g.dev)return 0;
    DkImageLayoutMaker lm;dkImageLayoutMakerDefaults(&lm,g.dev);
    lm.format=DkImageFormat_RGBA8_Unorm;lm.flags=DkImageFlags_UsageRender|DkImageFlags_UsagePresent;
    lm.dimensions[0]=WIDTH;lm.dimensions[1]=HEIGHT;lm.dimensions[2]=1;
    if((dkImageFormatGetFlags(lm.format)&lm.flags)!=lm.flags)return 0;
    DkImageLayout layout;dkImageLayoutInitialize(&layout,&lm);
    uint32_t bytes;g.image_align=dkImageLayoutGetAlignment(&layout);
    if(!block_size(dkImageLayoutGetSize(&layout),g.image_align,&bytes))return 0;
    for(uint32_t i=0;i<NIMG;i++){
        if(!alloc_block(i,bytes,DkMemBlockFlags_GpuCached|DkMemBlockFlags_Image))return 0;
        dkImageInitialize(&g.image[i],&layout,g.block[i].handle,0);
    }
    for(uint32_t i=VCODE;i<NBLOCK;i++){
        const uint32_t flags=DkMemBlockFlags_CpuUncached|DkMemBlockFlags_GpuCached|(i==VCODE||i==FCODE?DkMemBlockFlags_Code:0);
        if(!alloc_block(i,SMALL,flags))return 0;
    }
    if(!distinct_blocks()||!shader_load(&g.vs,&g.block[VCODE],own_vert,DkStage_Vertex)||
        !shader_load(&g.fs,&g.block[FCODE],own_frag,DkStage_Fragment)||!prepare_data())return 0;
    for(uint32_t i=0;i<NIMG;i++)if(!record_triangle(i))return 0;
    /* All lists remain immutable (and separately backed) for entire lifetime. */
    if(g.cmd[0]==g.cmd[1]||g.list[0]==g.list[1])return 0;
    for(uint32_t i=VCODE;i<NBLOCK;i++)if(!mapped_uncached(&g.block[i]))return 0;
    barrier_cpu();
    /* Ordinary public API continuation per official sample. A successful
       return is NOT attestation of every internal GPU mapping. */
    DkQueueMaker qm;dkQueueMakerDefaults(&qm,g.dev);qm.flags=DkQueueFlags_Graphics;
    g.queue=dkQueueCreate(&qm);if(!g.queue||dkQueueIsInErrorState(g.queue))return 0;
    const DkImage*images[NIMG]={&g.image[0],&g.image[1]};
    DkSwapchainMaker sm;dkSwapchainMakerDefaults(&sm,g.dev,w,images,NIMG);
    g.chain=dkSwapchainCreate(&sm);return healthy();
}
static GxTriResult open_graphics(void){
    if(g.attempted||appletGetAppletType()!=AppletType_Application)return GX_TRI_REFUSED;
    NWindow*w=nwindowGetDefault();Handle me=threadGetCurHandle();Thread*self=threadGetSelf();
    if(!w||!nwindowIsValid(w)||!me||!self)return GX_TRI_REFUSED;
    g.owner=me;g.thread=self;g.attempted=1;g.phase=GX_TRI_OPENING;
    if(!prepare_native(w))return fault();
    g.phase=GX_TRI_IDLE;return GX_TRI_OK;
}
static GxTriResult submit_frame(void){
    if(!owner()||g.phase!=GX_TRI_IDLE||g.acquired||g.present_calls>=MAX_FRAMES)return GX_TRI_REFUSED;
    if(!healthy())return fault();
    g.phase=GX_TRI_ACQUIRING;int slot=dkQueueAcquireImage(g.queue,g.chain);
    if(slot<0||(uint32_t)slot>=NIMG||!healthy()||!g.list[slot])return fault();
    g.slot=(uint32_t)slot;g.acquired=1;g.polls=0;
    dkQueueSubmitCommands(g.queue,g.list[g.slot]);if(!healthy())return fault();
    dkQueueSignalFence(g.queue,&g.fence,true);if(!healthy())return fault();
    dkQueueFlush(g.queue);if(!healthy())return fault();
    g.phase=GX_TRI_IN_FLIGHT;return GX_TRI_OK;
}
static GxTriResult poll_frame(void){
    if(!owner()||g.phase!=GX_TRI_IN_FLIGHT||!g.acquired)return GX_TRI_REFUSED;
    if(!healthy()||g.polls>=WAIT_COUNT)return fault();
    g.polls++;DkResult r=dkFenceWait(&g.fence,WAIT_NS);if(!healthy())return fault();
    if(r==DkResult_Timeout)return g.polls==WAIT_COUNT?fault():GX_TRI_TIMEOUT;
    if(r!=DkResult_Success)return fault();
    g.phase=GX_TRI_READY;return GX_TRI_OK;
}
static GxTriResult present_frame(void){
    if(!owner()||g.phase!=GX_TRI_READY||!g.acquired||g.slot>=NIMG)return GX_TRI_REFUSED;
    if(!healthy())return fault();
    dkQueuePresentImage(g.queue,g.chain,(int)g.slot);if(!healthy())return fault();
    g.acquired=0;g.present_calls++;g.phase=GX_TRI_IDLE;return GX_TRI_OK; /* API returned, not displayed frame attestation */
}
static GxTriResult begin_retire(void){
    if(!owner()||g.phase!=GX_TRI_IDLE||g.acquired)return GX_TRI_REFUSED;
    if(!healthy())return fault();
    dkQueueSignalFence(g.queue,&g.drain,true);if(!healthy())return fault();
    dkQueueFlush(g.queue);if(!healthy())return fault();
    g.polls=0;g.phase=GX_TRI_DRAIN_PENDING;return GX_TRI_OK;
}
static GxTriResult poll_retire(void){
    if(!owner()||g.phase!=GX_TRI_DRAIN_PENDING)return GX_TRI_REFUSED;
    if(!healthy()||g.polls>=WAIT_COUNT)return fault();
    g.polls++;DkResult r=dkFenceWait(&g.drain,WAIT_NS);if(!healthy())return fault();
    if(r==DkResult_Timeout)return g.polls==WAIT_COUNT?fault():GX_TRI_TIMEOUT;
    if(r!=DkResult_Success)return fault();
    g.phase=GX_TRI_GPU_FENCE_DONE_WINDOW_OWNS;return GX_TRI_OK;
}

/* Documented standard libnx diagnostic abort; no retry or normal loader
 * return after a possibly partial/ambiguous native operation. This is not
 * evidence of compositor/GPU release or an error-recovery mechanism.
 * The pinned deko3d release also calls diagAbortWithResult on DK_ERROR. */
static NX_NORETURN void abnormal(uint32_t description){
    g.phase=GX_TRI_FAULT;
    diagAbortWithResult(MAKERESULT(Module_Libnx,description));
}
static int full_inventory(void){
    if(!owner()||!g.dev||!g.queue||!g.chain||g.acquired)return 0;
    for(uint32_t i=0;i<NBLOCK;i++)if(!g.block[i].handle)return 0;
    for(uint32_t i=0;i<NIMG;i++)if(!g.cmd[i]||!g.list[i])return 0;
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
    if(g.phase!=GX_TRI_GPU_FENCE_DONE_WINDOW_OWNS||!full_inventory()||!healthy())
        abnormal(LibnxError_BadGfxEventWait);
    g.phase=GX_TRI_NORMAL_CLOSING;
    dkQueueWaitIdle(g.queue);
    if(!healthy())abnormal(LibnxError_BadGfxEventWait);
    dkQueueDestroy(g.queue);g.queue=NULL;
    for(uint32_t i=0;i<NIMG;i++){
        dkCmdBufDestroy(g.cmd[i]);g.cmd[i]=NULL;g.list[i]=0;
    }
    forget_block_after_normal_destroy(CMD1);
    forget_block_after_normal_destroy(CMD0);
    forget_block_after_normal_destroy(DATA);
    forget_block_after_normal_destroy(FCODE);
    forget_block_after_normal_destroy(VCODE);
    /* Per official ordinary normal API sequence, chain before backing images. */
    dkSwapchainDestroy(g.chain);g.chain=NULL;
    forget_block_after_normal_destroy(IMAGE1);
    forget_block_after_normal_destroy(IMAGE0);
    dkDeviceDestroy(g.dev);g.dev=NULL;
    g.phase=GX_TRI_NORMAL_CLOSED;
}
static __attribute__((noinline)) void draw_one(void){
    if(submit_frame()!=GX_TRI_OK)abnormal(LibnxError_BadGfxDequeueBuffer);
    GxTriResult r;
    do r=poll_frame();while(r==GX_TRI_TIMEOUT);
    if(r!=GX_TRI_OK)abnormal(LibnxError_BadGfxEventWait);
    if(present_frame()!=GX_TRI_OK)abnormal(LibnxError_BadGfxQueueBuffer);
}
static __attribute__((noinline)) void retire_and_close(void){
    if(begin_retire()!=GX_TRI_OK)abnormal(LibnxError_BadGfxEventWait);
    GxTriResult r;
    do r=poll_retire();while(r==GX_TRI_TIMEOUT);
    if(r!=GX_TRI_OK)abnormal(LibnxError_BadGfxEventWait);
    normal_cleanup();
}
int main(void){
    /* Before creating anything, refuse applet mode or an already-ending/
       unfocused ordinary Application. Never take over another renderer. */
    if(appletGetAppletType()!=AppletType_Application)return 1;
    if(!appletMainLoop()||appletGetFocusState()!=AppletFocusState_InFocus)return 0;
    PadState pad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);
    GxTriResult ready=open_graphics();
    if(ready==GX_TRI_REFUSED&&!g.attempted)return 2;
    if(ready!=GX_TRI_OK)abnormal(LibnxError_BadGfxInit);
    /* A normal frame always finishes acquisition/submission/fence/present
       before the next applet/input gate. No acquire after exit/focus/Plus. */
    while(g.present_calls<MAX_FRAMES&&appletMainLoop()){
        if(appletGetFocusState()!=AppletFocusState_InFocus)break;
        padUpdate(&pad);
        if(padGetButtonsDown(&pad)&HidNpadButton_Plus)break;
        draw_one();
    }
    retire_and_close();
    if(g.phase!=GX_TRI_NORMAL_CLOSED||g.acquired||g.queue||g.chain||g.dev)
        abnormal(LibnxError_BadGfxInit);
    for(uint32_t i=0;i<NBLOCK;i++)if(g.block[i].handle)abnormal(LibnxError_BadGfxInit);
    for(uint32_t i=0;i<NIMG;i++)if(g.cmd[i]||g.list[i])abnormal(LibnxError_BadGfxInit);
    return 0;
}
