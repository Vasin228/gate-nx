#include "gx_parts.h"
#include <string.h>
static bool valid(const gx_parts *s){return s&&s->self==s;}
static bool range(const void *p,size_t n){return !n||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    return range(a,na)&&range(b,nb)&&(!na||!nb||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a);
}
static bool outside(const gx_parts *s,const void *p,size_t n){return separate(s,sizeof *s,p,n);}
static bool lower_alnum(unsigned char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9');}
bool gx_parts_name_ok(const char *p,size_t n){
    if(!p||!n||n>GX_PART_NAME_MAX||!range(p,n))return false;
    bool first=true;
    for(size_t i=0;i<n;i++){
        unsigned char c=(unsigned char)p[i];
        if(first){if(!lower_alnum(c))return false;first=false;}
        else if(c=='/'){if(p[i-1]=='.')return false;first=true;}
        else if(!lower_alnum(c)&&c!='_'&&c!='-'&&c!='.')return false;
    }
    return !first&&p[n-1]!='.';
}
void gx_part_cancel_init(gx_part_cancel *c){if(c)atomic_init(&c->requested,false);}
void gx_part_cancel_request(gx_part_cancel *c){if(c)atomic_store_explicit(&c->requested,true,memory_order_release);}
static bool cancelled(const gx_part_cancel *c){return c&&atomic_load_explicit(&c->requested,memory_order_acquire);}
bool gx_parts_init(gx_parts *s,gx_part_provider ops,void *ctx,uint64_t domain,const gx_part_spec *p,unsigned n){
    if(!s||s->self||!domain||!p||!n||n>GX_PARTS_MAX||(uintptr_t)p%_Alignof(gx_part_spec)||
       !outside(s,p,n*sizeof *p)||!ops.open||!ops.size||!ops.read||!ops.close)return false;
    uint64_t total=0;
    for(unsigned i=0;i<n;i++){
        if(!outside(s,p[i].name,p[i].name_bytes)||!gx_parts_name_ok(p[i].name,p[i].name_bytes)||
           p[i].length>INT64_MAX||UINT64_MAX-total<p[i].length)return false;
        for(unsigned j=0;j<i;j++)if(p[i].name_bytes==p[j].name_bytes&&!memcmp(p[i].name,p[j].name,p[i].name_bytes))return false;
        total+=p[i].length;
    }
    memset(s,0,sizeof *s);s->self=s;s->ops=ops;s->ctx=ctx;s->domain=domain;s->total=total;s->count=n;
    for(unsigned i=0;i<n;i++){memcpy(s->name[i],p[i].name,p[i].name_bytes);s->length[i]=p[i].length;}
    return true;
}
static gx_part_result ready(const gx_parts *s){
    if(!valid(s))return GX_PART_REJECT;
    if(s->busy)return GX_PART_BUSY;
    if(s->stopped)return GX_PART_STOPPED;
    return GX_PART_OK;
}
static bool match(const gx_parts *s,gx_part_handle h){return h.domain==s->domain&&h.serial&&h.slot<GX_PART_HANDLES&&s->lease[h.slot].live&&s->lease[h.slot].serial==h.serial;}
static void drop(gx_parts *s,unsigned slot){
    gx_part_lease *l=&s->lease[slot];
    while(l->opened){unsigned i=--l->opened;s->ops.close(s->ctx,slot,i);}
    l->live=false;l->serial=0;
}
gx_part_result gx_parts_open(gx_parts *s,gx_part_handle *out){
    gx_part_result r=ready(s);if(r!=GX_PART_OK)return r;
    if(!out||(uintptr_t)out%_Alignof(gx_part_handle)||!outside(s,out,sizeof *out))return GX_PART_REJECT;
    unsigned slot=GX_PART_HANDLES;
    for(unsigned i=0;i<GX_PART_HANDLES;i++)if(!s->lease[i].live){slot=i;break;}
    if(slot==GX_PART_HANDLES||s->next_serial==UINT64_MAX)return GX_PART_CAPACITY;
    s->busy=true;gx_part_lease *l=&s->lease[slot];
    for(unsigned i=0;i<s->count;i++){
        if(!s->ops.open(s->ctx,slot,i,s->name[i])){r=GX_PART_IO;goto fail;}
        l->opened++;uint64_t size=0;
        if(!s->ops.size(s->ctx,slot,i,&size)){r=GX_PART_IO;goto fail;}
        if(size!=s->length[i]){r=GX_PART_MISMATCH;goto fail;}
    }
    l->live=true;l->serial=++s->next_serial;*out=(gx_part_handle){s->domain,l->serial,slot};s->busy=false;return GX_PART_OK;
fail:
    drop(s,slot);s->busy=false;return r;
}
gx_part_result gx_parts_size(gx_parts *s,gx_part_handle h,uint64_t *out){
    gx_part_result r=ready(s);if(r!=GX_PART_OK)return r;
    if(!match(s,h))return GX_PART_STALE;
    if(!out||(uintptr_t)out%_Alignof(uint64_t)||!outside(s,out,sizeof *out))return GX_PART_REJECT;
    *out=s->total;return GX_PART_OK;
}
gx_part_result gx_parts_read(gx_parts *s,gx_part_handle h,uint64_t off,void *dst,size_t bytes,size_t *got,const gx_part_cancel *cancel){
    gx_part_result r=ready(s);if(r!=GX_PART_OK)return r;
    if(!match(s,h))return GX_PART_STALE;
    if(bytes>GX_PART_READ_MAX||!got||(uintptr_t)got%_Alignof(size_t)||!outside(s,dst,bytes)||!outside(s,got,sizeof *got)||
       !separate(dst,bytes,got,sizeof *got)||(cancel&&((uintptr_t)cancel%_Alignof(gx_part_cancel)||!outside(s,cancel,sizeof *cancel)||
       !separate(dst,bytes,cancel,sizeof *cancel)||!separate(got,sizeof *got,cancel,sizeof *cancel))))return GX_PART_REJECT;
    if(off>s->total)return GX_PART_RANGE;
    if(cancelled(cancel))return GX_PART_CANCELLED;
    if(!bytes){*got=0;return GX_PART_OK;}
    uint64_t avail=s->total-off;size_t want=avail<bytes?(size_t)avail:bytes;
    if(!want){*got=0;return GX_PART_EOF;}
    s->busy=true;size_t done=0;uint64_t cursor=off;
    for(unsigned i=0;i<s->count&&done<want;i++){
        uint64_t len=s->length[i];if(cursor>=len){cursor-=len;continue;}
        size_t need=want-done;if(len-cursor<need)need=(size_t)(len-cursor);
        uint64_t actual_len=0;size_t actual=0;
        if(cancelled(cancel)){r=GX_PART_CANCELLED;goto end;}
        bool ok=s->ops.size(s->ctx,h.slot,i,&actual_len);
        if(cancelled(cancel)){r=GX_PART_CANCELLED;goto end;}
        if(!ok){r=GX_PART_IO;goto end;}
        if(actual_len!=len){r=GX_PART_MISMATCH;goto end;}
        ok=s->ops.read(s->ctx,h.slot,i,cursor,s->scratch+done,need,&actual);
        if(cancelled(cancel)){r=GX_PART_CANCELLED;goto end;}
        if(!ok||actual>need){r=GX_PART_IO;goto end;}
        if(actual!=need){r=GX_PART_SHORT;goto end;}
        done+=need;cursor=0;
    }
    if(cancelled(cancel)){r=GX_PART_CANCELLED;goto end;}
    if(done!=want){r=GX_PART_IO;goto end;}
    memcpy(dst,s->scratch,want);*got=want;r=want<bytes?GX_PART_EOF:GX_PART_OK;
end:
    s->busy=false;return r;
}
gx_part_result gx_parts_close(gx_parts *s,gx_part_handle h){
    gx_part_result r=ready(s);if(r!=GX_PART_OK)return r;if(!match(s,h))return GX_PART_STALE;
    s->busy=true;drop(s,h.slot);s->busy=false;return GX_PART_OK;
}
gx_part_result gx_parts_shutdown(gx_parts *s){
    gx_part_result r=ready(s);if(r!=GX_PART_OK)return r;
    for(unsigned i=0;i<GX_PART_HANDLES;i++)if(s->lease[i].live)return GX_PART_BUSY;
    s->stopped=true;return GX_PART_OK;
}
