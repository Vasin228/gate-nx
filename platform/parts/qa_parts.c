#include "gx_parts.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sched.h>
typedef struct {
    gx_parts *pool;
    const char *names[GX_PARTS_MAX];
    uint64_t len[GX_PARTS_MAX];
    bool opened[GX_PART_HANDLES][GX_PARTS_MAX];
    unsigned opens,closes,sizes,reads;
    int fail_open,fail_size,short_read,error_read,oversize_read,mismatch,cancel_size,cancel_read;
    bool reenter,block;
    gx_part_cancel *cancel;
    atomic_bool entered,cancel_done;
} fake;
static gx_parts pool;
static fake f;
static gx_part_cancel cancel;
static unsigned char out[GX_PART_READ_MAX];
static const uint64_t lens[5]={0,3,UINT64_C(4294967313),0,131071};
static const char *names[5]={"zero.bin","a/p1.bin","a/p2.bin","empty.bin","tail.bin"};
static unsigned char value(unsigned i,uint64_t off){return (unsigned char)((off^(off>>17)^(off>>33)^(i*101U))&255U);}
static void assert_busy(fake *x,unsigned h){
    if(x->reenter){gx_part_handle token={x->pool->domain,x->pool->lease[h].serial,h};assert(gx_parts_close(x->pool,token)==GX_PART_BUSY);assert(gx_parts_shutdown(x->pool)==GX_PART_BUSY);}
}
static bool open_ro(void *p,unsigned h,unsigned i,const char *name){
    fake *x=p;assert(h<GX_PART_HANDLES&&i<GX_PARTS_MAX&&!x->opened[h][i]&&!strcmp(name,x->names[i]));assert_busy(x,h);
    x->opens++;if((int)i==x->fail_open)return false;x->opened[h][i]=true;return true;
}
static bool size_ro(void *p,unsigned h,unsigned i,uint64_t *n){
    fake *x=p;assert(x->opened[h][i]);assert_busy(x,h);x->sizes++;
    if((int)i==x->cancel_size&&x->cancel)gx_part_cancel_request(x->cancel);
    if((int)i==x->fail_size)return false;
    *n=x->len[i]+((int)i==x->mismatch);return true;
}
static bool read_ro(void *p,unsigned h,unsigned i,uint64_t off,void *dst,size_t bytes,size_t *actual){
    fake *x=p;assert(x->opened[h][i]&&bytes&&off<=x->len[i]&&bytes<=x->len[i]-off);assert_busy(x,h);x->reads++;
    for(size_t j=0;j<bytes;j++)((unsigned char*)dst)[j]=value(i,off+j);
    if(x->block){atomic_store_explicit(&x->entered,true,memory_order_release);while(!atomic_load_explicit(&x->cancel_done,memory_order_acquire))sched_yield();}
    if((int)i==x->cancel_read&&x->cancel)gx_part_cancel_request(x->cancel);
    if((int)i==x->error_read)return false;
    *actual=(int)i==x->short_read?bytes-1:(int)i==x->oversize_read?bytes+1:bytes;return true;
}
static void close_ro(void *p,unsigned h,unsigned i){fake *x=p;assert(x->opened[h][i]);assert_busy(x,h);x->opened[h][i]=false;x->closes++;}
static const gx_part_provider OPS={open_ro,size_ro,read_ro,close_ro};
static void reset(void){
    memset(&pool,0,sizeof pool);memset(&f,0,sizeof f);f.pool=&pool;f.fail_open=f.fail_size=f.short_read=f.error_read=f.oversize_read=f.mismatch=f.cancel_size=f.cancel_read=-1;
    atomic_init(&f.entered,false);atomic_init(&f.cancel_done,false);gx_part_cancel_init(&cancel);f.cancel=&cancel;
    for(unsigned i=0;i<5;i++){f.names[i]=names[i];f.len[i]=lens[i];}
}
static void init(void){
    gx_part_spec p[5];char path[GX_PART_NAME_MAX+1];strcpy(path,names[1]);
    for(unsigned i=0;i<5;i++)p[i]=(gx_part_spec){i==1?path:names[i],strlen(names[i]),lens[i]};
    assert(gx_parts_init(&pool,OPS,&f,UINT64_C(0x1234),p,5));path[0]='z';p[2].length=1;
    assert(!gx_parts_init(&pool,OPS,&f,2,p,5));
}
static uint64_t total(void){uint64_t n=0;for(unsigned i=0;i<5;i++)n+=lens[i];return n;}
static unsigned char expected(uint64_t at){
    uint64_t base=0;for(unsigned i=0;i<5;i++){if(at>=base&&at-base<lens[i])return value(i,at-base);base+=lens[i];}assert(0);return 0;
}
static void check(gx_part_handle h,uint64_t off,size_t bytes){
    memset(out,0xa5,sizeof out);size_t got=888;uint64_t avail=total()-off;size_t want=avail<bytes?(size_t)avail:bytes;
    gx_part_result r=gx_parts_read(&pool,h,off,out,bytes,&got,&cancel);
    assert(r==(want<bytes?GX_PART_EOF:GX_PART_OK)&&got==want);
    for(size_t i=0;i<want;i++)assert(out[i]==expected(off+i));
    for(size_t i=want;i<bytes;i++)assert(out[i]==0xa5);
}
static void names_and_geometry(void){
    const char *bad[]={"","A.bin","../x","a/../b","a//b","a\\b","a:b","a/.hidden","/a","a/","a.","a./b","a b","a\n","é"};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)assert(!gx_parts_name_ok(bad[i],strlen(bad[i])));
    assert(gx_parts_name_ok("a/b-0_1.bin",11));char longname[122];memset(longname,'a',sizeof longname);
    assert(gx_parts_name_ok(longname,120)&&!gx_parts_name_ok(longname,121));assert(!gx_parts_name_ok("a\0b",3));
    reset();gx_part_spec p[]={{"a",1,INT64_MAX},{"b",1,INT64_MAX},{"c",1,2}};
    assert(!gx_parts_init(&pool,OPS,&f,1,p,3));p[2].length=1;assert(gx_parts_init(&pool,OPS,&f,1,p,3));assert(pool.total==UINT64_MAX);
    f.names[0]="a";f.names[1]="b";f.names[2]="c";f.len[0]=INT64_MAX;f.len[1]=INT64_MAX;f.len[2]=1;
    gx_part_handle h;size_t got=0;assert(gx_parts_open(&pool,&h)==GX_PART_OK);
    assert(gx_parts_read(&pool,h,UINT64_MAX-2,out,3,&got,NULL)==GX_PART_EOF&&got==2);
    assert(out[0]==value(1,INT64_MAX-1)&&out[1]==value(2,0));assert(gx_parts_close(&pool,h)==GX_PART_OK);
    reset();p[0].length=0;p[1].length=0;p[1].name="a";assert(!gx_parts_init(&pool,OPS,&f,1,p,2));
    p[1].name="b";p[1].length=(uint64_t)INT64_MAX+1;assert(!gx_parts_init(&pool,OPS,&f,1,p,2));
    p[1].length=0;assert(gx_parts_init(&pool,OPS,&f,1,p,2));f.names[0]="a";f.names[1]="b";f.len[0]=f.len[1]=0;
    assert(gx_parts_open(&pool,&h)==GX_PART_OK);assert(gx_parts_read(&pool,h,0,out,1,&got,NULL)==GX_PART_EOF&&got==0);
    assert(gx_parts_close(&pool,h)==GX_PART_OK&&gx_parts_shutdown(&pool)==GX_PART_OK);
}
static void lifecycle(void){
    reset();init();f.reenter=true;gx_part_handle h[4],sentinel={99,99,99};
    f.fail_open=2;assert(gx_parts_open(&pool,&sentinel)==GX_PART_IO&&sentinel.domain==99&&f.closes==2);
    f.fail_open=-1;f.mismatch=3;assert(gx_parts_open(&pool,&sentinel)==GX_PART_MISMATCH&&f.closes==6);
    f.mismatch=-1;f.fail_size=1;assert(gx_parts_open(&pool,&sentinel)==GX_PART_IO&&f.closes==8);
    f.fail_size=-1;
    for(unsigned i=0;i<4;i++){assert(gx_parts_open(&pool,&h[i])==GX_PART_OK);assert(h[i].slot==i);}
    assert(gx_parts_open(&pool,&sentinel)==GX_PART_CAPACITY&&sentinel.serial==99);
    assert(gx_parts_shutdown(&pool)==GX_PART_BUSY);
    uint64_t size=0;assert(gx_parts_size(&pool,h[0],&size)==GX_PART_OK&&size==total());
    gx_part_handle bad=h[0];bad.domain++;assert(gx_parts_size(&pool,bad,&size)==GX_PART_STALE);bad=h[0];bad.serial++;assert(gx_parts_close(&pool,bad)==GX_PART_STALE);
    check(h[0],0,32);check(h[1],1,32);check(h[2],UINT64_C(4294967290),128);
    check(h[3],total()-7,64);check(h[3],total(),8);check(h[0],total(),0);check(h[0],total()-GX_PART_READ_MAX,GX_PART_READ_MAX);
    gx_part_handle stale=h[1];assert(gx_parts_close(&pool,h[1])==GX_PART_OK);assert(gx_parts_close(&pool,h[1])==GX_PART_STALE);
    assert(gx_parts_open(&pool,&h[1])==GX_PART_OK&&h[1].slot==stale.slot&&h[1].serial!=stale.serial);
    size_t got=99;assert(gx_parts_read(&pool,stale,0,out,1,&got,NULL)==GX_PART_STALE&&got==99);
    assert(gx_parts_read(&pool,h[0],total()+1,out,1,&got,NULL)==GX_PART_RANGE&&got==99);
    assert(gx_parts_read(&pool,h[0],0,&pool,1,&got,NULL)==GX_PART_REJECT&&got==99);
    assert(gx_parts_read(&pool,h[0],0,out,GX_PART_READ_MAX+1,&got,NULL)==GX_PART_REJECT&&got==99);
    for(unsigned i=0;i<4;i++)assert(gx_parts_close(&pool,h[i])==GX_PART_OK);
    assert(gx_parts_shutdown(&pool)==GX_PART_OK&&gx_parts_open(&pool,&sentinel)==GX_PART_STOPPED);
    assert(f.opens==f.closes+1); /* one failed open never acquired an actual file */
}
static void unchanged(gx_part_handle h,gx_part_result want){
    memset(out,0x77,64);size_t got=99;assert(gx_parts_read(&pool,h,1,out,64,&got,&cancel)==want&&got==99);
    for(unsigned i=0;i<64;i++)assert(out[i]==0x77);
}
static void *request_cancel(void *p){
    fake *x=p;while(!atomic_load_explicit(&x->entered,memory_order_acquire))sched_yield();
    gx_part_cancel_request(x->cancel);atomic_store_explicit(&x->cancel_done,true,memory_order_release);return NULL;
}
static void faults(void){
    reset();init();gx_part_handle h;assert(gx_parts_open(&pool,&h)==GX_PART_OK);
    f.short_read=2;unchanged(h,GX_PART_SHORT);f.short_read=-1;f.error_read=2;unchanged(h,GX_PART_IO);
    f.error_read=-1;f.oversize_read=2;unchanged(h,GX_PART_IO);f.oversize_read=-1;
    f.mismatch=2;unchanged(h,GX_PART_MISMATCH);f.mismatch=-1;f.fail_size=2;unchanged(h,GX_PART_IO);f.fail_size=-1;
    gx_part_cancel_request(&cancel);unsigned reads=f.reads,sizes=f.sizes;unchanged(h,GX_PART_CANCELLED);assert(f.reads==reads&&f.sizes==sizes);
    gx_part_cancel_init(&cancel);f.cancel_size=2;reads=f.reads;unchanged(h,GX_PART_CANCELLED);assert(f.reads==reads+1);f.cancel_size=-1;
    gx_part_cancel_init(&cancel);f.cancel_read=2;unchanged(h,GX_PART_CANCELLED);f.cancel_read=-1;
    gx_part_cancel_init(&cancel);f.block=true;pthread_t worker;assert(!pthread_create(&worker,NULL,request_cancel,&f));unchanged(h,GX_PART_CANCELLED);assert(!pthread_join(worker,NULL));f.block=false;
    gx_part_cancel_init(&cancel);check(h,1,64);assert(gx_parts_close(&pool,h)==GX_PART_OK&&f.closes==5);assert(gx_parts_shutdown(&pool)==GX_PART_OK);
}
static uint64_t rng=UINT64_C(0xfaf47261b43322a1);
static uint64_t rnd(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}
static void mixed(void){
    reset();init();gx_part_handle h[4];for(unsigned i=0;i<4;i++)assert(gx_parts_open(&pool,&h[i])==GX_PART_OK);
    for(unsigned j=0;j<128000;j++){
        uint64_t v=rnd(),off=v%(total()+1);size_t n=1+(size_t)(rnd()%512);
        if((j&31)==0)off=3+lens[2]-1;
        if((j&63)==0)off=total()-1;
        check(h[j%4],off,n);
    }
    for(unsigned i=0;i<4;i++)assert(gx_parts_close(&pool,h[i])==GX_PART_OK);
    assert(gx_parts_shutdown(&pool)==GX_PART_OK&&f.opens==20&&f.closes==20);
    printf("mixed read_at cases=128000 physical read calls=%u size rechecks=%u\n",f.reads,f.sizes);
}
int main(void){names_and_geometry();lifecycle();faults();mixed();puts("PASS own bounded read-only parts, no real filesystem/device");return 0;}
