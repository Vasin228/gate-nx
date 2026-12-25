#include "gx_session_reader.h"
#include <string.h>

_Static_assert(GX_SR_LOANS_MAX>0&&GX_SR_LOANS_MAX<=UINT32_MAX,"bounded loans");
static bool range(const void *p,size_t n){return !n||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    return range(a,na)&&range(b,nb)&&(!na||!nb||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a);
}
static bool aligned(const void *p,size_t n,size_t al){return p&&range(p,n)&&!( (uintptr_t)p%al );}
static bool out(const gx_session_reader *s,const void *p,size_t n,size_t al){
    return aligned(p,n,al)&&separate(s,sizeof *s,p,n)&&separate(s->ctx,1,p,n);
}
static bool valid(const gx_session_reader *s){
    return aligned(s,sizeof *s,_Alignof(gx_session_reader))&&s->self==s;
}
static gx_sr_result who(const gx_session_reader *s){
    if(!valid(s))return GX_SR_REJECT;
    if(!pthread_equal(pthread_self(),s->owner))return GX_SR_WRONG_THREAD;
    if(s->busy)return GX_SR_REENTRANT;
    return GX_SR_SNAPSHOT; /* private admitted-owner marker */
}
static gx_sr_result ready(const gx_session_reader *s){
    gx_sr_result r=who(s);if(r!=GX_SR_SNAPSHOT)return r;
    if(s->stats.phase==GX_SR_POISON)return GX_SR_QUARANTINED;
    if(s->stats.phase!=GX_SR_OPEN)return GX_SR_STOPPED;
    return GX_SR_SNAPSHOT;
}
static bool match(const gx_session_reader *s,gx_sr_loan t){
    return t.domain==s->stats.domain&&t.generation==s->stats.generation&&t.serial&&
           t.slot<GX_SR_LOANS_MAX&&s->slots[t.slot].live&&s->slots[t.slot].serial==t.serial;
}
static bool cancelled(const atomic_bool *p){return p&&atomic_load_explicit(p,memory_order_acquire);}
static void inc(uint64_t *v){if(*v!=UINT64_MAX)(*v)++;}
static void add(uint64_t *v,uint64_t n){*v=n>UINT64_MAX-*v?UINT64_MAX:*v+n;}
bool gx_sr_init(gx_session_reader *s,uint64_t domain,uint64_t gen,uint64_t total,gx_sr_read_backend read,void *ctx){
    if(!aligned(s,sizeof *s,_Alignof(gx_session_reader))||s->self||!domain||!gen||!read||
       !ctx||!separate(s,sizeof *s,ctx,1))return false;
    pthread_t me=pthread_self();
#if defined(__SWITCH__)
    if(!me)return false;
#endif
    memset(s,0,sizeof *s);s->self=s;s->owner=me;s->read=read;s->ctx=ctx;
    s->stats.domain=domain;s->stats.generation=gen;s->stats.total=total;return true;
}
gx_sr_result gx_sr_borrow(gx_session_reader *s,gx_sr_loan *loan,uint64_t *size){
    gx_sr_result r=ready(s);if(r!=GX_SR_SNAPSHOT)return r;
    if(!out(s,loan,sizeof *loan,_Alignof(gx_sr_loan))||!out(s,size,sizeof *size,_Alignof(uint64_t))||
       !separate(loan,sizeof *loan,size,sizeof *size))return GX_SR_REJECT;
    if(s->stats.issued==UINT64_MAX||s->stats.live>=GX_SR_LOANS_MAX)return GX_SR_CAPACITY;
    for(unsigned i=0;i<GX_SR_LOANS_MAX;i++){
        gx_sr_slot *q=&s->slots[i];if(q->live)continue;
        q->serial=++s->stats.issued;q->live=true;s->stats.live++;
        *loan=(gx_sr_loan){s->stats.domain,s->stats.generation,q->serial,i};*size=s->stats.total;
        return GX_SR_BORROWED;
    }
    return GX_SR_CAPACITY;
}
gx_sr_result gx_sr_read(gx_session_reader *s,gx_sr_loan t,uint64_t off,void *dst,size_t n,size_t *actual,const atomic_bool *cancel){
    gx_sr_result r=ready(s);if(r!=GX_SR_SNAPSHOT)return r;
    if(!match(s,t))return GX_SR_STALE;
    if(!n||n>GX_SR_MAX_READ||off>s->stats.total||n>s->stats.total-off)return GX_SR_RANGE;
    if(!out(s,dst,n,1)||!out(s,actual,sizeof *actual,_Alignof(size_t))||
       !separate(dst,n,actual,sizeof *actual)||
       (cancel&&(!out(s,cancel,sizeof *cancel,_Alignof(atomic_bool))||
       !separate(dst,n,cancel,sizeof *cancel)||!separate(actual,sizeof *actual,cancel,sizeof *cancel))))return GX_SR_REJECT;
    gx_sr_stats *m=&s->stats;
    if(m->read_requests==UINT64_MAX)return GX_SR_CAPACITY;
    inc(&m->read_requests);
    if(cancelled(cancel)){inc(&m->cancelled);return GX_SR_READ_CANCELLED;}
    s->busy=true;s->backend_actual=0;inc(&m->backend_calls);
    gx_sr_backend_result result=s->read(s->ctx,off,s->stage,n,&s->backend_actual);
    /* Unknown result may retain stage AND actual asynchronously. Do not
       even read session-owned count after an ambiguous return. */
    if((unsigned)result>=GX_SR_BACKEND_AMBIGUOUS){
        m->phase=GX_SR_POISON;inc(&m->ambiguous);s->busy=false;return GX_SR_QUARANTINED;
    }
    size_t got=s->backend_actual;
    if(got>n){m->phase=GX_SR_POISON;inc(&m->ambiguous);s->busy=false;return GX_SR_QUARANTINED;}
    if(cancelled(cancel)||result==GX_SR_BACKEND_CANCELLED){inc(&m->cancelled);r=GX_SR_READ_CANCELLED;}
    else if(result==GX_SR_BACKEND_OK&&got==n){
        memcpy(dst,s->stage,n);*actual=n;inc(&m->exact_reads);add(&m->bytes_read,n);r=GX_SR_READ_OK;
    }else if(result==GX_SR_BACKEND_OK||result==GX_SR_BACKEND_SHORT){inc(&m->short_reads);r=GX_SR_READ_SHORT;}
    else {inc(&m->io_errors);r=GX_SR_READ_IO;}
    s->busy=false;return r;
}
gx_sr_result gx_sr_release(gx_session_reader *s,gx_sr_loan t){
    gx_sr_result r=ready(s);if(r!=GX_SR_SNAPSHOT)return r;
    if(!match(s,t))return GX_SR_STALE;
    gx_sr_slot *q=&s->slots[t.slot];q->live=false;q->serial=0;
    s->stats.live--;inc(&s->stats.released);return GX_SR_LOAN_RETIRED;
}
gx_sr_result gx_sr_stat(gx_session_reader *s,gx_sr_stats *snapshot){
    gx_sr_result r=who(s);if(r!=GX_SR_SNAPSHOT)return r;
    if(!out(s,snapshot,sizeof *snapshot,_Alignof(gx_sr_stats)))return GX_SR_REJECT;
    *snapshot=s->stats;return GX_SR_SNAPSHOT;
}
gx_sr_result gx_sr_shutdown(gx_session_reader *s){
    gx_sr_result r=ready(s);if(r!=GX_SR_SNAPSHOT)return r;
    if(s->stats.live||s->stats.issued!=s->stats.released)return GX_SR_BUSY;
    for(unsigned i=0;i<GX_SR_LOANS_MAX;i++)if(s->slots[i].live)return GX_SR_BUSY;
    s->stats.phase=GX_SR_LOCAL_RETIRED;return GX_SR_LOCAL_RETIRED_REMOTE_UNVERIFIED;
}
