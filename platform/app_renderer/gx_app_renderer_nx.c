/* Stock ordinary public libnx adapters only. No direct renderer/GPU calls
 * except via the genuine public C ABI binder, no filesystem or device control. */
#include "gx_app_renderer_nx.h"
#include "gx_input_nx.h"
#include "gx_audio_nx.h"
#include <switch.h>
typedef struct {
    gx_app_renderer core;
    gx_input_nx input;
    unsigned renderer_marker;
    Handle owner;
    Thread*thread;
    bool attempted;
} native_adapters;
static native_adapters g;
static gx_input_status iinit(void*p,gx_input_config cfg){return gx_input_nx_init(p,cfg);}
static gx_input_status ipoll(void*p,uint64_t f,bool suspended,gx_input_frame*out){return gx_input_nx_poll(p,f,suspended,out);}
static void iclose(void*p){gx_input_nx_close(p);}
static bool icurrent(void*p){
    gx_input_nx*i=p;
    return i->live&&!atomic_load_explicit(&i->rearm,memory_order_acquire)&&
        !atomic_load_explicit(&i->exit_requested,memory_order_acquire)&&appletGetFocusState()==AppletFocusState_InFocus;
}
static bool ainit(void*p){(void)p;return gx_audio_nx_init();}
static gx_audio_result atick(void*p,bool suspended,bool running){(void)p;return gx_audio_nx_tick(suspended,running);}
static gx_audio_result asubmit(void*p,const void*d,size_t n){(void)p;return gx_audio_nx_submit(d,n);}
static uint32_t apending(void*p){(void)p;return gx_audio_nx_pending();}
static bool same_owner(void){return g.attempted&&g.owner==threadGetCurHandle()&&g.thread==threadGetSelf();}
static bool outside(const void*p,size_t n){
    uintptr_t a=(uintptr_t)&g,b=(uintptr_t)p;
    return p&&n&&a<=UINTPTR_MAX-sizeof(g)&&b<=UINTPTR_MAX-n&&(a+sizeof(g)<=b||b+n<=a);
}
gx_ar_result gx_ar_nx_start(gx_input_config cfg,bool plus){
    if(g.attempted||appletGetAppletType()!=AppletType_Application)return GX_AR_REJECT;
    Handle h=threadGetCurHandle();Thread*t=threadGetSelf();
    if(!h||!t)return GX_AR_REJECT;
    g.owner=h;g.thread=t;g.attempted=true;
    gx_app_provider app={.input_init=iinit,.input_poll=ipoll,.input_close=iclose,.still_current=icurrent,
        .audio_init=ainit,.audio_tick=atick,.audio_submit=asubmit,.audio_pending=apending};
    return gx_ar_start(&g.core,app,&g.input,cfg,gx_ar_public_renderer(),&g.renderer_marker,plus);
}
gx_ar_result gx_ar_nx_frame(uint64_t f,bool suspend,const gx_render_scene*q){
    if(!same_owner()||(q&&(!outside(q,sizeof(*q))||(uintptr_t)q%_Alignof(gx_render_scene)||
       !outside(q->vertices,q->vertices_bytes)||!outside(q->indices,q->indices_bytes)||!outside(q->rgba8,q->rgba8_bytes))))
        return GX_AR_REJECT;
    return gx_ar_frame(&g.core,f,suspend,q);
}
gx_ar_result gx_ar_nx_progress(void){return same_owner()?gx_ar_progress(&g.core):GX_AR_REJECT;}
gx_ar_result gx_ar_nx_request_stop(void){return same_owner()?gx_ar_request_stop(&g.core):GX_AR_REJECT;}
bool gx_ar_nx_get_snapshot(gx_ar_snapshot*out){
    return same_owner()&&outside(out,sizeof(*out))&&gx_ar_get_snapshot(&g.core,out);
}
