#include "gx_save.h"
#include <string.h>
_Static_assert(GX_SAVE_DATA==GX_SAVE_OWNER+GX_SAVE_HEADER,"geometry");
static const uint8_t owner_magic[8]={'G','X','O','W','N','0','0','1'};
static const uint8_t gen_magic[8]={'G','X','G','E','N','0','0','1'};
static void u32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
static void u64(uint8_t *p,uint64_t v){for(unsigned i=0;i<8;i++)p[i]=(uint8_t)(v>>(i*8));}
static uint32_t r32(const uint8_t *p){uint32_t v=0;for(unsigned i=0;i<4;i++)v|=(uint32_t)p[i]<<(i*8);return v;}
static uint64_t r64(const uint8_t *p){uint64_t v=0;for(unsigned i=0;i<8;i++)v|=(uint64_t)p[i]<<(i*8);return v;}
uint32_t gx_save_crc32(const void *data,size_t length){
    const uint8_t *p=data;uint32_t c=UINT32_MAX;
    for(size_t i=0;i<length;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(UINT32_C(0xedb88320)&(0U-(c&1U)));}
    return c^UINT32_MAX;
}
static bool nonzero(const uint8_t *p,size_t n){uint8_t v=0;for(size_t i=0;i<n;i++)v|=p[i];return v!=0;}
static bool valid(const gx_save *s){return s&&s->self==s;}
static bool range(const void *p,size_t n){return n==0||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    if(!range(a,na)||!range(b,nb))return false;
    return na==0||nb==0||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a;
}
static bool safe(const gx_save *s,const void *p,size_t n){return separate(s,sizeof *s,p,n);}
bool gx_save_init(gx_save *s,gx_save_provider ops,void *ctx,const uint8_t id[16],bool fresh){
    if(!s||s->self||!id||!safe(s,id,16)||!nonzero(id,16)||!ops.read||!ops.write_sync||!ops.commit)return false;
    memset(s,0,sizeof *s);s->self=s;s->ops=ops;s->ctx=ctx;memcpy(s->domain,id,16);s->fresh=fresh;s->formatted=!fresh;return true;
}
static void owner(const gx_save *s,unsigned slot,uint8_t p[GX_SAVE_OWNER]){
    memset(p,0,GX_SAVE_OWNER);memcpy(p,owner_magic,8);u32(p+8,1);u32(p+12,slot);memcpy(p+16,s->domain,16);
    u32(p+32,GX_SAVE_EXTENT);u32(p+36,GX_SAVE_MAX);u32(p+60,gx_save_crc32(p,60));
}
static void make_header(unsigned slot,uint64_t gen,uint32_t length,uint32_t crc,uint8_t p[GX_SAVE_HEADER]){
    memset(p,0,GX_SAVE_HEADER);memcpy(p,gen_magic,8);u32(p+8,1);u32(p+12,slot);
    u64(p+16,gen);u32(p+24,length);u32(p+28,crc);u32(p+60,gx_save_crc32(p,60));
}
static gx_save_result uncertain(gx_save *s){s->quarantined=true;s->fresh=false;return GX_SAVE_UNCERTAIN;}
gx_save_result gx_save_format_fresh(gx_save *s){
    if(!valid(s))return GX_SAVE_REJECT;
    if(s->quarantined)return GX_SAVE_QUARANTINED;
    if(!s->fresh||s->formatted)return GX_SAVE_REJECT;
    uint8_t prefix[GX_SAVE_DATA]={0};
    for(unsigned i=0;i<GX_SAVE_SLOTS;i++){
        owner(s,i,prefix);if(!s->ops.write_sync(s->ctx,i,0,prefix,sizeof prefix))return uncertain(s);
    }
    if(!s->ops.commit(s->ctx))return uncertain(s);
    s->fresh=false;s->formatted=true;return GX_SAVE_OK;
}
typedef enum { SLOT_EMPTY,SLOT_VALID,SLOT_BAD,SLOT_OWNER,SLOT_IO } slot_kind;
typedef struct {slot_kind kind;uint64_t gen;uint32_t len,crc;} info;
static info scan_slot(gx_save *s,unsigned i){
    info r={SLOT_IO,0,0,0};uint8_t p[GX_SAVE_DATA],expected[GX_SAVE_OWNER];
    if(!s->ops.read(s->ctx,i,0,p,sizeof p))return r;
    owner(s,i,expected);if(memcmp(expected,p,GX_SAVE_OWNER)){r.kind=SLOT_OWNER;return r;}
    uint8_t *g=p+GX_SAVE_OWNER;
    if(!nonzero(g,GX_SAVE_HEADER)){r.kind=SLOT_EMPTY;return r;}
    r.kind=SLOT_BAD;
    /* Known generation magic with unknown version is a format refusal, not
       a reclaimable damaged v1 generation. */
    if(!memcmp(g,gen_magic,8)&&r32(g+8)!=1&&r32(g+60)==gx_save_crc32(g,60)){r.kind=SLOT_OWNER;return r;}
    r.gen=r64(g+16);r.len=r32(g+24);r.crc=r32(g+28);
    if(!r.gen||r.len>GX_SAVE_MAX||((r.gen-1)&1U)!=i)return r;
    make_header(i,r.gen,r.len,r.crc,expected);
    if(memcmp(expected,g,GX_SAVE_HEADER))return r;
    if(r.len&&!s->ops.read(s->ctx,i,GX_SAVE_DATA,s->scratch,r.len)){r.kind=SLOT_IO;return r;}
    if(gx_save_crc32(s->scratch,r.len)!=r.crc)return r;
    r.kind=SLOT_VALID;return r;
}
/* Returns selected exact newest valid candidate; bad peer is recoverable only
   with verified immutable owner prefix and at least one valid generation. */
static gx_save_result choose(gx_save *s,info r[2],unsigned *slot){
    r[0]=scan_slot(s,0);r[1]=scan_slot(s,1);
    if(r[0].kind==SLOT_IO||r[1].kind==SLOT_IO)return GX_SAVE_IO;
    if(r[0].kind==SLOT_OWNER||r[1].kind==SLOT_OWNER)return GX_SAVE_CORRUPT;
    bool a=r[0].kind==SLOT_VALID,b=r[1].kind==SLOT_VALID;
    if(!a&&!b)return r[0].kind==SLOT_EMPTY&&r[1].kind==SLOT_EMPTY?GX_SAVE_EMPTY:GX_SAVE_CORRUPT;
    if(a&&b){
        *slot=r[0].gen>r[1].gen?0U:1U;unsigned other=1U-*slot;
        return r[*slot].gen>r[other].gen&&r[*slot].gen-r[other].gen==1?GX_SAVE_OK:GX_SAVE_CORRUPT;
    }
    *slot=a?0U:1U;
    /* Empty peer after invalidation can be a crash at any generation. */
    return r[1U-*slot].kind==SLOT_BAD||r[*slot].gen>1?GX_SAVE_RECOVERED:GX_SAVE_OK;
}
static gx_save_result guard(gx_save *s){
    if(!valid(s))return GX_SAVE_REJECT;
    if(s->quarantined)return GX_SAVE_QUARANTINED;
    return s->formatted?GX_SAVE_OK:GX_SAVE_REJECT;
}
gx_save_result gx_save_load(gx_save *s,void *dst,size_t cap,size_t *length,uint64_t *gen){
    gx_save_result q=guard(s);if(q!=GX_SAVE_OK)return q;
    if(cap>GX_SAVE_MAX||!length||!gen||!safe(s,dst,cap)||!safe(s,length,sizeof *length)||!safe(s,gen,sizeof *gen)||
       !separate(dst,cap,length,sizeof *length)||!separate(dst,cap,gen,sizeof *gen)||!separate(length,sizeof *length,gen,sizeof *gen))return GX_SAVE_REJECT;
    info r[2];unsigned slot=0;q=choose(s,r,&slot);
    if(q!=GX_SAVE_OK&&q!=GX_SAVE_RECOVERED)return q;
    info before=r[slot];if(before.len>cap)return GX_SAVE_CAPACITY;
    info again=scan_slot(s,slot);
    if(again.kind==SLOT_IO)return GX_SAVE_IO;
    if(again.kind!=SLOT_VALID||again.gen!=before.gen||again.len!=before.len||again.crc!=before.crc)return GX_SAVE_CORRUPT;
    if(again.len)memcpy(dst,s->scratch,again.len);
    *length=again.len;*gen=again.gen;return q;
}
gx_save_result gx_save_store(gx_save *s,const void *src,size_t length,uint64_t *gen){
    gx_save_result q=guard(s);if(q!=GX_SAVE_OK)return q;
    if(length>GX_SAVE_MAX||!gen||!safe(s,src,length)||!safe(s,gen,sizeof *gen)||!separate(src,length,gen,sizeof *gen))return GX_SAVE_REJECT;
    if(length)memcpy(s->stage,src,length);
    info r[2];unsigned slot=0;q=choose(s,r,&slot);
    uint64_t next=1;
    if(q==GX_SAVE_OK||q==GX_SAVE_RECOVERED){if(r[slot].gen==UINT64_MAX)return GX_SAVE_EXHAUSTED;next=r[slot].gen+1;slot=1U-slot;}
    else if(q!=GX_SAVE_EMPTY)return q;
    uint8_t header[GX_SAVE_HEADER]={0};
    /* No writes ever to the selected current generation or immutable prefix. */
    if(!s->ops.write_sync(s->ctx,slot,GX_SAVE_OWNER,header,sizeof header))return uncertain(s);
    if(length&&!s->ops.write_sync(s->ctx,slot,GX_SAVE_DATA,s->stage,length))return uncertain(s);
    make_header(slot,next,(uint32_t)length,gx_save_crc32(s->stage,length),header);
    if(!s->ops.write_sync(s->ctx,slot,GX_SAVE_OWNER,header,sizeof header))return uncertain(s);
    if(!s->ops.commit(s->ctx))return uncertain(s);
    *gen=next;return GX_SAVE_OK;
}
