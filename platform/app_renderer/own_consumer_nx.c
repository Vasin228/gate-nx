/* Own link-only entry point for future ordinary Application verification.
 * Never generates or launches NRO. The only applet pump is gx_input_nx_poll. */
#include "gx_app_renderer_nx.h"
#include <switch.h>
static const gx_render_vertex mesh[]={
    {{-0.55f,-0.50f,0.25f},{0,0},{1,0.5f,0.25f}},
    {{ 0.50f,-0.50f,0.25f},{1,0},{1,0.5f,0.25f}},
    {{ 0.00f, 0.60f,0.25f},{0.5f,1},{1,0.5f,0.25f}},
    {{-0.70f,-0.25f,0.65f},{0,0},{0.3f,0.8f,1}},
    {{ 0.65f,-0.30f,0.65f},{1,0},{0.3f,0.8f,1}},
    {{ 0.25f, 0.70f,0.65f},{0.5f,1},{0.3f,0.8f,1}}
};
static const uint16_t indices[]={0,1,2,3,4,5};
static uint8_t texture[16*24*4];
static NX_NORETURN void abandon(void){diagAbortWithResult(MAKERESULT(Module_Libnx,LibnxError_BadGfxInit));}
int main(void){
    for(uint32_t y=0;y<24;y++)for(uint32_t x=0;x<16;x++){
        uint32_t o=(y*16+x)*4,base=((x/4)^(y/4))&1u?192u:64u;
        texture[o]=(uint8_t)(base+x);texture[o+1]=(uint8_t)(base+y);
        texture[o+2]=(uint8_t)(base+(x+y)/2);texture[o+3]=255;
    }
    gx_render_scene q={.abi=GX_RENDER_ABI,.vertex_count=6,.index_count=6,.draw_count=2,
      .texture_width=16,.texture_height=24,.max_present_calls=180,.vertices=mesh,.vertices_bytes=sizeof(mesh),
      .indices=indices,.indices_bytes=sizeof(indices),.rgba8=texture,.rgba8_bytes=sizeof(texture),
      .clip_from_model={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1},.draws={{0,3},{3,3}}};
    if(gx_render_check_scene(&q)!=GX_RENDER_OK)return 1;
    gx_ar_result r=gx_ar_nx_start((gx_input_config)GX_INPUT_DEFAULT_CONFIG,true);
    if(r==GX_AR_REJECT)return 2; /* first unused mode/contract refusal */
    uint64_t frame=0;
    for(;;){
        if(r==GX_AR_RETAINED||r==GX_AR_REJECT)abandon();
        if(r==GX_AR_LOCAL_RETIRED)return 0;
        if(r==GX_AR_PROGRESS){r=gx_ar_nx_progress();continue;}
        gx_ar_snapshot obs;
        if(r!=GX_AR_FRAME||!gx_ar_nx_get_snapshot(&obs))abandon();
        if(frame>=600){r=gx_ar_nx_request_stop();continue;}
        r=gx_ar_nx_frame(++frame,false,obs.renderer_ever_opened?NULL:&q);
    }
}
