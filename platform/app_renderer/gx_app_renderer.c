#include "gx_app_renderer.h"
#include <string.h>

#define GX_AR_REQUEST_CAP UINT64_C(25690112)
static bool span(const void*p,size_t n,size_t a){
    return p&&n&&a&&((uintptr_t)p%a)==0&&(uintptr_t)p<=UINTPTR_MAX-n;
}
static bool separate(const void*a,size_t n,const void*b,size_t m){
    return span(a,n,1)&&span(b,m,1)&&((uintptr_t)a+n<=(uintptr_t)b||(uintptr_t)b+m<=(uintptr_t)a);
}
static bool outside(const gx_app_renderer*s,const void*p,size_t n,size_t align){
    return span(p,n,align)&&separate(s,sizeof(*s),p,n);
}
static bool valid(const gx_app_renderer*s){
    return span(s,sizeof(*s),_Alignof(gx_app_renderer))&&s->self==s&&!s->busy;
}
static gx_ar_result leave(gx_app_renderer*s,gx_ar_result r){
    s->state.result=r;s->busy=false;return r;
}
static gx_ar_result retain(gx_app_renderer*s,gx_ar_cause c){
    s->state.cause=c;s->state.stop_requested=true;
    if(c==GX_AR_CAUSE_RENDER_STATUS||c==GX_AR_CAUSE_RENDER_OBSERVATION||c==GX_AR_CAUSE_RENDER_WAIT_LIMIT)
        s->state.renderer_phase=GX_RENDER_FAULT; /* unknown, keep last consistent snapshot separate */
    return leave(s,GX_AR_RETAINED);
}
static bool terminal(gx_ar_result r){return r==GX_AR_LOCAL_RETIRED||r==GX_AR_RETAINED;}
static void app_record(gx_app_renderer*s,gx_app_result r){
    s->state.app_result=r;s->state.app_phase=s->app.phase;
}
static bool complete_app_provider(gx_app_provider p){
    return p.input_init&&p.input_poll&&p.input_close&&p.still_current&&
      p.audio_init&&p.audio_tick&&p.audio_submit&&p.audio_pending;
}
static bool complete_renderer(gx_ar_renderer p){
    return (p.kind==GX_AR_PROVIDER_NATIVE||p.kind==GX_AR_PROVIDER_SYNTHETIC)&&
        p.open&&p.submit&&p.poll&&p.present&&p.retire_begin&&p.retire_poll&&p.close&&p.snapshot;
}
gx_ar_result gx_ar_start(gx_app_renderer*s,gx_app_provider app,void*actx,gx_input_config cfg,
                         gx_ar_renderer render,void*rctx,bool plus){
    if(!span(s,sizeof(*s),_Alignof(gx_app_renderer))||s->self||
       !complete_app_provider(app)||!complete_renderer(render)||
       !outside(s,actx,1,1)||!outside(s,rctx,1,1)||actx==rctx)return GX_AR_REJECT;
    memset(s,0,sizeof(*s));s->self=s;s->ops=render;s->render_ctx=rctx;s->stop_on_plus=plus;
    s->state.provider_class=render.kind;s->state.renderer_phase=GX_RENDER_UNUSED;s->busy=true;
    gx_app_result r=gx_app_start(&s->app,app,actx,cfg,false);
    app_record(s,r);
    if(r!=GX_APP_FRAME||s->app.phase!=GX_APP_RUN||s->app.save!=GX_APP_SAVE_OFF)
        return retain(s,GX_AR_CAUSE_APP_START);
    return leave(s,GX_AR_FRAME);
}
static bool admit_scene(const gx_app_renderer*s,const gx_render_scene*q){
    return outside(s,q,sizeof(*q),_Alignof(gx_render_scene))&&
      outside(s,q->vertices,q->vertices_bytes,_Alignof(gx_render_vertex))&&
      outside(s,q->indices,q->indices_bytes,_Alignof(uint16_t))&&
      outside(s,q->rgba8,q->rgba8_bytes,1)&&gx_render_check_scene(q)==GX_RENDER_OK;
}
/* All of these are declared observations, not independently measured pixels or
 * GPU completion. The native callback binds the project's existing API; the
 * synthetic callback cannot promote a test into a hardware observation. */
static bool observation(gx_app_renderer*s,gx_render_phase phase,uint32_t acquired,
                        uint32_t presents,uint32_t max,uint32_t waits,bool first){
    gx_render_snapshot q={0};
    if(s->ops.snapshot(s->render_ctx,&q)!=GX_RENDER_OK||
       q.phase!=phase||q.acquired!=acquired||q.present_calls!=presents||
       q.max_present_calls!=max||q.current_fence_wait_requests!=waits||
       q.upload_complete!=1||!q.owned_memblock_requested_bytes||
       q.owned_memblock_requested_bytes>GX_AR_REQUEST_CAP||
       (!first&&q.owned_memblock_requested_bytes!=s->state.renderer.owned_memblock_requested_bytes))return false;
    s->state.renderer=q;s->state.renderer_observed=true;s->state.renderer_phase=phase;return true;
}
static bool current(gx_app_renderer*s){
    const gx_app_frame*f=&s->state.app_frame;
    return s->state.have_app_frame&&s->app.phase==GX_APP_RUN&&s->app.have_frame&&
        s->app.frame==s->state.last_frame&&f->input.frame==s->state.last_frame&&
        f->phase==GX_APP_RUN&&f->gate&&s->app.gate&&f->input.running&&f->input.focused&&
        !f->input.suspended&&s->app.ops.still_current(s->app.ctx);
}
static bool app_frame_matches(gx_app_renderer*s,gx_app_result r,const gx_app_frame*f,uint64_t frame){
    if(f->input.frame!=frame||f->phase!=s->app.phase||f->gate!=s->app.gate||
       f->save!=GX_APP_SAVE_OFF||f->audio_retained!=s->app.audio_retained)return false;
    return (r==GX_APP_FRAME&&f->phase==GX_APP_RUN)||
           (r==GX_APP_DRAINING&&f->phase==GX_APP_DRAIN)||
           (r==GX_APP_DONE&&f->phase==GX_APP_CLOSED)||
           (r==GX_APP_FAILED&&f->phase==GX_APP_FAULT);
}
gx_ar_result gx_ar_frame(gx_app_renderer*s,uint64_t frame,bool suspended,const gx_render_scene*q){
    if(!valid(s)||s->state.result!=GX_AR_FRAME||s->state.stop_requested||
       (s->state.renderer_phase!=GX_RENDER_UNUSED&&s->state.renderer_phase!=GX_RENDER_IDLE)||
       (s->state.have_app_frame&&frame<=s->state.last_frame)||
       (q&&(s->state.renderer_ever_opened||!admit_scene(s,q))))return GX_AR_REJECT;
    s->busy=true;
    gx_app_frame f={0};gx_app_result a=gx_app_step(&s->app,frame,suspended,&f);
    app_record(s,a);
    if(!app_frame_matches(s,a,&f,frame))return retain(s,GX_AR_CAUSE_APP_STATUS);
    s->state.have_app_frame=true;s->state.last_frame=frame;s->state.app_frame=f;
    if(a==GX_APP_FAILED||f.audio_retained)return retain(s,GX_AR_CAUSE_APP_FAULT);
    if(a!=GX_APP_FRAME||(s->stop_on_plus&&(f.input.pressed&GX_BTN_PLUS))){
        s->state.stop_requested=true;return leave(s,GX_AR_PROGRESS);
    }
    if(suspended||!current(s))return leave(s,GX_AR_FRAME);
    if(!s->state.renderer_ever_opened){
        if(!q)return leave(s,GX_AR_FRAME);
        /* Unused renderer is explicit caller precondition. REFUSED only means
         * no new create; do not mark previously retained state as released. */
        gx_render_result r=s->ops.open(s->render_ctx,q);
        if(r==GX_RENDER_REFUSED)return leave(s,GX_AR_FRAME);
        if(r!=GX_RENDER_OK){s->state.renderer_phase=GX_RENDER_FAULT;return retain(s,GX_AR_CAUSE_RENDER_STATUS);}
        s->state.renderer_ever_opened=true;
        if(!observation(s,GX_RENDER_IDLE,0,0,q->max_present_calls,0,true))
            return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
        /* Open may have blocked/focus may have changed. No second app hook. */
        if(!current(s))return leave(s,GX_AR_FRAME);
    }
    const gx_render_snapshot before=s->state.renderer;
    if(before.present_calls>=before.max_present_calls){
        s->state.stop_requested=true;return leave(s,GX_AR_PROGRESS);
    }
    /* Gate is caller's current assertion, not an external freshness token. */
    gx_render_result r=s->ops.submit(s->render_ctx,1);
    if(r==GX_RENDER_REFUSED){
        if(!observation(s,GX_RENDER_IDLE,0,before.present_calls,before.max_present_calls,before.current_fence_wait_requests,false))
            return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
        return leave(s,GX_AR_FRAME);
    }
    if(r!=GX_RENDER_OK){s->state.renderer_phase=GX_RENDER_FAULT;return retain(s,GX_AR_CAUSE_RENDER_STATUS);}
    if(!observation(s,GX_RENDER_IN_FLIGHT,1,before.present_calls,before.max_present_calls,0,false))
        return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
    return leave(s,GX_AR_PROGRESS);
}
gx_ar_result gx_ar_request_stop(gx_app_renderer*s){
    if(!valid(s))return GX_AR_REJECT;
    if(terminal(s->state.result))return s->state.result;
    s->state.stop_requested=true;s->state.result=GX_AR_PROGRESS;return GX_AR_PROGRESS;
}
static gx_ar_result poll_one(gx_app_renderer*s,bool retirement){
    gx_render_snapshot b=s->state.renderer;
    const gx_render_phase wait_phase=retirement?GX_RENDER_DRAIN_PENDING:GX_RENDER_IN_FLIGHT;
    const gx_render_phase done_phase=retirement?GX_RENDER_GPU_FENCE_DONE_WINDOW_OWNS:GX_RENDER_READY;
    if(b.current_fence_wait_requests>=GX_AR_FENCE_LIMIT)return retain(s,GX_AR_CAUSE_RENDER_WAIT_LIMIT);
    gx_render_result r=retirement?s->ops.retire_poll(s->render_ctx):s->ops.poll(s->render_ctx);
    uint32_t n=b.current_fence_wait_requests+1;
    if(r==GX_RENDER_TIMEOUT&&n>=GX_AR_FENCE_LIMIT)return retain(s,GX_AR_CAUSE_RENDER_WAIT_LIMIT);
    if(r!=GX_RENDER_OK&&r!=GX_RENDER_TIMEOUT){s->state.renderer_phase=GX_RENDER_FAULT;return retain(s,GX_AR_CAUSE_RENDER_STATUS);}
    if(!observation(s,r==GX_RENDER_OK?done_phase:wait_phase,retirement?0:1,b.present_calls,b.max_present_calls,n,false))
        return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
    return leave(s,GX_AR_PROGRESS);
}
gx_ar_result gx_ar_progress(gx_app_renderer*s){
    if(!valid(s))return GX_AR_REJECT;
    if(terminal(s->state.result))return s->state.result;
    if(s->state.result!=GX_AR_PROGRESS)return GX_AR_REJECT;
    s->busy=true;
    gx_render_snapshot b=s->state.renderer;
    gx_render_result r;
    switch(s->state.renderer_phase){
    case GX_RENDER_IN_FLIGHT:return poll_one(s,false);
    case GX_RENDER_READY:
        r=s->ops.present(s->render_ctx);
        if(r!=GX_RENDER_OK){s->state.renderer_phase=GX_RENDER_FAULT;return retain(s,GX_AR_CAUSE_RENDER_STATUS);}
        if(b.present_calls>=b.max_present_calls||
          !observation(s,GX_RENDER_IDLE,0,b.present_calls+1,b.max_present_calls,b.current_fence_wait_requests,false))
            return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
        if(s->state.renderer.present_calls==b.max_present_calls)s->state.stop_requested=true;
        return leave(s,s->state.stop_requested?GX_AR_PROGRESS:GX_AR_FRAME);
    case GX_RENDER_IDLE:
        if(!s->state.stop_requested)return retain(s,GX_AR_CAUSE_RENDER_STATUS);
        r=s->ops.retire_begin(s->render_ctx);
        if(r!=GX_RENDER_OK){s->state.renderer_phase=GX_RENDER_FAULT;return retain(s,GX_AR_CAUSE_RENDER_STATUS);}
        if(!observation(s,GX_RENDER_DRAIN_PENDING,0,b.present_calls,b.max_present_calls,0,false))
            return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
        return leave(s,GX_AR_PROGRESS);
    case GX_RENDER_DRAIN_PENDING:return poll_one(s,true);
    case GX_RENDER_GPU_FENCE_DONE_WINDOW_OWNS:
        r=s->ops.close(s->render_ctx);
        if(r!=GX_RENDER_OK){s->state.renderer_phase=GX_RENDER_FAULT;return retain(s,GX_AR_CAUSE_RENDER_STATUS);}
        if(!observation(s,GX_RENDER_NORMAL_CLOSED,0,b.present_calls,b.max_present_calls,b.current_fence_wait_requests,false))
            return retain(s,GX_AR_CAUSE_RENDER_OBSERVATION);
        return leave(s,GX_AR_PROGRESS);
    case GX_RENDER_UNUSED:case GX_RENDER_NORMAL_CLOSED:break;
    default:return retain(s,GX_AR_CAUSE_RENDER_STATUS);
    }
    /* Explicit app shutdown only after the renderer never opened or its
     * normal API close returned with matching observation. Natural input exit
     * may already have drained app while renderer was idle (never acquired). */
    if(!s->state.stop_requested)return retain(s,GX_AR_CAUSE_APP_STATUS);
    if(s->app.phase==GX_APP_FAULT||s->app.audio_retained)return retain(s,GX_AR_CAUSE_APP_FAULT);
    if(s->app.phase==GX_APP_CLOSED){
        if(s->app.pending||s->app.audio_live||s->app.input_live||s->app.audio!=GX_AUD_CLOSED)
            return retain(s,GX_AR_CAUSE_APP_STATUS);
        return leave(s,GX_AR_LOCAL_RETIRED);
    }
    if(s->app.phase!=GX_APP_RUN&&s->app.phase!=GX_APP_DRAIN)
        return retain(s,GX_AR_CAUSE_APP_STATUS);
    if(s->state.app_shutdown_calls>=GX_AR_APP_DRAIN_LIMIT)
        return retain(s,GX_AR_CAUSE_APP_DRAIN_LIMIT);
    s->state.app_shutdown_calls++;
    gx_app_result a=gx_app_shutdown(&s->app);app_record(s,a);
    if(a==GX_APP_FAILED||s->app.phase==GX_APP_FAULT||s->app.audio_retained)
        return retain(s,GX_AR_CAUSE_APP_FAULT);
    if(a==GX_APP_DONE&&s->app.phase==GX_APP_CLOSED&&!s->app.pending&&!s->app.audio_live&&
       !s->app.input_live&&s->app.audio==GX_AUD_CLOSED)return leave(s,GX_AR_LOCAL_RETIRED);
    if(a!=GX_APP_DRAINING||s->app.phase!=GX_APP_DRAIN)return retain(s,GX_AR_CAUSE_APP_STATUS);
    return leave(s,GX_AR_PROGRESS);
}
bool gx_ar_get_snapshot(const gx_app_renderer*s,gx_ar_snapshot*out){
    if(!valid(s)||!outside(s,out,sizeof(*out),_Alignof(gx_ar_snapshot)))return false;
    *out=s->state;return true;
}
