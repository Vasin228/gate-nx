#include "gx_dispatch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    gx_dispatch *dispatch;
    pthread_mutex_t m;
    pthread_cond_t cv;
    unsigned step,scenario,callbacks,reads,completed,errors,cancelled;
    uint64_t worker_event,owner_event;bool worker_finished;
    unsigned char *retained;
    bool reentrant_checks;
} fixture;
static gx_dispatch d_normal,d_poison_count,d_poison_status;
static gx_dispatch *active=&d_normal;
#define d (*active)
static fixture f_normal,f_poison_count,f_poison_status;
static fixture *active_fixture=&f_normal;
#define f (*active_fixture)
static uint64_t domain_counter=100;
static const uint64_t generation=42,total=UINT64_C(0x100000000)+123456;
static unsigned char output[GX_DISPATCH_MAX_READ];
static gx_dp_ticket ticket[GX_DISPATCH_SLOTS+2];
static unsigned char value(uint64_t off){return (unsigned char)(off^(off>>11)^(off>>33));}
static void advance(fixture *x,unsigned n){
    assert(!pthread_mutex_lock(&x->m));assert(n>x->step);x->step=n;assert(!pthread_cond_broadcast(&x->cv));assert(!pthread_mutex_unlock(&x->m));
}
static void await(fixture *x,unsigned n){
    assert(!pthread_mutex_lock(&x->m));while(x->step<n)assert(!pthread_cond_wait(&x->cv,&x->m));assert(!pthread_mutex_unlock(&x->m));
}
static gx_dp_provider_result read_exact(void *p,gx_dp_request r,void *stage,size_t *actual,const atomic_bool *cancel){
    fixture *x=p;assert(r.generation==generation&&r.bytes&&r.bytes<=GX_DISPATCH_MAX_READ&&r.offset<=total&&r.bytes<=total-r.offset);
    x->callbacks++;
    if(x->reentrant_checks){unsigned n=999;assert(gx_dispatch_pump(x->dispatch,1,&n)==GX_DP_REENTRANT&&n==999);assert(gx_dispatch_stop(x->dispatch)==GX_DP_REENTRANT);assert(gx_dispatch_shutdown(x->dispatch)==GX_DP_REENTRANT);}
    for(size_t i=0;i<r.bytes;i++)((unsigned char*)stage)[i]=value(r.offset+i);
    *actual=r.bytes;
    if(x->scenario==1){
        if(r.offset==300){*actual=r.bytes-1;return GX_DP_PROVIDER_SHORT;}
        if(r.offset==400)return GX_DP_PROVIDER_IO;
        if(r.offset==500){*actual=r.bytes-1;return GX_DP_PROVIDER_OK;}
        if(r.offset==600)return GX_DP_PROVIDER_CANCELLED;
    }
    if(x->scenario==3){advance(x,3);await(x,4);assert(atomic_load_explicit(cancel,memory_order_acquire));}
    if(x->scenario==4){x->retained=stage;return GX_DP_PROVIDER_AMBIGUOUS;}
    if(x->scenario==5){*actual=r.bytes+1;x->retained=stage;return GX_DP_PROVIDER_OK;}
    if(x->scenario==6){x->retained=stage;return (gx_dp_provider_result)99;}
    return GX_DP_PROVIDER_OK;
}
static void successful(gx_dispatch *s,gx_dp_ticket t,uint64_t off,size_t bytes){
    gx_dp_completion c={0};assert(gx_dispatch_poll(s,t,&c)==GX_DP_READY&&c.result==GX_DP_JOB_OK&&c.actual==bytes&&c.request.offset==off&&c.request.generation==generation);
    memset(output,0x55,bytes+1);assert(gx_dispatch_collect(s,t,output,bytes-1,&c)==GX_DP_CAPACITY&&output[0]==0x55);
    assert(gx_dispatch_collect(s,t,output,bytes,&c)==GX_DP_COLLECTED&&c.actual==bytes);
    for(size_t j=0;j<bytes;j++)assert(output[j]==value(off+j));
    assert(output[bytes]==0x55);assert(gx_dispatch_poll(s,t,&c)==GX_DP_STALE);f.completed++;
}
static void failed(gx_dispatch *s,gx_dp_ticket t,gx_dp_job_result e){
    gx_dp_completion c={0};assert(gx_dispatch_poll(s,t,&c)==GX_DP_READY&&c.result==e&&!c.actual);
    memset(output,0x77,32);assert(gx_dispatch_collect(s,t,output,32,&c)==GX_DP_COLLECTED&&c.result==e&&!c.actual);
    for(unsigned i=0;i<32;i++)assert(output[i]==0x77);
    if(e==GX_DP_JOB_CANCELLED)f.cancelled++;else f.errors++;
}
static gx_dp_ticket submit(uint64_t off,size_t bytes){
    gx_dp_request r={generation,off,bytes};gx_dp_ticket t={0};assert(gx_dispatch_submit(&d,r,&t)==GX_DP_SUBMITTED);
    r.offset=0;r.bytes=0; /* Request metadata was copied. */
    return t;
}
static void *fixed_worker(void *p){
    fixture *x=p;await(x,1);unsigned n=77;
    assert(gx_dispatch_pump(&d,1,&n)==GX_DP_WRONG_THREAD&&n==77);
    assert(gx_dispatch_stop(&d)==GX_DP_WRONG_THREAD&&gx_dispatch_shutdown(&d)==GX_DP_WRONG_THREAD);
    gx_dp_ticket t={77,77,77};gx_dp_request bad={generation+1,0,1};
    assert(gx_dispatch_submit(&d,bad,&t)==GX_DP_REJECT&&t.domain==77);
    bad=(gx_dp_request){generation,total,1};assert(gx_dispatch_submit(&d,bad,&t)==GX_DP_REJECT);
    bad=(gx_dp_request){generation,UINT64_MAX,1};assert(gx_dispatch_submit(&d,bad,&t)==GX_DP_REJECT);
    bad=(gx_dp_request){generation,0,GX_DISPATCH_MAX_READ+1};assert(gx_dispatch_submit(&d,bad,&t)==GX_DP_REJECT);
    ticket[0]=submit(UINT64_C(0x100000000)-17,64);ticket[1]=submit(200,20);ticket[2]=submit(300,9);ticket[3]=submit(400,10);
    gx_dp_completion c={0};assert(gx_dispatch_poll(&d,ticket[0],&c)==GX_DP_PENDING);
    assert(gx_dispatch_collect(&d,ticket[0],output,64,&c)==GX_DP_PENDING);
    assert(gx_dispatch_submit(&d,(gx_dp_request){generation,1,1},&t)==GX_DP_CAPACITY&&t.domain==77);
    gx_dp_ticket forged=ticket[0];forged.domain++;assert(gx_dispatch_cancel(&d,forged)==GX_DP_STALE);
    assert(gx_dispatch_cancel(&d,ticket[1])==GX_DP_REQUESTED);
    assert(gx_dispatch_worker_detach(&d)==GX_DP_BUSY);
    advance(x,2);await(x,3);
    assert(gx_dispatch_cancel(&d,ticket[0])==GX_DP_TOO_LATE);
    successful(&d,ticket[0],UINT64_C(0x100000000)-17,64);failed(&d,ticket[1],GX_DP_JOB_CANCELLED);
    ticket[4]=submit(500,11);ticket[5]=submit(600,12);
    assert(ticket[4].slot==ticket[0].slot&&ticket[4].serial!=ticket[0].serial);
    assert(gx_dispatch_poll(&d,ticket[0],&c)==GX_DP_STALE);
    advance(x,4);await(x,5);
    failed(&d,ticket[2],GX_DP_JOB_SHORT);failed(&d,ticket[3],GX_DP_JOB_IO);failed(&d,ticket[4],GX_DP_JOB_SHORT);failed(&d,ticket[5],GX_DP_JOB_CANCELLED);
    advance(x,6);await(x,7);
    assert(gx_dispatch_submit(&d,(gx_dp_request){generation,0,1},&t)==GX_DP_STOPPING);
    assert(gx_dispatch_worker_detach(&d)==GX_DP_DONE);assert(gx_dispatch_submit(&d,(gx_dp_request){generation,0,1},&t)==GX_DP_DONE);
    advance(x,8);return NULL;
}
static void *stop_worker(void *p){
    fixture *x=p;await(x,1);for(unsigned i=0;i<4;i++)ticket[i]=submit(i,8);
    advance(x,2);await(x,3);
    assert(gx_dispatch_worker_detach(&d)==GX_DP_BUSY);for(unsigned i=0;i<2;i++)failed(&d,ticket[i],GX_DP_JOB_CANCELLED);
    advance(x,4);await(x,5);
    for(unsigned i=2;i<4;i++)failed(&d,ticket[i],GX_DP_JOB_CANCELLED);
    assert(gx_dispatch_worker_detach(&d)==GX_DP_DONE);advance(x,6);return NULL;
}
static void *cancel_worker(void *p){
    fixture *x=p;await(x,1);ticket[0]=submit(0,128);advance(x,2);await(x,3);
    gx_dp_completion c={0};assert(gx_dispatch_poll(&d,ticket[0],&c)==GX_DP_PENDING);assert(gx_dispatch_cancel(&d,ticket[0])==GX_DP_REQUESTED);
    advance(x,4);await(x,5);failed(&d,ticket[0],GX_DP_JOB_CANCELLED);advance(x,6);await(x,7);
    assert(gx_dispatch_worker_detach(&d)==GX_DP_DONE);advance(x,8);return NULL;
}
static void *poison_worker(void *p){
    fixture *x=p;await(x,1);ticket[0]=submit(0,64);ticket[1]=submit(128,64);advance(x,2);await(x,3);
    gx_dp_completion c={0};memset(output,0x33,64);assert(gx_dispatch_poll(&d,ticket[0],&c)==GX_DP_QUARANTINED);
    assert(gx_dispatch_collect(&d,ticket[0],output,64,&c)==GX_DP_QUARANTINED&&output[0]==0x33);
    assert(gx_dispatch_cancel(&d,ticket[1])==GX_DP_QUARANTINED);
    assert(gx_dispatch_worker_detach(&d)==GX_DP_QUARANTINED);advance(x,4);return NULL;
}
static const unsigned BATCHES=2048;
static void *mixed_worker(void *p){
    fixture *x=p;await(x,1);
    for(unsigned b=0;b<BATCHES;b++){
        for(unsigned j=0;j<4;j++)ticket[j]=submit((uint64_t)b*4096+j*1024,1+(b*17+j*31)%1024);
        if((b&3)==0)assert(gx_dispatch_cancel(&d,ticket[2])==GX_DP_REQUESTED);
        advance(x,2+b*2);await(x,3+b*2);
        for(unsigned j=0;j<4;j++)if(j==2&&(b&3)==0)failed(&d,ticket[j],GX_DP_JOB_CANCELLED);
        else successful(&d,ticket[j],(uint64_t)b*4096+j*1024,1+(b*17+j*31)%1024);
    }
    advance(x,2+BATCHES*2);await(x,3+BATCHES*2);assert(gx_dispatch_worker_detach(&d)==GX_DP_DONE);advance(x,4+BATCHES*2);return NULL;
}
static pthread_t setup(unsigned scenario,void *(*entry)(void*),bool clear){
    if(clear)memset(&d,0,sizeof d);
    memset(&f,0,sizeof f);f.dispatch=&d;f.scenario=scenario;f.reentrant_checks=true;
    assert(!pthread_mutex_init(&f.m,NULL));assert(!pthread_cond_init(&f.cv,NULL));
    pthread_t w;assert(!pthread_create(&w,NULL,entry,&f));assert(gx_dispatch_init(&d,w,read_exact,&f,++domain_counter,generation,total));advance(&f,1);return w;
}
static void joined(pthread_t w){assert(!pthread_join(w,NULL));assert(!pthread_mutex_destroy(&f.m));assert(!pthread_cond_destroy(&f.cv));}
static void fixed(void){
    assert(!gx_dispatch_init(&d,pthread_self(),read_exact,&f,1,1,1));
    pthread_t w=setup(1,fixed_worker,true);await(&f,2);unsigned n=99;gx_dp_ticket t;
    assert(gx_dispatch_submit(&d,(gx_dp_request){generation,0,1},&t)==GX_DP_WRONG_THREAD);
    assert(gx_dispatch_pump(&d,0,&n)==GX_DP_REJECT&&n==99);assert(gx_dispatch_pump(&d,2,&n)==GX_DP_PROGRESS&&n==2&&f.callbacks==1);
    advance(&f,3);await(&f,4);assert(gx_dispatch_pump(&d,4,&n)==GX_DP_PROGRESS&&n==4&&f.callbacks==5);
    advance(&f,5);await(&f,6);assert(gx_dispatch_pump(&d,4,&n)==GX_DP_IDLE&&n==0);assert(gx_dispatch_shutdown(&d)==GX_DP_BUSY);
    advance(&f,7);await(&f,8);joined(w);assert(gx_dispatch_shutdown(&d)==GX_DP_DONE&&gx_dispatch_shutdown(&d)==GX_DP_DONE);
    assert(f.completed==1&&f.errors==3&&f.cancelled==2);
}
static void stop_case(void){
    pthread_t w=setup(2,stop_worker,true);await(&f,2);unsigned n=0;
    assert(gx_dispatch_stop(&d)==GX_DP_STOPPING);
    assert(gx_dispatch_pump(&d,2,&n)==GX_DP_PROGRESS&&n==2&&!f.callbacks);
    advance(&f,3);await(&f,4);assert(gx_dispatch_shutdown(&d)==GX_DP_BUSY);
    assert(gx_dispatch_pump(&d,4,&n)==GX_DP_PROGRESS&&n==2&&!f.callbacks);
    advance(&f,5);await(&f,6);joined(w);assert(gx_dispatch_shutdown(&d)==GX_DP_DONE&&f.cancelled==4);
}
static void cancel_case(void){
    pthread_t w=setup(3,cancel_worker,true);await(&f,2);unsigned n=0;
    assert(gx_dispatch_pump(&d,1,&n)==GX_DP_PROGRESS&&n==1&&f.callbacks==1);
    advance(&f,5);await(&f,6);assert(gx_dispatch_stop(&d)==GX_DP_STOPPING);
    advance(&f,7);await(&f,8);joined(w);assert(gx_dispatch_shutdown(&d)==GX_DP_DONE&&f.cancelled==1);
}
static void mixed(void){
    pthread_t w=setup(0,mixed_worker,true);unsigned n=0;
    for(unsigned b=0;b<BATCHES;b++){
        await(&f,2+b*2);unsigned budget=1+b%4,done=0;
        while(done<4){assert(gx_dispatch_pump(&d,budget,&n)==GX_DP_PROGRESS&&n&&n<=budget);done+=n;}
        assert(done==4);advance(&f,3+b*2);
    }
    await(&f,2+BATCHES*2);assert(gx_dispatch_stop(&d)==GX_DP_STOPPING);advance(&f,3+BATCHES*2);
    await(&f,4+BATCHES*2);joined(w);assert(gx_dispatch_shutdown(&d)==GX_DP_DONE);
    assert(f.completed==BATCHES*4-BATCHES/4&&f.cancelled==BATCHES/4&&f.callbacks==f.completed);
    printf("mixed jobs=%u exact=%u cancelled=%u callbacks=%u\n",BATCHES*4,f.completed,f.cancelled,f.callbacks);
}
static const unsigned CONCURRENT_JOBS=4096;
static uint64_t event_snapshot(fixture *x,bool worker_side){
    assert(!pthread_mutex_lock(&x->m));uint64_t n=worker_side?x->worker_event:x->owner_event;assert(!pthread_mutex_unlock(&x->m));return n;
}
static void notify_event(fixture *x,bool worker_side){
    assert(!pthread_mutex_lock(&x->m));if(worker_side)x->worker_event++;else x->owner_event++;
    assert(!pthread_cond_broadcast(&x->cv));assert(!pthread_mutex_unlock(&x->m));
}
static void wait_event(fixture *x,bool worker_side,uint64_t old){
    assert(!pthread_mutex_lock(&x->m));
    while((worker_side?x->worker_event:x->owner_event)==old&&!(worker_side&&x->worker_finished))assert(!pthread_cond_wait(&x->cv,&x->m));
    assert(!pthread_mutex_unlock(&x->m));
}
static bool finished(fixture *x){
    assert(!pthread_mutex_lock(&x->m));bool n=x->worker_finished;assert(!pthread_mutex_unlock(&x->m));return n;
}
static void *concurrent_worker(void *p){
    fixture *x=p;await(x,1);
    struct {gx_dp_ticket t;unsigned id;bool active;} pending[GX_DISPATCH_SLOTS]={0};
    unsigned next=0,done=0;
    while(done<CONCURRENT_JOBS){
        uint64_t observed=event_snapshot(x,false);bool progress=false;
        for(unsigned j=0;j<GX_DISPATCH_SLOTS;j++)if(pending[j].active){
            gx_dp_completion c={0};gx_dp_result r=gx_dispatch_poll(&d,pending[j].t,&c);
            if(r==GX_DP_PENDING)continue;
            assert(r==GX_DP_READY);
            unsigned id=pending[j].id;
            if(c.result==GX_DP_JOB_CANCELLED)failed(&d,pending[j].t,GX_DP_JOB_CANCELLED);
            else{assert(c.result==GX_DP_JOB_OK);successful(&d,pending[j].t,(uint64_t)id*4096,1+id%1024);}
            pending[j].active=false;done++;progress=true;
        }
        for(unsigned j=0;j<GX_DISPATCH_SLOTS&&next<CONCURRENT_JOBS;j++)if(!pending[j].active){
            gx_dp_ticket t;gx_dp_result r=gx_dispatch_submit(&d,(gx_dp_request){generation,(uint64_t)next*4096,1+next%1024},&t);
            if(r==GX_DP_CAPACITY)break;
            assert(r==GX_DP_SUBMITTED);
            pending[j].t=t;pending[j].id=next;pending[j].active=true;
            if(next%11==0){r=gx_dispatch_cancel(&d,t);assert(r==GX_DP_REQUESTED||r==GX_DP_TOO_LATE);}
            next++;progress=true;
        }
        if(progress)notify_event(x,true);
        else wait_event(x,false,observed); /* external scheduling, not spin */
    }
    assert(!pthread_mutex_lock(&x->m));x->worker_finished=true;x->worker_event++;assert(!pthread_cond_broadcast(&x->cv));assert(!pthread_mutex_unlock(&x->m));
    await(x,2);assert(gx_dispatch_worker_detach(&d)==GX_DP_DONE);advance(x,3);return NULL;
}
static void concurrent(void){
    pthread_t w=setup(7,concurrent_worker,true);unsigned n=0,round=0;
    while(!finished(&f)){
        uint64_t observed=event_snapshot(&f,true);
        gx_dp_result r=gx_dispatch_pump(&d,1+round++%4,&n);
        if(r==GX_DP_PROGRESS){assert(n>0&&n<=4);notify_event(&f,false);}
        else{assert(r==GX_DP_IDLE&&n==0);wait_event(&f,true,observed);}
    }
    assert(gx_dispatch_stop(&d)==GX_DP_STOPPING);advance(&f,2);await(&f,3);joined(w);
    assert(gx_dispatch_shutdown(&d)==GX_DP_DONE&&f.completed+f.cancelled==CONCURRENT_JOBS&&!f.errors);
    printf("concurrent jobs=%u exact=%u cancelled=%u callbacks=%u\n",CONCURRENT_JOBS,f.completed,f.cancelled,f.callbacks);
}
static void poison_case(unsigned scenario){
    /* Each permanent ambiguity uses distinct process-lifetime storage. */
    pthread_t w=setup(scenario,poison_worker,true);await(&f,2);unsigned n=0;
    assert(gx_dispatch_pump(&d,4,&n)==GX_DP_QUARANTINED&&n==1&&f.callbacks==1);
    assert(atomic_load_explicit(&d.slots[ticket[0].slot].state,memory_order_acquire)==GX_DP_RETAINED);
    assert(atomic_load_explicit(&d.slots[ticket[1].slot].state,memory_order_acquire)==GX_DP_QUEUED);
    advance(&f,3);await(&f,4);assert(!pthread_join(w,NULL));
    assert(gx_dispatch_pump(&d,4,&n)==GX_DP_QUARANTINED&&f.callbacks==1);
    assert(gx_dispatch_shutdown(&d)==GX_DP_QUARANTINED&&f.retained);f.retained[0]=0xbc; /* synthetic late touch, retained lifetime */
}
int main(void){fixed();stop_case();cancel_case();mixed();concurrent();poison_case(4);active=&d_poison_count;active_fixture=&f_poison_count;poison_case(5);active=&d_poison_status;active_fixture=&f_poison_status;poison_case(6);puts("PASS own SPSC owner-thread dispatch, synthetic only");return 0;}
