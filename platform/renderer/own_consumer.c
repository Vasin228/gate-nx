/* Own example of a caller of the reusable renderer library; ordinary
 * Application only. This ELF is a link-only validation target, not an NRO. */
#include "gx_renderer.h"
#include <switch.h>
#include <stdint.h>
static const gx_render_vertex mesh[9]={
    {{-0.60f,-0.45f,0.22f},{0,0},{1,0.55f,0.3f}},
    {{ 0.45f,-0.45f,0.22f},{1,0},{1,0.55f,0.3f}},
    {{ 0.00f, 0.64f,0.22f},{0.5f,1},{1,0.55f,0.3f}},
    {{-0.76f,-0.20f,0.48f},{0,0},{0.42f,1,0.42f}},
    {{ 0.18f,-0.55f,0.48f},{1,0},{0.42f,1,0.42f}},
    {{-0.25f, 0.66f,0.48f},{0.5f,1},{0.42f,1,0.42f}},
    {{-0.20f,-0.67f,0.68f},{0,0},{0.3f,0.68f,1}},
    {{ 0.75f,-0.35f,0.68f},{1,0},{0.3f,0.68f,1}},
    {{ 0.30f, 0.68f,0.68f},{0.5f,1},{0.3f,0.68f,1}},
};
static const uint16_t index_data[9]={0,1,2,3,4,5,6,7,8};
static uint8_t pixels[32u*48u*4u];
static NX_NORETURN void fault(void){
    /* Quarantined renderer is terminal; no return to loader pretending
       uncertain resources have been freed. Upstream may itself abort. */
    diagAbortWithResult(MAKERESULT(Module_Libnx,LibnxError_BadGfxInit));
}
static void make_scene(gx_render_scene*s){
    for(uint32_t y=0;y<48;y++)for(uint32_t x=0;x<32;x++){
        uint32_t o=(y*32+x)*4u,base=((x/8u)^(y/8u))&1u?180u:54u;
        pixels[o]=(uint8_t)(base+2u*x);pixels[o+1]=(uint8_t)(base+y);
        pixels[o+2]=(uint8_t)(base+(x+y)/2u);pixels[o+3]=255;
    }
    *s=(gx_render_scene){
        .abi=GX_RENDER_ABI,.vertex_count=9,.index_count=9,.draw_count=3,
        .texture_width=32,.texture_height=48,.max_present_calls=300,
        .vertices=mesh,.vertices_bytes=sizeof mesh,.indices=index_data,.indices_bytes=sizeof index_data,
        .rgba8=pixels,.rgba8_bytes=sizeof pixels,
        .clip_from_model={0.85f,-0.10f,0.04f,0, 0.12f,0.90f,0.02f,0, 0.06f,0.04f,0.9f,0, 0,0,0.12f,1},
        .draws={{0,3},{3,3},{6,3}}
    };
}
static void finish_frame(void){
    gx_render_result r;
    do r=gx_render_poll();while(r==GX_RENDER_TIMEOUT);
    if(r!=GX_RENDER_OK||gx_render_present()!=GX_RENDER_OK)fault();
}
static void finish_session(void){
    gx_render_result r;
    if(gx_render_retire_begin()!=GX_RENDER_OK)fault();
    do r=gx_render_retire_poll();while(r==GX_RENDER_TIMEOUT);
    if(r!=GX_RENDER_OK||gx_render_close()!=GX_RENDER_OK)fault();
    gx_render_snapshot snap;
    if(gx_render_get_snapshot(&snap)!=GX_RENDER_OK||snap.phase!=GX_RENDER_NORMAL_CLOSED||snap.acquired)fault();
}
int main(void){
    if(appletGetAppletType()!=AppletType_Application)return 1;
    if(!appletMainLoop()||appletGetFocusState()!=AppletFocusState_InFocus)return 0;
    PadState pad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);
    gx_render_scene scene;
    make_scene(&scene);
    if(gx_render_check_scene(&scene)!=GX_RENDER_OK)return 2;
    gx_render_result r=gx_render_open(&scene);
    if(r==GX_RENDER_REFUSED)return 3; /* explicit refusal before any native create */
    if(r!=GX_RENDER_OK)fault();
    for(;;){
        gx_render_snapshot snap;
        if(gx_render_get_snapshot(&snap)!=GX_RENDER_OK||snap.phase!=GX_RENDER_IDLE||snap.acquired||!snap.upload_complete)fault();
        if(snap.present_calls>=snap.max_present_calls||!appletMainLoop()||appletGetFocusState()!=AppletFocusState_InFocus)break;
        padUpdate(&pad);if(padGetButtonsDown(&pad)&HidNpadButton_Plus)break;
        r=gx_render_submit(1); /* caller pumps exactly once and owns fresh gate */
        if(r==GX_RENDER_REFUSED){
            /* Focus may have changed since the caller observed it. No acquire
               on this refusal: only idle healthy teardown may follow. */
            if(gx_render_get_snapshot(&snap)!=GX_RENDER_OK||snap.phase!=GX_RENDER_IDLE||snap.acquired)fault();
            break;
        }
        if(r!=GX_RENDER_OK)fault();
        finish_frame();
    }
    finish_session();return 0;
}
