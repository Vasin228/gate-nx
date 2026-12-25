#include "gx_session_reader.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { DATA_N=196609 };
typedef enum { TQ_OK,TQ_SHORT,TQ_OK_SHORT,TQ_IO,TQ_CANCEL,TQ_REENTER,TQ_HOLD,TQ_UNKNOWN,TQ_BAD_STATUS,TQ_BAD_COUNT } fake_mode;
typedef struct {
    gx_session_reader *reader;
    gx_sr_loan loan;
    fake_mode mode;
    uint64_t calls;
    unsigned reentries;
    pthread_mutex_t lock;
    pthread_cond_t cv;
    bool entered,continue_read,wrote;
    atomic_bool *flag;
    void *retained_stage;
    size_t *retained_actual;
} fake;
static unsigned char data[DATA_N];
static unsigned char dst[GX_SR_MAX_READ+16];
static gx_session_reader poison[3];
static fake poison_fake[3];
static uint64_t read_ok_count,byte_count,loan_cycles,stale_refusals,other_refusals;
static uint32_t rng=0x75b1a13u;
static unsigned char value(size_t at){return (unsigned char)((at*UINT64_C(1315423911)^(at>>5)^0xa5u)&255u);}
static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static gx_sr_stats snapshot(gx_session_reader *s){
    gx_sr_stats m;assert(gx_sr_stat(s,&m)==GX_SR_SNAPSHOT);
    assert(m.issued>=m.released&&m.issued-m.released==m.live&&m.live<=GX_SR_LOANS_MAX);
    assert(m.backend_calls<=m.read_requests);
    assert(m.exact_reads+m.short_reads+m.io_errors+m.cancelled+m.ambiguous==m.read_requests);
    return m;
}
static gx_sr_backend_result read_backend(void *v,uint64_t off,void *stage,size_t n,size_t *actual){
    fake *f=v;f->calls++;
    assert(off<=DATA_N&&n&&n<=DATA_N-off);
    if(f->mode==TQ_REENTER){
        gx_sr_loan q={0};uint64_t size=99;unsigned char byte=7;size_t got=31;gx_sr_stats m;
        assert(gx_sr_borrow(f->reader,&q,&size)==GX_SR_REENTRANT&&size==99&&!q.serial);
        assert(gx_sr_read(f->reader,f->loan,0,&byte,1,&got,NULL)==GX_SR_REENTRANT&&byte==7&&got==31);
        assert(gx_sr_release(f->reader,f->loan)==GX_SR_REENTRANT);
        assert(gx_sr_stat(f->reader,&m)==GX_SR_REENTRANT);
        assert(gx_sr_shutdown(f->reader)==GX_SR_REENTRANT);
        f->reentries+=5;
    }
    if(f->mode==TQ_HOLD){
        assert(!pthread_mutex_lock(&f->lock));f->entered=true;assert(!pthread_cond_broadcast(&f->cv));
        while(!f->continue_read){assert(!pthread_cond_wait(&f->cv,&f->lock));}
        assert(!pthread_mutex_unlock(&f->lock));
    }
    if(f->mode==TQ_UNKNOWN){
        /* Own independent synthetic asynchronous writer may retain both
           stage and count on unknown result. Reader must not inspect them. */
        assert(!pthread_mutex_lock(&f->lock));
        f->retained_stage=stage;f->retained_actual=actual;f->entered=true;
        assert(!pthread_cond_broadcast(&f->cv));assert(!pthread_mutex_unlock(&f->lock));
        return GX_SR_BACKEND_AMBIGUOUS;
    }
    if(f->mode==TQ_BAD_STATUS){return (gx_sr_backend_result)999;}
    if(f->mode==TQ_BAD_COUNT){*actual=n+1;return GX_SR_BACKEND_OK;}
    if(f->mode==TQ_CANCEL){return GX_SR_BACKEND_CANCELLED;}
    memcpy(stage,data+(size_t)off,n);
    if(f->mode==TQ_SHORT){*actual=n/2;return GX_SR_BACKEND_SHORT;}
    if(f->mode==TQ_OK_SHORT){*actual=n-1;return GX_SR_BACKEND_OK;}
    if(f->mode==TQ_IO){*actual=0;return GX_SR_BACKEND_IO;}
    *actual=n;return GX_SR_BACKEND_OK;
}
static gx_sr_loan borrow(gx_session_reader *s){
    gx_sr_loan q={0};uint64_t z=0;
    assert(gx_sr_borrow(s,&q,&z)==GX_SR_BORROWED&&z==snapshot(s).total);
    assert(q.serial&&q.domain&&q.generation&&q.slot<GX_SR_LOANS_MAX);return q;
}
static void read_ok(gx_session_reader *s,gx_sr_loan q,size_t off,size_t n,const atomic_bool *cancel){
    memset(dst,0x71,sizeof dst);size_t got=90;
    assert(gx_sr_read(s,q,off,dst+8,n,&got,cancel)==GX_SR_READ_OK&&got==n);
    for(unsigned i=0;i<8;i++){assert(dst[i]==0x71&&dst[n+8+i]==0x71);}
    for(size_t i=0;i<n;i++)assert(dst[i+8]==value(off+i));
    read_ok_count++;byte_count+=n;
}
static void refuse_read(gx_session_reader *s,gx_sr_loan q,uint64_t off,size_t n,const atomic_bool *cancel,gx_sr_result want){
    memset(dst,0x91,sizeof dst);size_t got=123;
    assert(gx_sr_read(s,q,off,dst+8,n,&got,cancel)==want&&got==123);
    for(unsigned i=0;i<sizeof dst;i++){assert(dst[i]==0x91);}
    if(want==GX_SR_STALE)stale_refusals++;else other_refusals++;
}
typedef struct {gx_session_reader *s;gx_sr_loan q;bool ran;} wrong_job;
static void *wrong_thread(void *v){
    wrong_job *j=v;gx_sr_loan q={0};uint64_t z=16;unsigned char byte=3;size_t n=41;gx_sr_stats m;
    assert(gx_sr_borrow(j->s,&q,&z)==GX_SR_WRONG_THREAD&&!q.serial&&z==16);
    assert(gx_sr_read(j->s,j->q,0,&byte,1,&n,NULL)==GX_SR_WRONG_THREAD&&byte==3&&n==41);
    assert(gx_sr_release(j->s,j->q)==GX_SR_WRONG_THREAD);
    assert(gx_sr_stat(j->s,&m)==GX_SR_WRONG_THREAD);
    assert(gx_sr_shutdown(j->s)==GX_SR_WRONG_THREAD);
    j->ran=true;return NULL;
}
static void *cancel_thread(void *v){
    fake *f=v;assert(!pthread_mutex_lock(&f->lock));
    while(!f->entered){assert(!pthread_cond_wait(&f->cv,&f->lock));}
    atomic_store_explicit(f->flag,true,memory_order_release);f->continue_read=true;
    assert(!pthread_cond_broadcast(&f->cv));assert(!pthread_mutex_unlock(&f->lock));return NULL;
}
static void *unknown_writer(void *v){
    fake *f=v;assert(!pthread_mutex_lock(&f->lock));
    while(!f->entered){assert(!pthread_cond_wait(&f->cv,&f->lock));}
    /* Actual asynchronous mutation into only retained session-owned storage.
       No external user output/cancel pointer passed by reader. */
    unsigned char *p=f->retained_stage;p[0]=0x42;*f->retained_actual=1;f->wrote=true;
    atomic_store_explicit(f->flag,true,memory_order_release);
    assert(!pthread_mutex_unlock(&f->lock));return NULL;
}
static void normal(void){
    gx_session_reader s={0};fake f={0};f.reader=&s;
    assert(gx_sr_init(&s,101,7,DATA_N,read_backend,&f));
    gx_sr_loan q[GX_SR_LOANS_MAX];
    for(unsigned i=0;i<GX_SR_LOANS_MAX;i++)q[i]=borrow(&s);
    gx_sr_loan no={0};uint64_t size=54;
    assert(gx_sr_borrow(&s,&no,&size)==GX_SR_CAPACITY&&!no.serial&&size==54);other_refusals++;
    assert(gx_sr_shutdown(&s)==GX_SR_BUSY);other_refusals++;
    gx_sr_loan old=q[1];assert(gx_sr_release(&s,old)==GX_SR_LOAN_RETIRED);q[1]=borrow(&s);
    assert(q[1].slot==old.slot&&q[1].serial!=old.serial);
    refuse_read(&s,old,0,1,NULL,GX_SR_STALE);assert(gx_sr_release(&s,old)==GX_SR_STALE);stale_refusals++;
    gx_sr_loan bad=q[0];bad.generation++;
    refuse_read(&s,bad,0,1,NULL,GX_SR_STALE);
    bad=q[0];bad.domain++;assert(gx_sr_release(&s,bad)==GX_SR_STALE);stale_refusals++;
    bad=q[0];bad.slot=GX_SR_LOANS_MAX;refuse_read(&s,bad,0,1,NULL,GX_SR_STALE);
    refuse_read(&s,q[0],DATA_N,1,NULL,GX_SR_RANGE);
    refuse_read(&s,q[0],UINT64_MAX,1,NULL,GX_SR_RANGE);
    refuse_read(&s,q[0],0,0,NULL,GX_SR_RANGE);
    refuse_read(&s,q[0],0,GX_SR_MAX_READ+1,NULL,GX_SR_RANGE);
    size_t actual=13;
    assert(gx_sr_read(&s,q[0],0,s.stage,1,&actual,NULL)==GX_SR_REJECT&&actual==13);other_refusals++;
    union {size_t n;unsigned char b[16];} alias={.n=321};
    assert(gx_sr_read(&s,q[0],0,alias.b,4,&alias.n,NULL)==GX_SR_REJECT&&alias.n==321);other_refusals++;
    atomic_bool cancel;atomic_init(&cancel,false);
    assert(gx_sr_read(&s,q[0],0,&cancel,1,&actual,&cancel)==GX_SR_REJECT&&actual==13);other_refusals++;
    f.mode=TQ_SHORT;refuse_read(&s,q[0],0,5,NULL,GX_SR_READ_SHORT);
    f.mode=TQ_OK_SHORT;refuse_read(&s,q[0],0,5,NULL,GX_SR_READ_SHORT);
    f.mode=TQ_IO;refuse_read(&s,q[0],0,5,NULL,GX_SR_READ_IO);
    f.mode=TQ_CANCEL;refuse_read(&s,q[0],0,5,NULL,GX_SR_READ_CANCELLED);
    f.mode=TQ_OK;atomic_store_explicit(&cancel,true,memory_order_release);
    uint64_t calls=f.calls;refuse_read(&s,q[0],0,5,&cancel,GX_SR_READ_CANCELLED);assert(f.calls==calls);
    atomic_store_explicit(&cancel,false,memory_order_release);
    assert(!pthread_mutex_init(&f.lock,NULL)&&!pthread_cond_init(&f.cv,NULL));f.flag=&cancel;f.mode=TQ_HOLD;
    pthread_t cancellation;assert(!pthread_create(&cancellation,NULL,cancel_thread,&f));
    refuse_read(&s,q[0],0,5,&cancel,GX_SR_READ_CANCELLED);
    assert(!pthread_join(cancellation,NULL)&&f.continue_read&&f.entered);
    assert(!pthread_cond_destroy(&f.cv)&&!pthread_mutex_destroy(&f.lock));
    atomic_store_explicit(&cancel,false,memory_order_release);
    f.mode=TQ_REENTER;f.loan=q[0];read_ok(&s,q[0],1,65536,&cancel);assert(f.reentries==5);other_refusals+=5;
    f.mode=TQ_OK;
    wrong_job j={&s,q[0],false};pthread_t wrong;assert(!pthread_create(&wrong,NULL,wrong_thread,&j));
    /* Wrong thread checks only immutable identity; owner may proceed. */
    for(unsigned i=0;i<8192;i++){
        unsigned ix=i%GX_SR_LOANS_MAX;gx_sr_loan prev=q[ix];
        assert(gx_sr_release(&s,prev)==GX_SR_LOAN_RETIRED);
        q[ix]=borrow(&s);assert(q[ix].slot==prev.slot&&q[ix].serial>prev.serial);
        assert(gx_sr_release(&s,prev)==GX_SR_STALE);stale_refusals++;
        size_t n=1+(rnd()%GX_SR_MAX_READ),off=rnd()%(DATA_N-n+1u);read_ok(&s,q[ix],off,n,NULL);
        loan_cycles++;
    }
    assert(!pthread_join(wrong,NULL)&&j.ran);other_refusals+=5;
    for(unsigned i=0;i<GX_SR_LOANS_MAX;i++)assert(gx_sr_release(&s,q[i])==GX_SR_LOAN_RETIRED);
    gx_sr_stats m=snapshot(&s);
    assert(m.issued==GX_SR_LOANS_MAX+1+loan_cycles&&m.issued==m.released&&!m.live);
    assert(m.exact_reads==read_ok_count&&m.bytes_read==byte_count&&m.short_reads==2&&m.io_errors==1&&m.cancelled==3);
    assert(m.backend_calls==f.calls&&m.read_requests==m.backend_calls+1);
    calls=f.calls;assert(gx_sr_shutdown(&s)==GX_SR_LOCAL_RETIRED_REMOTE_UNVERIFIED);
    assert(snapshot(&s).phase==GX_SR_LOCAL_RETIRED&&f.calls==calls);
    assert(gx_sr_shutdown(&s)==GX_SR_STOPPED&&gx_sr_release(&s,q[0])==GX_SR_STOPPED);other_refusals+=2;
}
static void quarantined(unsigned i,fake_mode mode){
    gx_session_reader *s=&poison[i];fake *f=&poison_fake[i];f->reader=s;f->mode=mode;
    assert(gx_sr_init(s,200+i,9,DATA_N,read_backend,f));
    gx_sr_loan q=borrow(s);gx_sr_loan other=borrow(s);
    pthread_t writer;atomic_bool flag;atomic_init(&flag,false);
    if(mode==TQ_UNKNOWN){
        f->flag=&flag;assert(!pthread_mutex_init(&f->lock,NULL)&&!pthread_cond_init(&f->cv,NULL));
        assert(!pthread_create(&writer,NULL,unknown_writer,f));
    }
    refuse_read(s,q,0,10,mode==TQ_UNKNOWN?&flag:NULL,GX_SR_QUARANTINED);
    if(mode==TQ_UNKNOWN){
        assert(!pthread_join(writer,NULL)&&f->wrote&&atomic_load_explicit(&flag,memory_order_acquire));
        assert(!pthread_cond_destroy(&f->cv)&&!pthread_mutex_destroy(&f->lock));
    }
    gx_sr_stats m=snapshot(s);assert(m.phase==GX_SR_POISON&&m.ambiguous==1&&m.live==2&&!m.released&&m.backend_calls==1);
    assert(gx_sr_release(s,q)==GX_SR_QUARANTINED&&gx_sr_release(s,other)==GX_SR_QUARANTINED);other_refusals+=2;
    assert(gx_sr_shutdown(s)==GX_SR_QUARANTINED);other_refusals++;
    refuse_read(s,other,0,1,NULL,GX_SR_QUARANTINED);
    gx_sr_loan no={0};uint64_t size=78;
    assert(gx_sr_borrow(s,&no,&size)==GX_SR_QUARANTINED&&size==78&&!no.serial);other_refusals++;
    assert(f->calls==1&&snapshot(s).live==2);
}
static void empty(void){
    gx_session_reader s={0};fake f={0};assert(!gx_sr_init(&s,0,1,0,read_backend,&f));other_refusals++;
    assert(!gx_sr_init(&s,1,0,0,read_backend,&f));other_refusals++;
    assert(!gx_sr_init(&s,1,1,0,NULL,&f));other_refusals++;
    assert(gx_sr_init(&s,303,9,0,read_backend,&f));
    gx_sr_loan q=borrow(&s);refuse_read(&s,q,0,1,NULL,GX_SR_RANGE);
    assert(gx_sr_release(&s,q)==GX_SR_LOAN_RETIRED);
    assert(gx_sr_shutdown(&s)==GX_SR_LOCAL_RETIRED_REMOTE_UNVERIFIED&&f.calls==0);
}
int main(void){
    for(size_t i=0;i<DATA_N;i++)data[i]=value(i);
    normal();quarantined(0,TQ_UNKNOWN);quarantined(1,TQ_BAD_STATUS);quarantined(2,TQ_BAD_COUNT);empty();
    printf("SESSION_LOAN PASS cycles=%" PRIu64 " exact_reads=%" PRIu64 " bytes=%" PRIu64
           " stale=%" PRIu64 " refusals=%" PRIu64 " quarantine=3 logical_teardown=2\n",
           loan_cycles,read_ok_count,byte_count,stale_refusals,other_refusals);
    return 0;
}
