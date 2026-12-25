#define _POSIX_C_SOURCE 200809L
#include "gx_parts.h"
#include "gx_dispatch.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define CHECK(x) do { atomic_fetch_add_explicit(&checks,1,memory_order_relaxed); if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);} } while(0)
static atomic_uint checks;
#define BIG (UINT64_C(4294967296)+19)
#define EDGE (UINT64_C(7)+BIG)
#define TOTAL (EDGE+UINT64_C(257)+513)
#define GEN UINT64_C(0x24)
static const uint64_t lengths[]={0,7,BIG,0,257,513};
static const char *names[]={"empty0.bin","a/first.bin","a/huge.bin","empty1.bin","tail0.bin","tail1.bin"};
enum { NPARTS=6 };
typedef struct {
    gx_parts parts;
    gx_dispatch queue;
    pthread_t owner;
    gx_part_handle lease;
    gx_part_cancel bridge_cancel;
    const atomic_bool *request_cancel; /* owner only; never retained after callback */
    bool opened[GX_PART_HANDLES][NPARTS];
    unsigned mode,opens,closes,sizes,physical_reads,callbacks,stage_refusals,pumped;
    atomic_bool ready,allow,paused,entered,release,stop_request,stopped,done;
    unsigned submitted,collected,success,short_jobs,io_jobs,cancelled;
} Context;
static Context ctx;
static uint64_t monotonic_ms(void){struct timespec t;CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));return (uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u;}
static void wait_true(const atomic_bool *flag){uint64_t end=monotonic_ms()+60000;while(!atomic_load_explicit(flag,memory_order_acquire)){if(monotonic_ms()>end){fprintf(stderr,"FAIL scheduler watchdog\n");exit(1);}sched_yield();}}
/* Watchdog is test infrastructure only, not a sampled performance metric. */
static bool filled(const void*p,size_t n,unsigned char v){const unsigned char*b=p;for(size_t i=0;i<n;i++)if(b[i]!=v)return false;return true;}
static bool on_owner(Context*x){return pthread_equal(x->owner,pthread_self())!=0;}
static void observe_cancel(Context*x){
    if(x->request_cancel&&atomic_load_explicit(x->request_cancel,memory_order_acquire))
        gx_part_cancel_request(&x->bridge_cancel);
}
static unsigned char pattern(unsigned i,uint64_t off){return (unsigned char)(((off%251u)+i*29u)^((off>>8)&255u));}
static unsigned char expected(uint64_t absolute){
    uint64_t base=0;for(unsigned i=0;i<NPARTS;i++){if(absolute>=base&&absolute-base<lengths[i])return pattern(i,absolute-base);base+=lengths[i];}
    CHECK(false);return 0;
}
static bool open_ro(void*p,unsigned slot,unsigned i,const char*name){
    Context*x=p;CHECK(on_owner(x)&&slot<GX_PART_HANDLES&&i<NPARTS&&!x->opened[slot][i]&&!strcmp(name,names[i]));
    x->opens++;x->opened[slot][i]=true;return true;
}
static bool size_ro(void*p,unsigned slot,unsigned i,uint64_t*out){
    Context*x=p;CHECK(on_owner(x)&&slot<GX_PART_HANDLES&&i<NPARTS&&x->opened[slot][i]);
    x->sizes++;observe_cancel(x);
    if(i==2&&x->mode==6)return false;
    *out=lengths[i]+(i==2&&x->mode==3);observe_cancel(x);return true;
}
static bool read_ro(void*p,unsigned slot,unsigned i,uint64_t off,void*dst,size_t bytes,size_t*actual){
    Context*x=p;CHECK(on_owner(x)&&slot<GX_PART_HANDLES&&i<NPARTS&&x->opened[slot][i]&&bytes&&off<=lengths[i]&&bytes<=lengths[i]-off);
    x->physical_reads++;observe_cancel(x);
    unsigned char *b=dst;for(size_t j=0;j<bytes;j++)b[j]=pattern(i,off+j);
    /* Deliberate synchronous fake wait. Worker requests cancellation only
       after entry; provider remains synchronous and finishes normally. */
    if(i==2&&x->mode==5){
        atomic_store_explicit(&x->entered,true,memory_order_release);wait_true(&x->release);
    }
    observe_cancel(x);
    if(i==2&&x->mode==2)return false;
    *actual=i==2&&x->mode==1?bytes-1:i==2&&x->mode==4?bytes+1:bytes;return true;
}
static void close_ro(void*p,unsigned slot,unsigned i){
    Context*x=p;CHECK(on_owner(x)&&slot<GX_PART_HANDLES&&i<NPARTS&&x->opened[slot][i]);x->opened[slot][i]=false;x->closes++;
}
static const gx_part_provider provider={open_ro,size_ro,read_ro,close_ro};
/* Borrowed stage remains dispatcher-owned and does not escape. Distinct,
   caller-owned gx_part_cancel bridges the dispatch atomic only at fake
   synchronous provider boundaries, not by cast or thread impersonation. */
static gx_dp_provider_result bridge(void*p,gx_dp_request request,void*stage,size_t*actual,const atomic_bool*cancel){
    Context*x=p;CHECK(on_owner(x)&&!x->request_cancel&&request.generation==GEN&&request.bytes&&request.bytes<=GX_PART_READ_MAX&&request.offset<=TOTAL&&request.bytes<=TOTAL-request.offset);
    x->callbacks++;x->mode=request.offset>=1&&request.offset<=6?(unsigned)request.offset:0;
    gx_part_cancel_init(&x->bridge_cancel);x->request_cancel=cancel;
    observe_cancel(x);
    memset(stage,0xa6,request.bytes);size_t got=888888;
    gx_part_result r=gx_parts_read(&x->parts,x->lease,request.offset,stage,request.bytes,&got,&x->bridge_cancel);
    x->request_cancel=NULL;x->mode=0;
    if(r==GX_PART_OK&&got==request.bytes){*actual=got;return GX_DP_PROVIDER_OK;}
    if(r==GX_PART_SHORT||r==GX_PART_IO||r==GX_PART_MISMATCH||r==GX_PART_CANCELLED){
        CHECK(got==888888);
        CHECK(filled(stage,request.bytes,0xa6));
        x->stage_refusals++;*actual=0;
        return r==GX_PART_SHORT?GX_DP_PROVIDER_SHORT:r==GX_PART_CANCELLED?GX_DP_PROVIDER_CANCELLED:GX_DP_PROVIDER_IO;
    }
    /* Impossible on exact validated range/lifetime: never publish a prefix. */
    *actual=0;return GX_DP_PROVIDER_AMBIGUOUS;
}
static void eof_owner(Context*x){
    unsigned char out[32];size_t got=777;
    memset(out,0xd3,sizeof out);
    CHECK(gx_parts_read(&x->parts,x->lease,TOTAL-3,out,16,&got,NULL)==GX_PART_EOF&&got==3);
    for(unsigned i=0;i<3;i++)CHECK(out[i]==expected(TOTAL-3+i));
    for(unsigned i=3;i<sizeof out;i++)CHECK(out[i]==0xd3);
    memset(out,0xd3,sizeof out);got=777;CHECK(gx_parts_read(&x->parts,x->lease,TOTAL,out,16,&got,NULL)==GX_PART_EOF&&got==0);
    for(unsigned i=0;i<sizeof out;i++)CHECK(out[i]==0xd3);
    got=777;CHECK(gx_parts_read(&x->parts,x->lease,TOTAL,NULL,0,&got,NULL)==GX_PART_OK&&got==0);
    got=777;CHECK(gx_parts_read(&x->parts,x->lease,TOTAL+1,out,1,&got,NULL)==GX_PART_RANGE&&got==777&&out[0]==0xd3);
    CHECK(gx_parts_shutdown(&x->parts)==GX_PART_BUSY);
}
typedef struct {gx_dp_ticket ticket;gx_dp_request req;gx_dp_job_result result;} Job;
static Job submit_job(Context*x,uint64_t off,size_t bytes,gx_dp_job_result expected_result){
    Job j={{0},{GEN,off,bytes},expected_result};gx_dp_request copied=j.req;
    CHECK(gx_dispatch_submit(&x->queue,copied,&j.ticket)==GX_DP_SUBMITTED);
    copied.bytes=0; /* worker's local request is not borrowed */
    CHECK(j.ticket.domain&&j.ticket.serial&&j.ticket.slot<GX_DISPATCH_SLOTS);x->submitted++;return j;
}
static void pending_untouched(Context*x,Job j){
    gx_dp_completion c;unsigned char cache[sizeof c],buf[16],saved[16];
    memset(&c,0x6e,sizeof c);memcpy(cache,&c,sizeof c);memset(buf,0x99,sizeof buf);memcpy(saved,buf,sizeof buf);
    CHECK(gx_dispatch_poll(&x->queue,j.ticket,&c)==GX_DP_PENDING&&!memcmp(cache,&c,sizeof c));
    CHECK(gx_dispatch_collect(&x->queue,j.ticket,buf,sizeof buf,&c)==GX_DP_PENDING&&!memcmp(cache,&c,sizeof c)&&!memcmp(saved,buf,sizeof buf));
}
static void collect(Context*x,Job j,bool retry_cap){
    gx_dp_completion c;unsigned char before[sizeof c],out[GX_DISPATCH_MAX_READ];memset(&c,0x6e,sizeof c);memcpy(before,&c,sizeof c);
    uint64_t end=monotonic_ms()+60000;
    for(;;){gx_dp_result r=gx_dispatch_poll(&x->queue,j.ticket,&c);if(r==GX_DP_READY)break;
        CHECK(r==GX_DP_PENDING&&!memcmp(before,&c,sizeof c));if(monotonic_ms()>end){fprintf(stderr,"FAIL poll watchdog\n");exit(1);}sched_yield();}
    CHECK(c.request.generation==j.req.generation&&c.request.offset==j.req.offset&&c.request.bytes==j.req.bytes&&c.result==j.result);
    CHECK(c.actual==(j.result==GX_DP_JOB_OK?j.req.bytes:0));
    CHECK(gx_dispatch_cancel(&x->queue,j.ticket)==GX_DP_TOO_LATE);
    memset(out,0xdc,sizeof out);memset(&c,0x6e,sizeof c);memcpy(before,&c,sizeof c);
    if(retry_cap&&j.result==GX_DP_JOB_OK){
        CHECK(gx_dispatch_collect(&x->queue,j.ticket,out,j.req.bytes-1,&c)==GX_DP_CAPACITY&&!memcmp(before,&c,sizeof c));
        CHECK(filled(out,sizeof out,0xdc));
    }
    CHECK(gx_dispatch_collect(&x->queue,j.ticket,out,sizeof out,&c)==GX_DP_COLLECTED);
    CHECK(c.request.generation==j.req.generation&&c.request.offset==j.req.offset&&c.request.bytes==j.req.bytes&&c.result==j.result);
    size_t n=j.result==GX_DP_JOB_OK?j.req.bytes:0;CHECK(c.actual==n);
    bool exact=true;for(size_t i=0;i<n;i++)if(out[i]!=expected(j.req.offset+i)){exact=false;break;}
    CHECK(exact&&filled(out+n,sizeof out-n,0xdc));
    CHECK(gx_dispatch_poll(&x->queue,j.ticket,&c)==GX_DP_STALE);
    CHECK(gx_dispatch_cancel(&x->queue,j.ticket)==GX_DP_STALE);
    x->collected++;
    if(j.result==GX_DP_JOB_OK)x->success++;
    else if(j.result==GX_DP_JOB_SHORT)x->short_jobs++;
    else if(j.result==GX_DP_JOB_IO)x->io_jobs++;
    else x->cancelled++;
}
static void reject_request(Context*x,gx_dp_request req,gx_dp_result expect){
    gx_dp_ticket t;unsigned char before[sizeof t];memset(&t,0x71,sizeof t);memcpy(before,&t,sizeof t);
    CHECK(gx_dispatch_submit(&x->queue,req,&t)==expect&&!memcmp(before,&t,sizeof t));
}
static uint64_t next(uint64_t *s){*s^=*s<<13;*s^=*s>>7;*s^=*s<<17;return *s;}
static void *worker(void*p){
    Context*x=p;wait_true(&x->ready);CHECK(!on_owner(x));unsigned done=99;
    CHECK(gx_dispatch_pump(&x->queue,1,&done)==GX_DP_WRONG_THREAD&&done==99);
    CHECK(gx_dispatch_stop(&x->queue)==GX_DP_WRONG_THREAD);
    CHECK(gx_dispatch_worker_detach(&x->queue)==GX_DP_BUSY);
    gx_dp_request bad[]={{GEN+1,0,1},{GEN,0,0},{GEN,0,GX_DISPATCH_MAX_READ+1},{GEN,TOTAL,1},{GEN,TOTAL-3,4},{GEN,UINT64_MAX,1}};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)reject_request(x,bad[i],GX_DP_REJECT);
    Job batch[GX_DISPATCH_SLOTS];
    batch[0]=submit_job(x,0,64,GX_DP_JOB_OK);
    batch[1]=submit_job(x,EDGE-5,32,GX_DP_JOB_OK);
    batch[2]=submit_job(x,TOTAL-4,4,GX_DP_JOB_CANCELLED);
    batch[3]=submit_job(x,EDGE-65500,GX_DISPATCH_MAX_READ,GX_DP_JOB_OK);
    for(unsigned i=0;i<4;i++)pending_untouched(x,batch[i]);
    reject_request(x,(gx_dp_request){GEN,17,1},GX_DP_CAPACITY);
    CHECK(gx_dispatch_cancel(&x->queue,batch[2].ticket)==GX_DP_REQUESTED);
    atomic_store_explicit(&x->allow,true,memory_order_release);
    for(unsigned i=0;i<4;i++)collect(x,batch[i],i==0);
    /* Each failure occurs in the second nonempty part after the first prefix. */
    gx_dp_job_result faults[]={GX_DP_JOB_SHORT,GX_DP_JOB_IO,GX_DP_JOB_IO,GX_DP_JOB_IO};
    for(unsigned i=0;i<4;i++)batch[i]=submit_job(x,i+1,64,faults[i]);
    for(unsigned i=0;i<4;i++)collect(x,batch[i],false);
    Job bad_size=submit_job(x,6,64,GX_DP_JOB_IO);collect(x,bad_size,false);
    Job running=submit_job(x,5,64,GX_DP_JOB_CANCELLED);
    wait_true(&x->entered);pending_untouched(x,running);
    CHECK(gx_dispatch_cancel(&x->queue,running.ticket)==GX_DP_REQUESTED);
    atomic_store_explicit(&x->release,true,memory_order_release);collect(x,running,false);
    /* Bounded genuine concurrent owner pump + SPSC submissions/recycling.
       Cases near boundaries and above 4GiB; no underlying large allocation. */
    uint64_t rng=UINT64_C(0x356aa56ff20550f1);
    for(unsigned k=0;k<256;k++){
        for(unsigned j=0;j<4;j++){
            uint64_t off=7+next(&rng)%(TOTAL-7);size_t n=1+(size_t)(next(&rng)%1024);
            if((k+j)%5==0)off=EDGE-1;
            if((k+j)%13==0)off=TOTAL-1;
            if(TOTAL-off<n)n=(size_t)(TOTAL-off);
            batch[j]=submit_job(x,off,n,GX_DP_JOB_OK);
        }
        for(unsigned j=0;j<4;j++)collect(x,batch[j],false);
    }
    /* Stop with known queued jobs. Explicit handshake before submissions
       prevents an owner-pump race from turning this into a normal read. */
    atomic_store_explicit(&x->allow,false,memory_order_release);wait_true(&x->paused);
    for(unsigned i=0;i<3;i++)batch[i]=submit_job(x,10+i,32,GX_DP_JOB_CANCELLED);
    atomic_store_explicit(&x->stop_request,true,memory_order_release);wait_true(&x->stopped);
    reject_request(x,(gx_dp_request){GEN,10,1},GX_DP_STOPPING);
    for(unsigned i=0;i<3;i++)collect(x,batch[i],false);
    CHECK(gx_dispatch_worker_detach(&x->queue)==GX_DP_DONE);
    atomic_store_explicit(&x->done,true,memory_order_release);return NULL;
}
int main(void){
    Context*x=&ctx;atomic_init(&checks,0);x->owner=pthread_self();
    gx_part_spec specs[NPARTS];for(unsigned i=0;i<NPARTS;i++)specs[i]=(gx_part_spec){names[i],strlen(names[i]),lengths[i]};
    CHECK(gx_parts_init(&x->parts,provider,x,UINT64_C(0x251),specs,NPARTS));
    CHECK(gx_parts_open(&x->parts,&x->lease)==GX_PART_OK);
    uint64_t total=0;CHECK(gx_parts_size(&x->parts,x->lease,&total)==GX_PART_OK&&total==TOTAL);
    eof_owner(x);gx_part_handle stale=x->lease;
    CHECK(gx_parts_close(&x->parts,x->lease)==GX_PART_OK);
    CHECK(gx_parts_size(&x->parts,stale,&total)==GX_PART_STALE);
    CHECK(gx_parts_open(&x->parts,&x->lease)==GX_PART_OK&&x->lease.serial!=stale.serial);
    atomic_init(&x->ready,false);atomic_init(&x->allow,false);atomic_init(&x->paused,false);
    atomic_init(&x->entered,false);atomic_init(&x->release,false);atomic_init(&x->stop_request,false);atomic_init(&x->stopped,false);atomic_init(&x->done,false);
    pthread_t thread;CHECK(!pthread_create(&thread,NULL,worker,x));
    CHECK(gx_dispatch_init(&x->queue,thread,bridge,x,UINT64_C(0x91),GEN,TOTAL));
    gx_dp_ticket t;CHECK(gx_dispatch_submit(&x->queue,(gx_dp_request){GEN,0,1},&t)==GX_DP_WRONG_THREAD);
    CHECK(gx_dispatch_worker_detach(&x->queue)==GX_DP_WRONG_THREAD);
    atomic_store_explicit(&x->ready,true,memory_order_release);
    uint64_t until=monotonic_ms()+120000;unsigned stop_callbacks=0,turn=0;bool stopping=false;
    while(!atomic_load_explicit(&x->done,memory_order_acquire)){
        if(monotonic_ms()>until){fprintf(stderr,"FAIL owner scheduler watchdog\n");return 1;}
        if(!stopping&&atomic_load_explicit(&x->stop_request,memory_order_acquire)){
            stop_callbacks=x->callbacks;CHECK(gx_dispatch_shutdown(&x->queue)==GX_DP_BUSY);
            stopping=true;atomic_store_explicit(&x->stopped,true,memory_order_release);
        }
        if(stopping||atomic_load_explicit(&x->allow,memory_order_acquire)){
            atomic_store_explicit(&x->paused,false,memory_order_release);
            unsigned processed=99,budget=1+(turn++%GX_DISPATCH_SLOTS);gx_dp_result r=gx_dispatch_pump(&x->queue,budget,&processed);
            CHECK((r==GX_DP_IDLE&&processed==0)||(r==GX_DP_PROGRESS&&processed&&processed<=budget));x->pumped+=processed;
            if(stopping)CHECK(x->callbacks==stop_callbacks);
        }else atomic_store_explicit(&x->paused,true,memory_order_release);
        sched_yield();
    }
    CHECK(!pthread_join(thread,NULL));CHECK(stopping&&x->callbacks==stop_callbacks);
    CHECK(gx_dispatch_shutdown(&x->queue)==GX_DP_DONE);
    unsigned processed=77;CHECK(gx_dispatch_pump(&x->queue,1,&processed)==GX_DP_DONE&&processed==77);
    CHECK(gx_parts_close(&x->parts,x->lease)==GX_PART_OK&&x->opens==x->closes);
    CHECK(gx_parts_shutdown(&x->parts)==GX_PART_OK);
    gx_part_handle denied={9,9,9};CHECK(gx_parts_open(&x->parts,&denied)==GX_PART_STOPPED&&denied.serial==9);
    CHECK(x->submitted==1037&&x->collected==x->submitted&&x->pumped==x->submitted);
    CHECK(x->success==1027&&x->short_jobs==1&&x->io_jobs==4&&x->cancelled==5);
    CHECK(x->callbacks==x->submitted-4&&x->stage_refusals==6);
    printf("PASS owned synthetic parts+dispatch submitted=%u collected=%u exact=%u short=%u io=%u cancelled=%u callback=%u stage_refusals=%u opens=%u closes=%u\n",x->submitted,x->collected,x->success,x->short_jobs,x->io_jobs,x->cancelled,x->callbacks,x->stage_refusals,x->opens,x->closes);
    puts("PASS exact length/EOF guards, worker tickets, bounded owner pump, no real file/device; watchdog only");return 0;
}
