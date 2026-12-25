#include "gx_sr_file.h"
#include <string.h>
static bool range(const void *p,size_t n){return !n||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    return range(a,na)&&range(b,nb)&&(!na||!nb||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a);
}
static bool aligned(const void *p,size_t n,size_t al){return p&&range(p,n)&&!( (uintptr_t)p%al );}
static bool out(const gx_sr_file *s,const void *p,size_t n,size_t al){
    return aligned(p,n,al)&&separate(s,sizeof *s,p,n)&&separate(s->ctx,1,p,n);
}
static gx_srf_result who(const gx_sr_file *s){
    if(!aligned(s,sizeof *s,_Alignof(gx_sr_file))||s->self!=s)return GX_SRF_REJECT;
    if(!pthread_equal(pthread_self(),s->owner))return GX_SRF_WRONG_THREAD;
    if(s->busy)return GX_SRF_REENTRANT;
    return GX_SRF_SNAPSHOT;
}
static void inc(uint64_t *v){if(*v!=UINT64_MAX)(*v)++;}
static void add(uint64_t *v,uint64_t n){*v=n>UINT64_MAX-*v?UINT64_MAX:*v+n;}
bool gx_srf_init(gx_sr_file *s,uint64_t expected,gx_srf_ops ops,void *ctx){
    if(!aligned(s,sizeof *s,_Alignof(gx_sr_file))||s->self||expected>INT64_MAX||
       !ops.size||!ops.read||!ctx||!separate(s,sizeof *s,ctx,1))return false;
    pthread_t me=pthread_self();
#if defined(__SWITCH__)
    if(!me)return false;
#endif
    memset(s,0,sizeof *s);s->self=s;s->owner=me;s->ops=ops;s->ctx=ctx;s->stats.expected=expected;
    return true;
}
static gx_sr_backend_result poison(gx_sr_file *s){
    s->stats.phase=GX_SRF_POISON;inc(&s->stats.ambiguous);s->busy=false;return GX_SR_BACKEND_AMBIGUOUS;
}
static gx_sr_backend_result error(gx_sr_file *s){
    inc(&s->stats.io_errors);s->busy=false;return GX_SR_BACKEND_IO;
}
gx_sr_backend_result gx_srf_read(void *v,uint64_t off,void *stage,size_t n,size_t *actual){
    gx_sr_file *s=v;
    if(who(s)!=GX_SRF_SNAPSHOT)return GX_SR_BACKEND_IO;
    gx_srf_stats *m=&s->stats;
    if(m->phase==GX_SRF_POISON)return GX_SR_BACKEND_AMBIGUOUS;
    if(m->phase!=GX_SRF_OPEN||m->size_mismatches||m->requests==UINT64_MAX||
       !n||n>GX_SR_MAX_READ||off>m->expected||n>m->expected-off||
       !out(s,stage,n,1)||!out(s,actual,sizeof *actual,_Alignof(size_t))||
       !separate(stage,n,actual,sizeof *actual))return GX_SR_BACKEND_IO;
    s->busy=true;inc(&m->requests);s->size_reply=0;inc(&m->size_calls);
    gx_srf_io_result r=s->ops.size(s->ctx,&s->size_reply);
    /* Unknown/malformed status may retain and mutate own reply asynchronously.
       Decide poison without inspecting reply. */
    if((unsigned)r>=GX_SRF_IO_AMBIGUOUS)return poison(s);
    if(r==GX_SRF_IO_ERROR)return error(s);
    if(s->size_reply!=m->expected){inc(&m->size_mismatches);return error(s);}
    s->read_reply=0;inc(&m->read_calls);
    r=s->ops.read(s->ctx,off,s->scratch,n,&s->read_reply);
    if((unsigned)r>=GX_SRF_IO_AMBIGUOUS)return poison(s);
    if(r==GX_SRF_IO_ERROR)return error(s);
    if(s->read_reply>n)return poison(s);
    if(s->read_reply!=n){inc(&m->short_reads);s->busy=false;return GX_SR_BACKEND_SHORT;}
    memcpy(stage,s->scratch,n);*actual=n;inc(&m->exact_reads);add(&m->bytes_read,n);s->busy=false;
    return GX_SR_BACKEND_OK;
}
gx_srf_result gx_srf_stat(gx_sr_file *s,gx_srf_stats *snapshot){
    gx_srf_result r=who(s);if(r!=GX_SRF_SNAPSHOT)return r;
    if(!out(s,snapshot,sizeof *snapshot,_Alignof(gx_srf_stats)))return GX_SRF_REJECT;
    *snapshot=s->stats;return GX_SRF_SNAPSHOT;
}
gx_srf_result gx_srf_retire(gx_sr_file *s){
    gx_srf_result r=who(s);if(r!=GX_SRF_SNAPSHOT)return r;
    if(s->stats.phase==GX_SRF_POISON)return GX_SRF_QUARANTINED;
    if(s->stats.phase!=GX_SRF_OPEN)return GX_SRF_STOPPED;
    s->stats.phase=GX_SRF_LOCAL_RETIRED;return GX_SRF_LOCAL_RETIRED_REMOTE_UNVERIFIED;
}
