/* HOST ONLY. Actual gx_app, gx_input, gx_audio and scene contract execute.
 * Every renderer callback below is a synthetic declaration/control. It never
 * calls a GPU, never constitutes hardware success, never opens a window. */
#include "gx_app_renderer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {char log[4096];size_t n;} Tape;
static void mark(Tape*t,char c){assert(t->n+1<sizeof(t->log));t->log[t->n++]=c;t->log[t->n]=0;}
typedef struct {
    gx_input_state input;
    gx_audio audio;
    gx_input_raw raw;
    Tape*t;
    unsigned input_polls,input_closes,audio_closes,shutdown_ticks;
    bool bad_audio_release,force_audio_wait,init_fail;
} AppCtx;
typedef struct {
    Tape*t;AppCtx*a;gx_app_renderer *bridge;
    gx_render_snapshot snap;
    unsigned opens,submits,polls,presents,begins,retires,closes,shots;
    unsigned timeouts,retire_timeouts;
    bool refuse_open,refuse_submit,lose_focus_on_open,fail_poll,bad_submit_snapshot,
      reenter,always_timeout;
} RenderCtx;
typedef struct {gx_app_renderer bridge;AppCtx a;RenderCtx r;Tape tape;} Fixture;
static Fixture cases[9];
static const gx_render_vertex vertices[3]={
 {{-.5f,-.5f,.5f},{0,0},{1,0,0}},{{.6f,-.5f,.5f},{1,0},{0,1,0}},{{0,.6f,.5f},{0.5f,1},{0,0,1}}
};
static const uint16_t idx[3]={0,1,2};
static const uint8_t tex[8*8*4]={255,127,80,255};
static gx_render_scene scene(unsigned cap){
 return (gx_render_scene){.abi=GX_RENDER_ABI,.vertex_count=3,.index_count=3,.draw_count=1,
 .texture_width=8,.texture_height=8,.max_present_calls=cap,.vertices=vertices,.vertices_bytes=sizeof(vertices),
 .indices=idx,.indices_bytes=sizeof(idx),.rgba8=tex,.rgba8_bytes=sizeof(tex),
 .clip_from_model={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1},.draws={{0,3}}};
}
static gx_input_status iinit(void*p,gx_input_config cfg){AppCtx*a=p;mark(a->t,'I');return gx_input_init(&a->input,cfg);}
static gx_input_status ipoll(void*p,uint64_t f,bool susp,gx_input_frame*out){
 AppCtx*a=p;mark(a->t,'i');a->input_polls++;
 gx_input_raw raw=a->raw;raw.suspended=raw.suspended||susp;
 return gx_input_update(&a->input,f,&raw,out);
}
static void iclose(void*p){AppCtx*a=p;mark(a->t,'X');a->input_closes++;a->input.live=false;}
static bool current(void*p){AppCtx*a=p;mark(a->t,'g');return a->input.live&&a->raw.focused&&a->raw.running&&!a->raw.suspended;}
static bool a_start(void*p){mark(((AppCtx*)p)->t,'A');return true;}
static bool a_stop(void*p){mark(((AppCtx*)p)->t,'T');return true;}
static bool a_flush(void*p){mark(((AppCtx*)p)->t,'F');return true;}
static bool a_append(void*p,uint32_t slot,const void*d,size_t n){(void)p;(void)slot;(void)d;(void)n;assert(!"no PCM submitted in this diagnostic");return false;}
static int a_release(void*p,uint32_t*slot){(void)slot;AppCtx*a=p;mark(a->t,'r');return a->bad_audio_release?-1:0;}
static void a_close(void*p){AppCtx*a=p;mark(a->t,'Z');a->audio_closes++;}
static bool ainit(void*p){AppCtx*a=p;mark(a->t,'J');if(a->init_fail)return false;
 return gx_audio_init(&a->audio,(gx_audio_provider){a_start,a_stop,a_flush,a_append,a_release,a_close},a,GX_AUDIO_RATE,GX_AUDIO_CHANNELS,GX_AUDIO_PCM_S16LE);}
static gx_audio_result atick(void*p,bool susp,bool running){
 AppCtx*a=p;mark(a->t,'a');if(!running)a->shutdown_ticks++;
 if(a->force_audio_wait&&!running)return GX_AUD_WAIT; /* synthetic nonterminal audio declaration */
 return gx_audio_update(&a->audio,a->raw.focused,susp,running);
}
static gx_audio_result asubmit(void*p,const void*d,size_t n){return gx_audio_submit(&((AppCtx*)p)->audio,d,n);}
static uint32_t apending(void*p){AppCtx*a=p;return a->force_audio_wait?1u:gx_audio_pending(&a->audio);}
static gx_app_provider app_ops(void){return (gx_app_provider){.input_init=iinit,.input_poll=ipoll,.input_close=iclose,.still_current=current,.audio_init=ainit,.audio_tick=atick,.audio_submit=asubmit,.audio_pending=apending};}
static gx_render_result ropen(void*p,const gx_render_scene*q){
 RenderCtx*r=p;mark(r->t,'O');r->opens++;assert(r->snap.phase==GX_RENDER_UNUSED&&gx_render_check_scene(q)==GX_RENDER_OK);
 if(r->refuse_open){r->refuse_open=false;return GX_RENDER_REFUSED;}
 r->snap=(gx_render_snapshot){.phase=GX_RENDER_IDLE,.upload_complete=1,.max_present_calls=q->max_present_calls,.owned_memblock_requested_bytes=1000000};
 if(r->lose_focus_on_open){r->a->raw.focused=false;r->lose_focus_on_open=false;}
 return GX_RENDER_OK;
}
static gx_render_result rsubmit(void*p,uint32_t gate){
 RenderCtx*r=p;mark(r->t,'S');r->submits++;assert(gate==1&&r->snap.phase==GX_RENDER_IDLE&&!r->snap.acquired);
 if(r->reenter){
  gx_ar_snapshot out;memset(&out,0xa5,sizeof out);gx_ar_snapshot old;memcpy(&old,&out,sizeof out);
  assert(gx_ar_request_stop(r->bridge)==GX_AR_REJECT&&!gx_ar_get_snapshot(r->bridge,&out)&&!memcmp(&out,&old,sizeof out));
  r->reenter=false;
 }
 if(r->refuse_submit){r->refuse_submit=false;return GX_RENDER_REFUSED;}
 r->snap.phase=GX_RENDER_IN_FLIGHT;r->snap.acquired=1;r->snap.current_fence_wait_requests=0;
 return GX_RENDER_OK;
}
static gx_render_result rpoll(void*p){
 RenderCtx*r=p;mark(r->t,'P');r->polls++;assert(r->snap.phase==GX_RENDER_IN_FLIGHT&&r->snap.acquired);
 r->snap.current_fence_wait_requests++;
 if(r->fail_poll){r->snap.phase=GX_RENDER_FAULT;return GX_RENDER_QUARANTINED;}
 if(r->always_timeout)return GX_RENDER_TIMEOUT; /* deliberately contradict 20th native wait */
 if(r->timeouts){r->timeouts--;return GX_RENDER_TIMEOUT;}
 r->snap.phase=GX_RENDER_READY;return GX_RENDER_OK;
}
static gx_render_result rpresent(void*p){
 RenderCtx*r=p;mark(r->t,'V');r->presents++;assert(r->snap.phase==GX_RENDER_READY&&r->snap.acquired);
 r->snap.phase=GX_RENDER_IDLE;r->snap.acquired=0;r->snap.present_calls++;return GX_RENDER_OK;
}
static gx_render_result rbegin(void*p){
 RenderCtx*r=p;mark(r->t,'B');r->begins++;assert(r->snap.phase==GX_RENDER_IDLE&&!r->snap.acquired);
 r->snap.phase=GX_RENDER_DRAIN_PENDING;r->snap.current_fence_wait_requests=0;return GX_RENDER_OK;
}
static gx_render_result rretire(void*p){
 RenderCtx*r=p;mark(r->t,'R');r->retires++;assert(r->snap.phase==GX_RENDER_DRAIN_PENDING&&!r->snap.acquired);
 r->snap.current_fence_wait_requests++;if(r->retire_timeouts){r->retire_timeouts--;return GX_RENDER_TIMEOUT;}
 r->snap.phase=GX_RENDER_GPU_FENCE_DONE_WINDOW_OWNS;return GX_RENDER_OK;
}
static gx_render_result rclose(void*p){
 RenderCtx*r=p;mark(r->t,'C');r->closes++;assert(r->snap.phase==GX_RENDER_GPU_FENCE_DONE_WINDOW_OWNS&&!r->snap.acquired);
 r->snap.phase=GX_RENDER_NORMAL_CLOSED;return GX_RENDER_OK;
}
static gx_render_result shot(void*p,gx_render_snapshot*out){
 RenderCtx*r=p;mark(r->t,'?');r->shots++;*out=r->snap;
 if(r->bad_submit_snapshot&&out->phase==GX_RENDER_IN_FLIGHT)out->acquired=0;
 return GX_RENDER_OK;
}
static gx_ar_renderer render_ops(void){return (gx_ar_renderer){GX_AR_PROVIDER_SYNTHETIC,ropen,rsubmit,rpoll,rpresent,rbegin,rretire,rclose,shot};}
static gx_ar_snapshot obs(Fixture*f){gx_ar_snapshot q;assert(gx_ar_get_snapshot(&f->bridge,&q));assert(q.provider_class==GX_AR_PROVIDER_SYNTHETIC);return q;}
static Fixture*start(unsigned n,bool plus){
 Fixture*f=cases+n;f->a.t=&f->tape;f->r.t=&f->tape;f->r.a=&f->a;f->r.bridge=&f->bridge;
 f->a.raw=(gx_input_raw){.sources=GX_INPUT_SOURCE_NO1,.style=1,.connected=true,.focused=true,.running=true};
 assert(gx_ar_start(&f->bridge,app_ops(),&f->a,(gx_input_config)GX_INPUT_DEFAULT_CONFIG,render_ops(),&f->r,plus)==GX_AR_FRAME);
 return f;
}
static gx_ar_result frame(Fixture*f,uint64_t id,bool suspend,const gx_render_scene*q){return gx_ar_frame(&f->bridge,id,suspend,q);}
static gx_ar_result progress(Fixture*f){return gx_ar_progress(&f->bridge);}
static gx_ar_result stop(Fixture*f){return gx_ar_request_stop(&f->bridge);}
static gx_ar_result drain(Fixture*f){
 gx_ar_result r=GX_AR_PROGRESS;unsigned n=0;
 while(r==GX_AR_PROGRESS&&n++<200)r=progress(f);
 assert(n<200);return r;
}
static unsigned finish_frame(Fixture*f){
 unsigned n=0;gx_ar_result r=GX_AR_PROGRESS;
 while(r==GX_AR_PROGRESS&&obs(f).renderer_phase!=GX_RENDER_IDLE&&n++<23)r=progress(f);
 assert(n<=22&&obs(f).renderer_phase==GX_RENDER_IDLE);return n;
}
static void no_more(Fixture*f,gx_ar_cause cause){
 size_t n=f->tape.n;gx_ar_snapshot q=obs(f);assert(q.result==GX_AR_RETAINED&&q.cause==cause);
 if(cause==GX_AR_CAUSE_RENDER_STATUS||cause==GX_AR_CAUSE_RENDER_OBSERVATION||cause==GX_AR_CAUSE_RENDER_WAIT_LIMIT)assert(q.renderer_phase==GX_RENDER_FAULT);
 assert(frame(f,999,false,NULL)==GX_AR_REJECT&&progress(f)==GX_AR_RETAINED&&stop(f)==GX_AR_RETAINED);
 assert(f->tape.n==n&&f->r.closes==0&&f->a.shutdown_ticks==0);
}
int main(void){
 gx_render_scene q=scene(5);
 Fixture*f=start(0,true);
 gx_render_scene invalid=q;invalid.index_count=4;
 size_t n=f->tape.n;assert(frame(f,1,false,&invalid)==GX_AR_REJECT&&f->tape.n==n);
 assert(frame(f,1,true,&q)==GX_AR_FRAME&&f->r.opens==0);
 n=f->tape.n;assert(frame(f,1,false,&q)==GX_AR_REJECT&&f->tape.n==n);
 f->r.timeouts=1;f->r.retire_timeouts=1;f->r.reenter=true;
 assert(frame(f,2,false,&q)==GX_AR_PROGRESS&&f->r.opens==1&&f->r.submits==1);
 n=f->tape.n;assert(frame(f,3,false,NULL)==GX_AR_REJECT&&f->tape.n==n);
 assert(stop(f)==GX_AR_PROGRESS&&f->tape.n==n);
 assert(progress(f)==GX_AR_PROGRESS&&obs(f).renderer_phase==GX_RENDER_IN_FLIGHT);
 assert(progress(f)==GX_AR_PROGRESS&&obs(f).renderer_phase==GX_RENDER_READY);
 assert(progress(f)==GX_AR_PROGRESS&&obs(f).renderer_phase==GX_RENDER_IDLE);
 assert(drain(f)==GX_AR_LOCAL_RETIRED);
 assert(f->a.input_polls==2&&f->r.polls==2&&f->r.presents==1&&f->r.begins==1&&f->r.retires==2&&f->r.closes==1);
 assert(f->a.input_closes==1&&f->a.audio_closes==1&&f->a.shutdown_ticks==1);
 assert(strchr(f->tape.log,'V')<strchr(f->tape.log,'B')&&strchr(f->tape.log,'C')<strchr(f->tape.log,'Z')&&strchr(f->tape.log,'Z')<strchr(f->tape.log,'X'));
 n=f->tape.n;assert(progress(f)==GX_AR_LOCAL_RETIRED&&stop(f)==GX_AR_LOCAL_RETIRED&&f->tape.n==n);
 puts("SYNTHETIC renderer: suspended/stale/reentrant refusal; frame fully completed before explicit renderer retire then app close.");
 f=start(1,false);q=scene(1);f->r.refuse_open=true;f->r.lose_focus_on_open=true;
 assert(frame(f,1,false,&q)==GX_AR_FRAME&&f->r.opens==1&&f->r.submits==0);
 assert(frame(f,2,false,&q)==GX_AR_FRAME&&f->r.opens==2&&f->r.submits==0&&obs(f).renderer_phase==GX_RENDER_IDLE);
 f->a.raw.focused=true;f->r.refuse_submit=true;
 assert(frame(f,3,false,NULL)==GX_AR_FRAME&&f->r.submits==1);
 assert(frame(f,4,false,NULL)==GX_AR_PROGRESS&&f->r.submits==2);
 assert(finish_frame(f)==2&&obs(f).stop_requested);
 assert(drain(f)==GX_AR_LOCAL_RETIRED&&f->r.presents==1);
 puts("SYNTHETIC renderer: fresh gate rechecked after open; open/submit refusal; present cap used without extra app hook.");
 f=start(2,false);q=scene(4);
 assert(frame(f,1,false,&q)==GX_AR_PROGRESS&&finish_frame(f)==2);
 f->a.raw.running=false;assert(frame(f,2,false,NULL)==GX_AR_PROGRESS);
 assert(obs(f).app_phase==GX_APP_CLOSED&&f->r.submits==1&&f->a.input_closes==1);
 assert(drain(f)==GX_AR_LOCAL_RETIRED&&f->r.closes==1&&f->a.shutdown_ticks==1);
 assert(strchr(f->tape.log,'X')<strchr(f->tape.log,'B'));
 puts("SYNTHETIC renderer: natural input exit drains idle app first; renderer still retired, never an acquired frame.");
 f=start(3,true);q=scene(5);
 assert(frame(f,1,false,&q)==GX_AR_PROGRESS&&finish_frame(f)==2);
 f->a.raw.held=f->a.raw.down=GX_BTN_PLUS;
 assert(frame(f,2,false,NULL)==GX_AR_PROGRESS&&obs(f).stop_requested&&f->r.submits==1);
 assert(drain(f)==GX_AR_LOCAL_RETIRED);
 puts("SYNTHETIC renderer: actual portable input Plus edge stops before a new submit.");
 f=start(4,false);q=scene(9);f->r.fail_poll=true;
 assert(frame(f,1,false,&q)==GX_AR_PROGRESS&&progress(f)==GX_AR_RETAINED);
 no_more(f,GX_AR_CAUSE_RENDER_STATUS);
 f=start(5,false);f->r.bad_submit_snapshot=true;
 assert(frame(f,1,false,&q)==GX_AR_RETAINED);no_more(f,GX_AR_CAUSE_RENDER_OBSERVATION);
 f=start(6,false);f->r.always_timeout=true;
 assert(frame(f,1,false,&q)==GX_AR_PROGRESS);
 for(unsigned i=1;i<20;i++)assert(progress(f)==GX_AR_PROGRESS);
 assert(progress(f)==GX_AR_RETAINED&&f->r.polls==20);no_more(f,GX_AR_CAUSE_RENDER_WAIT_LIMIT);
 puts("SYNTHETIC renderer: fault, contradictory acquisition observation, and wait-limit each retain without cleanup or new calls.");
 f=start(7,false);assert(frame(f,1,false,&q)==GX_AR_PROGRESS&&finish_frame(f)==2);
 f->a.bad_audio_release=true;assert(frame(f,2,false,NULL)==GX_AR_RETAINED);
 no_more(f,GX_AR_CAUSE_APP_FAULT);
 assert(f->a.audio_closes==0);
 f=start(8,false);f->a.force_audio_wait=true;
 assert(stop(f)==GX_AR_PROGRESS);
 for(unsigned i=0;i<GX_AR_APP_DRAIN_LIMIT;i++)assert(progress(f)==GX_AR_PROGRESS);
 assert(progress(f)==GX_AR_RETAINED&&f->a.shutdown_ticks==GX_AR_APP_DRAIN_LIMIT);
 n=f->tape.n;assert(progress(f)==GX_AR_RETAINED&&stop(f)==GX_AR_RETAINED&&f->tape.n==n);
 assert(obs(f).cause==GX_AR_CAUSE_APP_DRAIN_LIMIT&&f->r.opens==0&&f->a.input_closes==0);
 puts("SYNTHETIC renderer: actual portable audio fault and bounded nonterminal app drain never report normal exit.");
 puts("HOST INTEGRATION PASS: typed synthetic renderer declarations only; no GPU/window/device execution.");
 return 0;
}
