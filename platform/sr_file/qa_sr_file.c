#include "gx_sr_file.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define TOTAL (UINT64_C(4294967296)+UINT64_C(196609))
typedef enum {TQ_OK,TQ_SIZE_ERROR,TQ_SIZE_MISMATCH,TQ_SIZE_UNKNOWN,TQ_SIZE_BAD_STATUS,
    TQ_READ_ERROR,TQ_SHORT,TQ_READ_UNKNOWN,TQ_READ_BAD_STATUS,TQ_BAD_COUNT,TQ_REENTER,TQ_CANCEL} fake_mode;
typedef struct {
    gx_sr_file *adapter;
    fake_mode mode;
    uint64_t expected,sizes,reads;
    unsigned reentries;
    atomic_bool *flag;
    void *retained_stage;
    size_t *retained_count;
    uint64_t *retained_size;
} fake;
static gx_sr_file poison_adapter[5];
static gx_session_reader poison_reader[5];
static fake poison_fake[5];
static unsigned char dst[GX_SR_MAX_READ+16];
static uint64_t checks,bytes,refusals,local_retirements;
static uint32_t rng=0x5ca7a1u;
static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static unsigned char val(uint64_t at){return (unsigned char)((at*UINT64_C(1315423911)^(at>>5)^0xa5u)&255u);}
static gx_srf_io_result size_cb(void *v,uint64_t *out){
    fake *f=v;f->sizes++;
    if(f->mode==TQ_SIZE_UNKNOWN){f->retained_size=out;return GX_SRF_IO_AMBIGUOUS;}
    if(f->mode==TQ_SIZE_BAD_STATUS)return (gx_srf_io_result)999;
    if(f->mode==TQ_SIZE_ERROR){*out=7;return GX_SRF_IO_ERROR;}
    *out=f->expected+(f->mode==TQ_SIZE_MISMATCH);
    return GX_SRF_IO_OK;
}
static gx_srf_io_result read_cb(void *v,uint64_t off,void *stage,size_t n,size_t *actual){
    fake *f=v;f->reads++;assert(n&&n<=GX_SR_MAX_READ&&off<=f->expected&&n<=f->expected-off);
    if(f->mode==TQ_READ_UNKNOWN){f->retained_stage=stage;f->retained_count=actual;return GX_SRF_IO_AMBIGUOUS;}
    if(f->mode==TQ_READ_BAD_STATUS)return (gx_srf_io_result)999;
    if(f->mode==TQ_REENTER){
        unsigned char byte=7;size_t got=31;gx_srf_stats m;
        assert(gx_srf_read(f->adapter,0,&byte,1,&got)==GX_SR_BACKEND_IO&&byte==7&&got==31);
        assert(gx_srf_stat(f->adapter,&m)==GX_SRF_REENTRANT);
        assert(gx_srf_retire(f->adapter)==GX_SRF_REENTRANT);f->reentries+=3;
    }
    unsigned char *p=stage;
    for(size_t i=0;i<n;i++)p[i]=val(off+i);
    if(f->mode==TQ_READ_ERROR){*actual=n;return GX_SRF_IO_ERROR;}
    if(f->mode==TQ_SHORT){*actual=n-1;return GX_SRF_IO_OK;}
    if(f->mode==TQ_BAD_COUNT){*actual=n+1;return GX_SRF_IO_OK;}
    if(f->mode==TQ_CANCEL)atomic_store_explicit(f->flag,true,memory_order_release);
    *actual=n;return GX_SRF_IO_OK;
}
static gx_srf_stats file_stat(gx_sr_file *s){
    gx_srf_stats m;assert(gx_srf_stat(s,&m)==GX_SRF_SNAPSHOT);
    assert(m.read_calls<=m.size_calls&&m.size_calls==m.requests);
    assert(m.exact_reads+m.short_reads+m.io_errors+m.ambiguous==m.requests);
    return m;
}
static gx_sr_stats reader_stat(gx_session_reader *s){
    gx_sr_stats m;assert(gx_sr_stat(s,&m)==GX_SR_SNAPSHOT);
    assert(m.issued-m.released==m.live);return m;
}
static void setup(gx_sr_file *a,gx_session_reader *r,fake *f,uint64_t id){
    f->adapter=a;f->expected=TOTAL;gx_srf_ops ops={size_cb,read_cb};
    assert(gx_srf_init(a,TOTAL,ops,f));assert(!f->sizes&&!f->reads);
    assert(gx_sr_init(r,id,7,TOTAL,gx_srf_read,a));assert(!f->sizes&&!f->reads);
}
static gx_sr_loan borrow(gx_session_reader *r){
    gx_sr_loan l={0};uint64_t size=0;assert(gx_sr_borrow(r,&l,&size)==GX_SR_BORROWED&&size==TOTAL);return l;
}
static void good(gx_session_reader *r,gx_sr_loan l,uint64_t off,size_t n,const atomic_bool *cancel){
    memset(dst,0x71,sizeof dst);size_t got=29;
    assert(gx_sr_read(r,l,off,dst+8,n,&got,cancel)==GX_SR_READ_OK&&got==n);
    for(unsigned i=0;i<8;i++){assert(dst[i]==0x71&&dst[n+8+i]==0x71);}
    for(size_t i=0;i<n;i++)assert(dst[i+8]==val(off+i));
    checks++;bytes+=n;
}
static void refused(gx_session_reader *r,gx_sr_loan l,uint64_t off,size_t n,const atomic_bool *cancel,gx_sr_result want){
    memset(dst,0x5b,sizeof dst);size_t got=49;
    assert(gx_sr_read(r,l,off,dst+8,n,&got,cancel)==want&&got==49);
    for(unsigned i=0;i<sizeof dst;i++){assert(dst[i]==0x5b);}
    refusals++;
}
static void finish(gx_sr_file *a,gx_session_reader *r,fake *f,gx_sr_loan l){
    const uint64_t sizes=f->sizes,reads=f->reads;
    assert(gx_sr_release(r,l)==GX_SR_LOAN_RETIRED);
    assert(gx_sr_shutdown(r)==GX_SR_LOCAL_RETIRED_REMOTE_UNVERIFIED);
    assert(gx_srf_retire(a)==GX_SRF_LOCAL_RETIRED_REMOTE_UNVERIFIED);
    assert(file_stat(a).phase==GX_SRF_LOCAL_RETIRED&&reader_stat(r).phase==GX_SR_LOCAL_RETIRED);
    assert(f->sizes==sizes&&f->reads==reads); /* retirement never touches resource */
    assert(gx_srf_retire(a)==GX_SRF_STOPPED);refusals++;
    unsigned char byte=77;size_t got=18;assert(gx_srf_read(a,0,&byte,1,&got)==GX_SR_BACKEND_IO&&byte==77&&got==18);
    assert(f->sizes==sizes&&f->reads==reads);refusals++;local_retirements++;
}
typedef struct {gx_sr_file *adapter;bool ran;} wrong_job;
static void *wrong(void *v){
    wrong_job *j=v;unsigned char byte=0x99;size_t got=17;gx_srf_stats m;
    assert(gx_srf_read(j->adapter,0,&byte,1,&got)==GX_SR_BACKEND_IO&&byte==0x99&&got==17);
    assert(gx_srf_stat(j->adapter,&m)==GX_SRF_WRONG_THREAD);
    assert(gx_srf_retire(j->adapter)==GX_SRF_WRONG_THREAD);j->ran=true;return NULL;
}
static void normal(void){
    gx_sr_file a={0};gx_session_reader r={0};fake f={0};setup(&a,&r,&f,101);
    gx_sr_loan l=borrow(&r);assert(!f.sizes&&!f.reads);
    unsigned char byte=99;size_t got=19;
    assert(gx_srf_read(&a,TOTAL,&byte,1,&got)==GX_SR_BACKEND_IO&&byte==99&&got==19);refusals++;
    assert(gx_srf_read(&a,UINT64_MAX,&byte,1,&got)==GX_SR_BACKEND_IO&&byte==99&&got==19);refusals++;
    assert(gx_srf_read(&a,0,a.scratch,1,&got)==GX_SR_BACKEND_IO&&got==19);refusals++;
    union {size_t n;unsigned char b[16];} alias={.n=321};
    assert(gx_srf_read(&a,0,alias.b,4,&alias.n)==GX_SR_BACKEND_IO&&alias.n==321);refusals++;
    assert(!f.sizes&&!f.reads);
    refused(&r,l,TOTAL,1,NULL,GX_SR_RANGE);
    refused(&r,l,0,GX_SR_MAX_READ+1,NULL,GX_SR_RANGE);
    f.mode=TQ_SIZE_ERROR;refused(&r,l,0,8,NULL,GX_SR_READ_IO);assert(f.sizes==1&&!f.reads);
    f.mode=TQ_READ_ERROR;refused(&r,l,0,8,NULL,GX_SR_READ_IO);
    f.mode=TQ_SHORT;refused(&r,l,0,8,NULL,GX_SR_READ_SHORT);
    f.mode=TQ_REENTER;good(&r,l,UINT64_C(4294967288),65536,NULL);assert(f.reentries==3);refusals+=3;
    f.mode=TQ_OK;good(&r,l,TOTAL-1,1,NULL);
    atomic_bool cancel;atomic_init(&cancel,true);uint64_t s=f.sizes,n=f.reads;
    refused(&r,l,0,6,&cancel,GX_SR_READ_CANCELLED);assert(f.sizes==s&&f.reads==n);
    atomic_store_explicit(&cancel,false,memory_order_release);f.flag=&cancel;f.mode=TQ_CANCEL;
    refused(&r,l,1,6,&cancel,GX_SR_READ_CANCELLED);assert(f.sizes==s+1&&f.reads==n+1);
    atomic_store_explicit(&cancel,false,memory_order_release);f.mode=TQ_OK;
    wrong_job j={&a,false};pthread_t t;assert(!pthread_create(&t,NULL,wrong,&j));
    for(unsigned i=0;i<4096;i++){
        size_t len=1+(rnd()%GX_SR_MAX_READ);uint64_t off=((uint64_t)rnd()<<32|rnd())%(TOTAL-len+1);
        good(&r,l,off,len,NULL);
    }
    assert(!pthread_join(t,NULL)&&j.ran);refusals+=3;
    gx_srf_stats m=file_stat(&a);gx_sr_stats rm=reader_stat(&r);
    assert(m.exact_reads==checks+1&&m.bytes_read==bytes+6&&m.short_reads==1&&m.io_errors==2);
    assert(m.size_calls==f.sizes&&m.read_calls==f.reads&&m.size_calls==m.read_calls+1);
    assert(rm.exact_reads==checks&&rm.bytes_read==bytes&&rm.cancelled==2);
    finish(&a,&r,&f,l);
}
static void mismatch(void){
    gx_sr_file a={0};gx_session_reader r={0};fake f={0};setup(&a,&r,&f,102);gx_sr_loan l=borrow(&r);
    f.mode=TQ_SIZE_MISMATCH;refused(&r,l,0,10,NULL,GX_SR_READ_IO);
    gx_srf_stats m=file_stat(&a);assert(m.size_mismatches==1&&m.io_errors==1&&m.size_calls==1&&!m.read_calls);
    f.mode=TQ_OK;refused(&r,l,0,10,NULL,GX_SR_READ_IO);assert(f.sizes==1&&!f.reads);
    m=file_stat(&a);assert(m.requests==1&&m.phase==GX_SRF_OPEN);
    finish(&a,&r,&f,l);
}
static void poison_case(unsigned i,fake_mode mode){
    gx_sr_file *a=&poison_adapter[i];gx_session_reader *r=&poison_reader[i];fake *f=&poison_fake[i];
    setup(a,r,f,200+i);gx_sr_loan l=borrow(r);f->mode=mode;
    refused(r,l,0,16,NULL,GX_SR_QUARANTINED);
    gx_srf_stats m=file_stat(a);gx_sr_stats rm=reader_stat(r);
    assert(m.phase==GX_SRF_POISON&&m.ambiguous==1&&m.requests==1&&rm.phase==GX_SR_POISON&&rm.live==1&&!rm.released);
    if(mode==TQ_SIZE_UNKNOWN||mode==TQ_SIZE_BAD_STATUS){assert(f->sizes==1&&!f->reads);}
    else assert(f->sizes==1&&f->reads==1);
    /* Deliberate post-return mutation of retained OWN adapter storage only.
       Neither session nor adapter accesses this reply after quarantine. */
    if(mode==TQ_SIZE_UNKNOWN){assert(f->retained_size);*f->retained_size=42;}
    if(mode==TQ_READ_UNKNOWN){assert(f->retained_stage&&f->retained_count);((unsigned char*)f->retained_stage)[0]=7;*f->retained_count=1;}
    uint64_t sizes=f->sizes,reads=f->reads;
    unsigned char byte=77;size_t got=11;
    assert(gx_srf_read(a,0,&byte,1,&got)==GX_SR_BACKEND_AMBIGUOUS&&byte==77&&got==11);refusals++;
    assert(gx_sr_release(r,l)==GX_SR_QUARANTINED&&gx_sr_shutdown(r)==GX_SR_QUARANTINED);refusals+=2;
    assert(gx_srf_retire(a)==GX_SRF_QUARANTINED);refusals++;
    assert(f->sizes==sizes&&f->reads==reads&&file_stat(a).ambiguous==1);
}
int main(void){
    normal();mismatch();
    poison_case(0,TQ_SIZE_UNKNOWN);poison_case(1,TQ_SIZE_BAD_STATUS);
    poison_case(2,TQ_READ_UNKNOWN);poison_case(3,TQ_READ_BAD_STATUS);poison_case(4,TQ_BAD_COUNT);
    assert(local_retirements==2);
    printf("SR_FILE PASS exact_reads=%" PRIu64 " bytes=%" PRIu64 " refusals=%" PRIu64
           " local_retirements=%" PRIu64 " quarantine=5 logical_large_offset=1\n",
           checks,bytes,refusals,local_retirements);
    return 0;
}
