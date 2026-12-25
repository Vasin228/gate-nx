#include "gx_save.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    unsigned char live[2][GX_SAVE_EXTENT],durable[2][GX_SAVE_EXTENT];
    bool journal,read_fail,commit_fail,commit_after;
    unsigned call,fail_at,close_writes,commits,reads,mask;
    size_t partial;
} fake;
static bool read_exact(void *p,unsigned slot,size_t off,void *dst,size_t bytes){
    fake *f=p;assert(slot<2&&bytes&&off<=GX_SAVE_EXTENT&&bytes<=GX_SAVE_EXTENT-off);
    f->reads++;if(f->read_fail)return false;memcpy(dst,f->live[slot]+off,bytes);return true;
}
static bool write_sync(void *p,unsigned slot,size_t off,const void *src,size_t bytes){
    fake *f=p;assert(slot<2&&bytes&&off<=GX_SAVE_EXTENT&&bytes<=GX_SAVE_EXTENT-off);
    f->call++;f->mask|=1U<<slot;
    bool fail=f->call==f->fail_at;size_t n=fail&&f->partial<bytes?f->partial:bytes;
    memcpy(f->live[slot]+off,src,n);
    if(!f->journal)memcpy(f->durable[slot]+off,src,n);
    f->close_writes++;return !fail;
}
static bool commit(void *p){
    fake *f=p;f->commits++;
    if(!f->commit_fail||f->commit_after)memcpy(f->durable,f->live,sizeof f->durable);
    return !f->commit_fail;
}
static const gx_save_provider OPS={read_exact,write_sync,commit};
static const uint8_t ID[16]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
static gx_save cur;
static fake fs,baseline[2];
static unsigned char in[GX_SAVE_MAX],out[GX_SAVE_MAX],old[GX_SAVE_MAX],prior[GX_SAVE_EXTENT];
static void reset(bool journal){
    memset(&cur,0,sizeof cur);memset(&fs,0,sizeof fs);fs.journal=journal;
    assert(gx_save_init(&cur,OPS,&fs,ID,true));assert(gx_save_format_fresh(&cur)==GX_SAVE_OK);
    assert(gx_save_format_fresh(&cur)==GX_SAVE_REJECT);fs.call=fs.mask=0;
}
static void reopen(void){
    memcpy(fs.live,fs.durable,sizeof fs.live);fs.fail_at=0;fs.call=0;fs.mask=0;fs.read_fail=false;fs.commit_fail=false;
    memset(&cur,0,sizeof cur);assert(gx_save_init(&cur,OPS,&fs,ID,false));
}
static uint32_t rng=0x44b7a09c;
static uint32_t rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static void pattern(unsigned char *p,size_t n,unsigned k){for(size_t i=0;i<n;i++)p[i]=(unsigned char)(k+i*31U+(i>>4));}
static void assert_value(uint64_t gen,const unsigned char *data,size_t len){
    uint64_t g=99;size_t n=99;memset(out,0xa5,sizeof out);
    gx_save_result r=gx_save_load(&cur,out,sizeof out,&n,&g);
    assert(r==GX_SAVE_OK||r==GX_SAVE_RECOVERED);assert(g==gen&&n==len&&!memcmp(out,data,len));
    for(size_t i=len;i<sizeof out;i++)assert(out[i]==0xa5);
}
static void fixed(void){
    assert(gx_save_crc32("123456789",9)==UINT32_C(0xcbf43926));assert(gx_save_crc32(NULL,0)==0);
    reset(true);uint64_t g=0xabcdef;size_t n=77;memset(out,0xcc,sizeof out);
    assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_EMPTY&&n==77&&g==0xabcdef&&out[0]==0xcc);
    assert(gx_save_store(&cur,NULL,1,&g)==GX_SAVE_REJECT);
    assert(gx_save_store(&cur,in,GX_SAVE_MAX+1,&g)==GX_SAVE_REJECT);
    assert(gx_save_store(&cur,&cur,1,&g)==GX_SAVE_REJECT);
    assert(gx_save_store(&cur,in,8,(uint64_t*)in)==GX_SAVE_REJECT);
    assert(gx_save_store(&cur,NULL,0,&g)==GX_SAVE_OK&&g==1&&fs.mask==1);
    assert_value(1,in,0);
    pattern(in,sizeof in,42);fs.mask=0;assert(gx_save_store(&cur,in,sizeof in,&g)==GX_SAVE_OK&&g==2&&fs.mask==2);
    assert_value(2,in,sizeof in);
    n=123;g=987;memset(out,0x33,sizeof out);
    assert(gx_save_load(&cur,out,100,&n,&g)==GX_SAVE_CAPACITY&&n==123&&g==987&&out[0]==0x33);
    assert(gx_save_load(&cur,&cur,10,&n,&g)==GX_SAVE_REJECT);
    assert(gx_save_load(&cur,out,10,(size_t*)out,&g)==GX_SAVE_REJECT);
    fs.read_fail=true;unsigned calls=fs.call;
    assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_IO&&n==123&&g==987);
    assert(gx_save_store(&cur,in,4,&g)==GX_SAVE_IO&&g==987&&fs.call==calls);
    fs.read_fail=false;reopen();assert_value(2,in,sizeof in);
}
static void baselines(void){
    for(unsigned mode=0;mode<2;mode++){
        reset(mode!=0);uint64_t g=0;
        pattern(in,257,8);assert(gx_save_store(&cur,in,257,&g)==GX_SAVE_OK&&g==1);
        pattern(old,193,23);assert(gx_save_store(&cur,old,193,&g)==GX_SAVE_OK&&g==2);
        baseline[mode]=fs;
    }
}
static void fault_case(unsigned mode,unsigned stage,size_t prefix,bool commit_error,bool commit_after,unsigned *older,unsigned *newer){
    fs=baseline[mode];reopen();memcpy(prior,fs.durable[1],sizeof prior);
    pattern(in,257,99);fs.fail_at=stage;fs.partial=prefix;fs.commit_fail=commit_error;fs.commit_after=commit_after;
    uint64_t g=12345;assert(gx_save_store(&cur,in,257,&g)==GX_SAVE_UNCERTAIN&&g==12345);
    unsigned calls=fs.call,commits=fs.commits;
    assert(gx_save_store(&cur,in,257,&g)==GX_SAVE_QUARANTINED&&fs.call==calls&&fs.commits==commits);
    size_t n=91;memset(out,0x55,sizeof out);assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_QUARANTINED&&n==91&&g==12345&&out[0]==0x55);
    assert(fs.mask==1&&!memcmp(fs.live[1],prior,sizeof prior)&&!memcmp(fs.durable[1],prior,sizeof prior));
    reopen();n=0;g=0;gx_save_result r=gx_save_load(&cur,out,sizeof out,&n,&g);
    assert(r==GX_SAVE_OK||r==GX_SAVE_RECOVERED);
    if(g==2){assert(n==193&&!memcmp(out,old,n));(*older)++;}
    else{assert(g==3&&n==257&&!memcmp(out,in,n));(*newer)++;}
    /* The next write must use the peer of the recovered newest generation. */
    unsigned want=1U<<(unsigned)(g&1U);uint64_t next=g+1;
    assert(gx_save_store(&cur,in,257,&g)==GX_SAVE_OK&&g==next&&fs.mask==want);
    assert_value(next,in,257);
}
static void faults(void){
    baselines();unsigned older=0,newer=0,total=0;
    for(unsigned mode=0;mode<2;mode++){
        for(unsigned stage=1;stage<=3;stage++){
            size_t bytes=stage==2?257:GX_SAVE_HEADER;
            for(size_t prefix=0;prefix<=bytes;prefix++){
                fault_case(mode,stage,prefix,false,false,&older,&newer);total++;
            }
        }
        for(unsigned after=0;after<2;after++){fault_case(mode,0,0,true,after!=0,&older,&newer);total++;}
    }
    printf("crash/failure cases=%u recovered old=%u recovered new=%u\n",total,older,newer);
}
static void corruption(void){
    uint64_t g=123;size_t n=987;unsigned calls;
    for(unsigned mode=0;mode<2;mode++){
        fs=baseline[mode];fs.durable[0][0]^=1;reopen();calls=fs.call;
        assert(gx_save_store(&cur,in,10,&g)==GX_SAVE_CORRUPT&&fs.call==calls);
        assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_CORRUPT&&g==123&&n==987);
        fs=baseline[mode];fs.durable[1][GX_SAVE_DATA+5]^=1;reopen();
        pattern(in,257,8);assert_value(1,in,257);
        fs=baseline[mode];uint8_t *ver=fs.durable[1]+GX_SAVE_OWNER;ver[8]=2;
        uint32_t vcrc=gx_save_crc32(ver,60);for(unsigned i=0;i<4;i++)ver[60+i]=(uint8_t)(vcrc>>(i*8));reopen();
        assert(gx_save_store(&cur,in,1,&g)==GX_SAVE_CORRUPT);
        fs=baseline[mode];fs.durable[1][GX_SAVE_OWNER+40]^=1;reopen();assert_value(1,in,257);
        fs=baseline[mode];fs.durable[0][GX_SAVE_DATA+1]^=1;fs.durable[1][GX_SAVE_DATA+1]^=1;reopen();
        assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_CORRUPT);
        fs=baseline[mode];uint8_t *h=fs.durable[1]+GX_SAVE_OWNER;h[16]=10;
        uint32_t crc=gx_save_crc32(h,60);for(unsigned i=0;i<4;i++)h[60+i]=(uint8_t)(crc>>(i*8));
        reopen();assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_CORRUPT); /* valid parity but gap */
        fs=baseline[mode];h=fs.durable[0]+GX_SAVE_OWNER;for(unsigned i=0;i<8;i++)h[16+i]=255;
        crc=gx_save_crc32(h,60);for(unsigned i=0;i<4;i++)h[60+i]=(uint8_t)(crc>>(i*8));
        memset(fs.durable[1]+GX_SAVE_OWNER,0,GX_SAVE_HEADER);reopen();
        assert(gx_save_store(&cur,in,1,&g)==GX_SAVE_EXHAUSTED&&fs.call==0);
    }
}
static void format_failures(void){
    for(unsigned mode=0;mode<2;mode++)for(unsigned stage=1;stage<=2;stage++)for(unsigned n=0;n<=128;n+=16){
        memset(&cur,0,sizeof cur);memset(&fs,0,sizeof fs);fs.journal=mode!=0;
        assert(gx_save_init(&cur,OPS,&fs,ID,true));fs.fail_at=stage;fs.partial=n;
        assert(gx_save_format_fresh(&cur)==GX_SAVE_UNCERTAIN);assert(gx_save_format_fresh(&cur)==GX_SAVE_QUARANTINED);
    }
}
static void first_generation(void){
    unsigned empty=0,damaged=0,newer=0,total=0;
    for(unsigned mode=0;mode<2;mode++)for(unsigned stage=0;stage<4;stage++)for(unsigned part=0;part<3;part++){
        reset(mode!=0);pattern(in,33,12);uint64_t g=99;size_t n=41;fs.fail_at=stage;
        fs.partial=part==0?0:part==1?7:999;
        fs.commit_fail=stage==0;fs.commit_after=part==2;
        assert(gx_save_store(&cur,in,33,&g)==GX_SAVE_UNCERTAIN&&g==99);
        reopen();gx_save_result r=gx_save_load(&cur,out,sizeof out,&n,&g);
        if(r==GX_SAVE_EMPTY){empty++;assert(n==41&&g==99);}
        else if(r==GX_SAVE_CORRUPT){damaged++;assert(n==41&&g==99);unsigned calls=fs.call;assert(gx_save_store(&cur,in,33,&g)==GX_SAVE_CORRUPT&&calls==fs.call);}
        else{assert(r==GX_SAVE_OK&&g==1&&n==33&&!memcmp(out,in,33));newer++;}
        total++;
    }
    printf("first-generation fault cases=%u empty=%u refused damaged=%u recovered new=%u\n",total,empty,damaged,newer);
}
static void bit_corruption(void){
    unsigned count=0;pattern(in,257,8);
    for(unsigned j=0;j<GX_SAVE_HEADER*8;j++){
        fs=baseline[1];fs.durable[1][GX_SAVE_OWNER+j/8]^=(uint8_t)(1U<<(j%8));reopen();assert_value(1,in,257);count++;
    }
    for(unsigned j=0;j<193*8;j++){
        fs=baseline[1];fs.durable[1][GX_SAVE_DATA+j/8]^=(uint8_t)(1U<<(j%8));reopen();assert_value(1,in,257);count++;
    }
    for(unsigned j=0;j<GX_SAVE_OWNER*8;j++){
        fs=baseline[1];fs.durable[1][j/8]^=(uint8_t)(1U<<(j%8));reopen();uint64_t g=99;size_t n=41;
        assert(gx_save_load(&cur,out,sizeof out,&n,&g)==GX_SAVE_CORRUPT&&g==99&&n==41);
        assert(gx_save_store(&cur,in,257,&g)==GX_SAVE_CORRUPT&&fs.call==0);count++;
    }
    printf("single-bit corruption controls=%u\n",count);
}
static void mixed(void){
    unsigned count=0;uint64_t g;
    for(unsigned mode=0;mode<2;mode++){
        reset(mode!=0);
        for(unsigned i=0;i<2048;i++){
            size_t n=rand32()%4097;pattern(in,n,rand32());g=0;
            assert(gx_save_store(&cur,in,n,&g)==GX_SAVE_OK&&g==i+1);
            if((i&7)==0)reopen();
            assert_value(g,in,n);count++;
        }
    }
    printf("mixed stores/reopens=%u\n",count);
}
int main(void){fixed();faults();corruption();format_failures();first_generation();bit_corruption();mixed();puts("PASS own save state machine");return 0;}
