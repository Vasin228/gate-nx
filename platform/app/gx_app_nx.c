#include "gx_app_nx.h"
#include "gx_input_nx.h"
#include "gx_audio_nx.h"
#include "gx_save_nx.h"
#include <string.h>
typedef struct {
    gx_app app;
    gx_input_nx input;
    gx_save_nx save;
    FsFileSystem *borrowed_fs;
    uint8_t domain[16];
} native_app;
static native_app own;
static gx_input_status iinit(void *p,gx_input_config c){return gx_input_nx_init(&((native_app*)p)->input,c);}
static gx_input_status ipoll(void *p,uint64_t f,bool suspended,gx_input_frame *out){return gx_input_nx_poll(&((native_app*)p)->input,f,suspended,out);}
static void iclose(void *p){gx_input_nx_close(&((native_app*)p)->input);}
static bool current(void *p){
    gx_input_nx *i=&((native_app*)p)->input;
    return i->live&&!atomic_load_explicit(&i->rearm,memory_order_acquire)&&!atomic_load_explicit(&i->exit_requested,memory_order_acquire)&&appletGetFocusState()==AppletFocusState_InFocus;
}
static bool ainit(void *p){(void)p;return gx_audio_nx_init();}
static gx_audio_result atick(void *p,bool suspended,bool running){(void)p;return gx_audio_nx_tick(suspended,running);}
static gx_audio_result asubmit(void *p,const void *pcm,size_t n){(void)p;return gx_audio_nx_submit(pcm,n);}
static uint32_t apending(void *p){(void)p;return gx_audio_nx_pending();}
static gx_save_result sopen(void *p){
    native_app *n=p;return gx_save_nx_open(&n->save,n->borrowed_fs,n->domain,false);
}
static gx_save_result sload(void *p,void *dst,size_t c,size_t *n,uint64_t *g){
    return gx_save_nx_load(&((native_app*)p)->save,dst,c,n,g);
}
static gx_save_result sstore(void *p,const void *src,size_t n,uint64_t *g){
    return gx_save_nx_store(&((native_app*)p)->save,src,n,g);
}
static bool outside(const void *p,size_t n){
    uintptr_t a=(uintptr_t)&own,b=(uintptr_t)p;
    if(!n)return true;
    if(!p||a>UINTPTR_MAX-sizeof own||b>UINTPTR_MAX-n||!(a+sizeof own<=b||b+n<=a))return false;
    uintptr_t fs=(uintptr_t)own.borrowed_fs;
    return !fs||(fs<=UINTPTR_MAX-sizeof *own.borrowed_fs&&(fs+sizeof *own.borrowed_fs<=b||b+n<=fs));
}
gx_app_result gx_app_nx_start(gx_input_config cfg,FsFileSystem *fs,const uint8_t id[16]){
    if(own.app.self||(!fs&&id)||(fs&&(!id||!outside(id,16)||!outside(fs,sizeof *fs))))return GX_APP_REJECT;
    if(fs){uintptr_t a=(uintptr_t)fs,b=(uintptr_t)id;if(!(a+sizeof *fs<=b||b+16<=a))return GX_APP_REJECT;uint8_t v=0;for(unsigned i=0;i<16;i++)v|=id[i];if(!v)return GX_APP_REJECT;memcpy(own.domain,id,16);}
    own.borrowed_fs=fs;gx_app_provider p={iinit,ipoll,iclose,current,ainit,atick,asubmit,apending,sopen,sload,sstore};
    return gx_app_start(&own.app,p,&own,cfg,fs!=NULL);
}
gx_app_result gx_app_nx_step(uint64_t f,bool suspended,gx_app_frame *out){
    if(!outside(out,sizeof *out))return GX_APP_REJECT;
    return gx_app_step(&own.app,f,suspended,out);
}
gx_app_result gx_app_nx_shutdown(void){return gx_app_shutdown(&own.app);}
gx_audio_result gx_app_nx_submit(uint64_t f,const void *pcm,size_t n){
    if(n>GX_AUDIO_MAX_FRAMES||!outside(pcm,n*GX_AUDIO_FRAME_BYTES))return GX_AUD_REJECT;
    return gx_app_submit(&own.app,f,pcm,n);
}
gx_save_result gx_app_nx_load(uint64_t f,void *dst,size_t cap,size_t *n,uint64_t *g){
    if(cap>GX_SAVE_MAX||!outside(dst,cap)||!outside(n,sizeof *n)||!outside(g,sizeof *g))return GX_SAVE_REJECT;
    return gx_app_load(&own.app,f,dst,cap,n,g);
}
gx_save_result gx_app_nx_store(uint64_t f,const void *src,size_t n,uint64_t *g){
    if(n>GX_SAVE_MAX||!outside(src,n)||!outside(g,sizeof *g))return GX_SAVE_REJECT;
    return gx_app_store(&own.app,f,src,n,g);
}
