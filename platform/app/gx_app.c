#include "gx_app.h"
#include <string.h>
static bool valid(const gx_app *s){return s&&s->self==s;}
static bool range(const void *p,size_t n){return !n||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    return range(a,na)&&range(b,nb)&&(!na||!nb||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a);
}
static bool outside(const gx_app *s,const void *p,size_t n){return separate(s,sizeof *s,p,n);}
static void close_input(gx_app *s){if(s->input_live){s->ops.input_close(s->ctx);s->input_live=false;}}
static gx_app_result terminal(gx_app *s,bool failed,bool retained){
    s->gate=false;s->audio_retained=retained;s->audio_live=false;
    close_input(s);s->phase=failed?GX_APP_FAULT:GX_APP_CLOSED;return failed?GX_APP_FAILED:GX_APP_DONE;
}
static gx_app_result status(const gx_app *s){
    return s->phase==GX_APP_RUN?GX_APP_FRAME:s->phase==GX_APP_DRAIN?GX_APP_DRAINING:s->phase==GX_APP_CLOSED?GX_APP_DONE:GX_APP_FAILED;
}
gx_app_result gx_app_start(gx_app *s,gx_app_provider p,void *ctx,gx_input_config cfg,bool save){
    if(!s||s->self||!p.input_init||!p.input_poll||!p.input_close||!p.still_current||!p.audio_init||!p.audio_tick||!p.audio_submit||!p.audio_pending||
       (save&&(!p.save_open||!p.save_load||!p.save_store)))return GX_APP_REJECT;
    memset(s,0,sizeof *s);s->self=s;s->ops=p;s->ctx=ctx;s->save=save?GX_APP_SAVE_PENDING:GX_APP_SAVE_OFF;s->audio=GX_AUD_WAIT;
    if(p.input_init(ctx,cfg)!=GX_INPUT_OK)return terminal(s,true,false);
    s->input_live=true;
    /* Existing audio init failure submits no borrowed PCM; no audio tick on failed init. */
    if(!p.audio_init(ctx))return terminal(s,true,false);
    s->audio_live=true;s->phase=GX_APP_RUN;return GX_APP_FRAME;
}
static void save_status(gx_app *s,gx_save_result r){
    if(r==GX_SAVE_UNCERTAIN||r==GX_SAVE_QUARANTINED)s->save=GX_APP_SAVE_QUARANTINE;
    else if(r==GX_SAVE_CORRUPT)s->save=GX_APP_SAVE_REFUSED;
}
static gx_app_result tick_audio(gx_app *s,bool suspended,bool running){
    if(!s->audio_live)return terminal(s,true,true);
    s->audio=s->ops.audio_tick(s->ctx,suspended,running);
    s->pending=s->ops.audio_pending(s->ctx);
    if(s->audio==GX_AUD_FAULT||s->pending>GX_AUDIO_SLOTS)return terminal(s,true,true);
    if(s->audio==GX_AUD_CLOSED){
        if(s->pending)return terminal(s,true,true);
        return terminal(s,running||s->input_error,false);
    }
    if(s->audio!=GX_AUD_WAIT&&s->audio!=GX_AUD_READY)return terminal(s,true,true);
    /* READY on explicit shutdown or suspended gate is a provider contradiction;
       stop taking submissions and retain the domain, never declare it closed. */
    if(suspended&&s->audio==GX_AUD_READY)return terminal(s,true,true);
    return status(s);
}
gx_app_result gx_app_shutdown(gx_app *s){
    if(!valid(s))return GX_APP_REJECT;
    if(s->phase==GX_APP_CLOSED||s->phase==GX_APP_FAULT)return status(s);
    s->phase=GX_APP_DRAIN;s->gate=false;
    return tick_audio(s,true,false);
}
gx_app_result gx_app_step(gx_app *s,uint64_t frame,bool suspended,gx_app_frame *out){
    if(!valid(s)||!out||!outside(s,out,sizeof *out))return GX_APP_REJECT;
    if(s->phase!=GX_APP_RUN)return status(s);
    if(s->have_frame&&frame<=s->frame)return GX_APP_REJECT;
    gx_app_frame f={0};s->have_frame=true;s->frame=frame;s->gate=false;
    gx_input_status ir=s->ops.input_poll(s->ctx,frame,suspended,&f.input);
    if(ir!=GX_INPUT_OK||f.input.frame!=frame){
        s->input_error=true;s->phase=GX_APP_DRAIN;
        memset(&f.input,0,sizeof f.input);f.input.frame=frame;f.input.suspended=true;
    }else if(!f.input.running)s->phase=GX_APP_DRAIN;
    else s->gate=f.input.focused&&!f.input.suspended&&!suspended&&s->ops.still_current(s->ctx);
    gx_app_result r=tick_audio(s,!s->gate,s->phase==GX_APP_RUN);
    if(s->phase==GX_APP_RUN&&s->gate&&!s->ops.still_current(s->ctx)){s->gate=false;r=tick_audio(s,true,true);}
    if(s->phase==GX_APP_RUN&&s->gate&&s->save==GX_APP_SAVE_PENDING){
        gx_save_result q=s->ops.save_open(s->ctx);
        if(q==GX_SAVE_OK||q==GX_SAVE_RECOVERED||q==GX_SAVE_EMPTY)s->save=GX_APP_SAVE_READY;
        else{s->save=GX_APP_SAVE_REFUSED;save_status(s,q);}
    }
    f.phase=s->phase;f.save=s->save;f.audio=s->audio;f.audio_pending=s->pending;f.gate=s->gate;f.audio_retained=s->audio_retained;
    *out=f;return r;
}
static bool command(gx_app *s,uint64_t frame){
    if(!valid(s)||s->phase!=GX_APP_RUN||!s->have_frame||s->frame!=frame||!s->gate)return false;
    if(!s->ops.still_current(s->ctx)){s->gate=false;return false;}
    return true;
}
gx_audio_result gx_app_submit(gx_app *s,uint64_t frame,const void *pcm,size_t n){
    if(!valid(s))return GX_AUD_REJECT;
    if(s->phase==GX_APP_FAULT)return GX_AUD_FAULT;
    if(s->phase==GX_APP_CLOSED)return GX_AUD_CLOSED;
    if(!n||n>GX_AUDIO_MAX_FRAMES||!outside(s,pcm,n*GX_AUDIO_FRAME_BYTES))return GX_AUD_REJECT;
    if(!command(s,frame)||s->audio!=GX_AUD_READY)return GX_AUD_WAIT;
    gx_audio_result r=s->ops.audio_submit(s->ctx,pcm,n);
    s->pending=s->ops.audio_pending(s->ctx);
    if(r==GX_AUD_FAULT||s->pending>GX_AUDIO_SLOTS){s->audio=GX_AUD_FAULT;(void)terminal(s,true,true);return GX_AUD_FAULT;}
    if(r==GX_AUD_CLOSED||r==GX_AUD_READY){s->audio=GX_AUD_FAULT;(void)terminal(s,true,true);return GX_AUD_FAULT;}
    /* WAIT can mean queue full or audio wrapper focus recheck. Do not retry
       on this frame; next authoritative step refreshes READY/gate. */
    if(r==GX_AUD_WAIT)s->audio=GX_AUD_WAIT;
    return r;
}
gx_save_result gx_app_load(gx_app *s,uint64_t frame,void *dst,size_t cap,size_t *len,uint64_t *gen){
    if(!valid(s)||cap>GX_SAVE_MAX||!len||!gen||(uintptr_t)len%_Alignof(size_t)||(uintptr_t)gen%_Alignof(uint64_t)||!outside(s,dst,cap)||!outside(s,len,sizeof *len)||!outside(s,gen,sizeof *gen)||
       !separate(dst,cap,len,sizeof *len)||!separate(dst,cap,gen,sizeof *gen)||!separate(len,sizeof *len,gen,sizeof *gen))return GX_SAVE_REJECT;
    if(s->save==GX_APP_SAVE_QUARANTINE)return GX_SAVE_QUARANTINED;
    if(s->save!=GX_APP_SAVE_READY||!command(s,frame))return GX_SAVE_REJECT;
    gx_save_result r=s->ops.save_load(s->ctx,dst,cap,len,gen);save_status(s,r);return r;
}
gx_save_result gx_app_store(gx_app *s,uint64_t frame,const void *src,size_t len,uint64_t *gen){
    if(!valid(s)||len>GX_SAVE_MAX||!gen||(uintptr_t)gen%_Alignof(uint64_t)||!outside(s,src,len)||!outside(s,gen,sizeof *gen)||!separate(src,len,gen,sizeof *gen))return GX_SAVE_REJECT;
    if(s->save==GX_APP_SAVE_QUARANTINE)return GX_SAVE_QUARANTINED;
    if(s->save!=GX_APP_SAVE_READY||!command(s,frame))return GX_SAVE_REJECT;
    gx_save_result r=s->ops.save_store(s->ctx,src,len,gen);save_status(s,r);return r;
}
