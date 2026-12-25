#include "gx_dispatch.h"
#include <string.h>
_Static_assert(ATOMIC_INT_LOCK_FREE==2&&ATOMIC_BOOL_LOCK_FREE==2,"dispatch requires lock-free state/cancel atomics");
static bool valid(const gx_dispatch *s){return s&&s->self==s;}
static bool owner(const gx_dispatch *s){return pthread_equal(pthread_self(),s->owner)!=0;}
static bool worker(const gx_dispatch *s){return pthread_equal(pthread_self(),s->worker)!=0;}
static bool range(const void *p,size_t n){return !n||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    return range(a,na)&&range(b,nb)&&(!na||!nb||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a);
}
static bool outside(const gx_dispatch *s,const void *p,size_t n){return separate(s,sizeof *s,p,n);}
static unsigned phase(const gx_dispatch *s){return atomic_load_explicit(&s->phase,memory_order_acquire);}
static unsigned state(const gx_dp_slot *q){return atomic_load_explicit(&q->state,memory_order_acquire);}
static bool cancelled(const gx_dp_slot *q){return atomic_load_explicit(&q->cancel,memory_order_acquire);}
static bool detached(const gx_dispatch *s){return atomic_load_explicit(&s->worker_detached,memory_order_acquire);}
bool gx_dispatch_init(gx_dispatch *s,pthread_t w,gx_dp_read read,void *ctx,uint64_t domain,uint64_t gen,uint64_t total){
    if(!s||s->self||!read||!domain||!gen)return false;
    pthread_t me=pthread_self();
#if defined(__SWITCH__)
    /* Installed newlib can return a null identity before its thread-self hook
       is installed. Never admit unavailable native identity as an owner. */
    if(!me||!w)return false;
#endif
    if(pthread_equal(me,w))return false;
    memset(s,0,sizeof *s);s->self=s;s->owner=me;s->worker=w;s->provider=read;s->ctx=ctx;s->domain=domain;s->generation=gen;s->total=total;
    atomic_init(&s->phase,GX_DP_OPEN);atomic_init(&s->worker_detached,false);
    for(unsigned i=0;i<GX_DISPATCH_SLOTS;i++){atomic_init(&s->slots[i].state,GX_DP_FREE);atomic_init(&s->slots[i].cancel,false);}
    return true;
}
static gx_dp_result check_worker(const gx_dispatch *s){
    if(!valid(s))return GX_DP_REJECT;
    if(!worker(s))return GX_DP_WRONG_THREAD;
    if(detached(s))return GX_DP_DONE;
    unsigned p=phase(s);if(p==GX_DP_POISON)return GX_DP_QUARANTINED;
    return p==GX_DP_CLOSED?GX_DP_DONE:GX_DP_READY;
}
static gx_dp_result check_owner(const gx_dispatch *s){
    if(!valid(s))return GX_DP_REJECT;
    if(!owner(s))return GX_DP_WRONG_THREAD;
    if(s->pumping)return GX_DP_REENTRANT;
    unsigned p=phase(s);if(p==GX_DP_POISON)return GX_DP_QUARANTINED;
    return p==GX_DP_CLOSED?GX_DP_DONE:GX_DP_READY;
}
static gx_dp_slot *match(gx_dispatch *s,gx_dp_ticket t,unsigned *st){
    if(t.domain!=s->domain||!t.serial||t.slot>=GX_DISPATCH_SLOTS)return NULL;
    gx_dp_slot *q=&s->slots[t.slot];*st=state(q);
    if(*st==GX_DP_FREE||*st==GX_DP_WRITING||q->serial!=t.serial)return NULL;
    return q;
}
gx_dp_result gx_dispatch_submit(gx_dispatch *s,gx_dp_request r,gx_dp_ticket *out){
    gx_dp_result v=check_worker(s);if(v!=GX_DP_READY)return v;
    if(phase(s)!=GX_DP_OPEN)return phase(s)==GX_DP_POISON?GX_DP_QUARANTINED:GX_DP_STOPPING;
    if(!out||(uintptr_t)out%_Alignof(gx_dp_ticket)||!outside(s,out,sizeof *out)||!r.bytes||r.bytes>GX_DISPATCH_MAX_READ||
       r.generation!=s->generation||r.offset>s->total||r.bytes>s->total-r.offset)return GX_DP_REJECT;
    if(s->serial==UINT64_MAX)return GX_DP_CAPACITY;
    for(unsigned i=0;i<GX_DISPATCH_SLOTS;i++){
        gx_dp_slot *q=&s->slots[i];
        if(state(q)!=GX_DP_FREE)continue;
        /* Single submitter, owner never takes FREE/WRITING. */
        atomic_store_explicit(&q->state,GX_DP_WRITING,memory_order_release);
        unsigned p=phase(s);
        if(p!=GX_DP_OPEN){
            /* No backend has seen this reservation; if poison retain even it. */
            atomic_store_explicit(&q->state,p==GX_DP_POISON?GX_DP_RETAINED:GX_DP_FREE,memory_order_release);
            return p==GX_DP_POISON?GX_DP_QUARANTINED:GX_DP_STOPPING;
        }
        q->serial=++s->serial;q->request=r;
        atomic_store_explicit(&q->cancel,false,memory_order_relaxed);
        *out=(gx_dp_ticket){s->domain,q->serial,i};
        atomic_store_explicit(&q->state,GX_DP_QUEUED,memory_order_release);return GX_DP_SUBMITTED;
    }
    return GX_DP_CAPACITY;
}
gx_dp_result gx_dispatch_poll(gx_dispatch *s,gx_dp_ticket t,gx_dp_completion *out){
    gx_dp_result v=check_worker(s);if(v!=GX_DP_READY)return v;
    unsigned st;gx_dp_slot *q=match(s,t,&st);if(!q)return GX_DP_STALE;
    if(st==GX_DP_RETAINED)return GX_DP_QUARANTINED;
    if(st!=GX_DP_COMPLETE)return GX_DP_PENDING;
    if(!out||(uintptr_t)out%_Alignof(gx_dp_completion)||!outside(s,out,sizeof *out))return GX_DP_REJECT;
    *out=q->completion;return GX_DP_READY;
}
gx_dp_result gx_dispatch_collect(gx_dispatch *s,gx_dp_ticket t,void *dst,size_t cap,gx_dp_completion *out){
    gx_dp_result v=check_worker(s);if(v!=GX_DP_READY)return v;
    unsigned st;gx_dp_slot *q=match(s,t,&st);if(!q)return GX_DP_STALE;
    if(st==GX_DP_RETAINED)return GX_DP_QUARANTINED;
    if(st!=GX_DP_COMPLETE)return GX_DP_PENDING;
    if(!out||(uintptr_t)out%_Alignof(gx_dp_completion)||!outside(s,out,sizeof *out)||cap>GX_DISPATCH_MAX_READ||
       !outside(s,dst,cap)||!separate(dst,cap,out,sizeof *out))return GX_DP_REJECT;
    if(q->completion.result==GX_DP_JOB_OK&&cap<q->completion.actual)return GX_DP_CAPACITY;
    /* Collection linearizes at the final observed phase check. A later poison
       on a DIFFERENT slot cannot revoke an already-known completion. */
    if(phase(s)==GX_DP_POISON)return GX_DP_QUARANTINED;
    if(q->completion.result==GX_DP_JOB_OK)memcpy(dst,q->stage,q->completion.actual);
    *out=q->completion;
    atomic_store_explicit(&q->state,GX_DP_FREE,memory_order_release);return GX_DP_COLLECTED;
}
gx_dp_result gx_dispatch_cancel(gx_dispatch *s,gx_dp_ticket t){
    gx_dp_result v=check_worker(s);if(v!=GX_DP_READY)return v;
    unsigned st;gx_dp_slot *q=match(s,t,&st);if(!q)return GX_DP_STALE;
    if(st==GX_DP_RETAINED)return GX_DP_QUARANTINED;
    if(st==GX_DP_COMPLETE)return GX_DP_TOO_LATE;
    if(st!=GX_DP_QUEUED&&st!=GX_DP_RUNNING)return GX_DP_REJECT;
    atomic_store_explicit(&q->cancel,true,memory_order_release);return GX_DP_REQUESTED;
}
static void complete(gx_dp_slot *q,gx_dp_job_result outcome,size_t n){
    q->completion=(gx_dp_completion){q->request,outcome,n};
    atomic_store_explicit(&q->state,GX_DP_COMPLETE,memory_order_release);
}
static bool poison(gx_dispatch *s,gx_dp_slot *q){
    atomic_store_explicit(&s->phase,GX_DP_POISON,memory_order_release);
    atomic_store_explicit(&q->state,GX_DP_RETAINED,memory_order_release);return false;
}
static bool perform(gx_dispatch *s,gx_dp_slot *q){
    if(phase(s)==GX_DP_STOP||cancelled(q)){complete(q,GX_DP_JOB_CANCELLED,0);return true;}
    size_t n=0;gx_dp_provider_result v=s->provider(s->ctx,q->request,q->stage,&n,&q->cancel);
    if(v==GX_DP_PROVIDER_AMBIGUOUS||(unsigned)v>GX_DP_PROVIDER_AMBIGUOUS||n>q->request.bytes)return poison(s,q);
    if(cancelled(q)||v==GX_DP_PROVIDER_CANCELLED){complete(q,GX_DP_JOB_CANCELLED,0);return true;}
    if(v==GX_DP_PROVIDER_OK&&n==q->request.bytes){complete(q,GX_DP_JOB_OK,n);return true;}
    if(v==GX_DP_PROVIDER_SHORT||v==GX_DP_PROVIDER_OK){complete(q,GX_DP_JOB_SHORT,0);return true;}
    complete(q,GX_DP_JOB_IO,0);return true;
}
gx_dp_result gx_dispatch_pump(gx_dispatch *s,unsigned budget,unsigned *processed){
    gx_dp_result v=check_owner(s);if(v!=GX_DP_READY)return v;
    if(!budget||budget>GX_DISPATCH_SLOTS||!processed||(uintptr_t)processed%_Alignof(unsigned)||!outside(s,processed,sizeof *processed))return GX_DP_REJECT;
    s->pumping=true;unsigned done=0,start=s->cursor;
    for(unsigned k=0;k<GX_DISPATCH_SLOTS&&done<budget;k++){
        unsigned i=(start+k)%GX_DISPATCH_SLOTS;gx_dp_slot *q=&s->slots[i];
        unsigned expected=GX_DP_QUEUED;
        if(!atomic_compare_exchange_strong_explicit(&q->state,&expected,GX_DP_RUNNING,memory_order_acq_rel,memory_order_acquire))continue;
        done++;s->cursor=(i+1)%GX_DISPATCH_SLOTS;
        if(!perform(s,q)){s->pumping=false;*processed=done;return GX_DP_QUARANTINED;}
    }
    s->pumping=false;*processed=done;return done?GX_DP_PROGRESS:GX_DP_IDLE;
}
gx_dp_result gx_dispatch_stop(gx_dispatch *s){
    gx_dp_result v=check_owner(s);if(v!=GX_DP_READY)return v;
    atomic_store_explicit(&s->phase,GX_DP_STOP,memory_order_release);return GX_DP_STOPPING;
}
gx_dp_result gx_dispatch_worker_detach(gx_dispatch *s){
    if(!valid(s))return GX_DP_REJECT;
    if(!worker(s))return GX_DP_WRONG_THREAD;
    if(detached(s))return GX_DP_DONE;
    unsigned p=phase(s);
    if(p==GX_DP_OPEN)return GX_DP_BUSY;
    if(p==GX_DP_POISON){atomic_store_explicit(&s->worker_detached,true,memory_order_release);return GX_DP_QUARANTINED;}
    for(unsigned i=0;i<GX_DISPATCH_SLOTS;i++)if(state(&s->slots[i])!=GX_DP_FREE)return GX_DP_BUSY;
    atomic_store_explicit(&s->worker_detached,true,memory_order_release);return GX_DP_DONE;
}
gx_dp_result gx_dispatch_shutdown(gx_dispatch *s){
    gx_dp_result v=gx_dispatch_stop(s);if(v!=GX_DP_STOPPING)return v;
    if(!detached(s))return GX_DP_BUSY;
    for(unsigned i=0;i<GX_DISPATCH_SLOTS;i++)if(state(&s->slots[i])!=GX_DP_FREE)return GX_DP_BUSY;
    atomic_store_explicit(&s->phase,GX_DP_CLOSED,memory_order_release);return GX_DP_DONE;
}
