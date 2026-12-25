#include "gx_budget.h"

#define GX_MAGIC UINT64_C(0x4758425544474554)
static int add_u64(uint64_t a, uint64_t b, uint64_t *r) {
    if (b > UINT64_MAX-a) return 0;
    *r = a+b; return 1;
}
static int mul_u64(uint64_t a, uint64_t b, uint64_t *r) {
    if (a && b > UINT64_MAX/a) return 0;
    *r = a*b; return 1;
}
static int good_align(uint32_t a) {
    return a && a<=GX_BUDGET_ALIGN && !(a&(a-1u));
}
static int align_u64(uint64_t a, uint32_t q, uint64_t *r) {
    uint64_t mask=(uint64_t)q-1u;
    /* Don't refuse an already aligned value near UINT64_MAX. */
    uint64_t rem=a&mask;
    return add_u64(a, rem ? (uint64_t)q-rem : 0u, r);
}
static uint32_t ceil_div_u32(uint32_t x, uint32_t d) {
    return x/d + (x%d!=0);
}
/* Synthetic formats: block dimensions, bytes/block, target-compatible. */
static int format(uint32_t f, uint32_t *bw, uint32_t *bh, uint32_t *b, int *rt) {
    *bw=*bh=1; *rt=1;
    switch(f) {
    case GX_RGBA8: case GX_BGRA8: case GX_D24S8: case GX_D32F: *b=4; return 1;
    case GX_RGBA16F: *b=8; return 1;
    case GX_D16: *b=2; return 1;
    case GX_R8: *b=1; return 1;
    case GX_BLOCK4_8: *bw=*bh=4; *b=8; *rt=0; return 1;
    case GX_BLOCK4_16: *bw=*bh=4; *b=16; *rt=0; return 1;
    default: return 0;
    }
}
GxResult gx_budget_layout(const GxRequest *q, GxLayout *out) {
    GxLayout r={0};
    uint64_t total=0, data=0;
    if (!q || !out || !good_align(q->row_align) ||
        !good_align(q->sub_align) || !good_align(q->alloc_align) ||
        q->row_align>q->sub_align || q->sub_align>q->alloc_align) return GX_INVALID;
    if (q->kind==GX_VERTEX || q->kind==GX_INDEX) {
        if (q->format || q->width || q->height || q->layers || q->mips || q->samples ||
            q->row_align!=1 || q->sub_align!=1 || !q->element_count ||
            !q->stride || q->stride>GX_BUDGET_STRIDE ||
            (q->kind==GX_INDEX && q->stride!=2 && q->stride!=4)) return GX_INVALID;
        if (!mul_u64(q->element_count,q->stride,&r.payload) ||
            !align_u64(r.payload,q->alloc_align,&r.charged)) return GX_OVERFLOW;
        *out=r; return GX_OK;
    }
    if (q->kind!=GX_TEXTURE && q->kind!=GX_TARGET) return GX_INVALID;
    uint32_t bw,bh,b; int target;
    if (!format(q->format,&bw,&bh,&b,&target) || q->element_count || q->stride ||
        !q->width || !q->height || q->width>GX_BUDGET_DIM || q->height>GX_BUDGET_DIM ||
        !q->layers || q->layers>GX_BUDGET_LAYERS || !q->mips || q->mips>GX_BUDGET_MIPS)
        return GX_INVALID;
    if (q->kind==GX_TEXTURE) {
        if (q->samples!=1) return GX_INVALID;
    } else {
        if (!target || q->mips!=1 ||
            (q->samples!=1 && q->samples!=2 && q->samples!=4 && q->samples!=8)) return GX_INVALID;
    }
    uint32_t dim=q->width>q->height?q->width:q->height, maxm=1;
    while (dim>1) { dim>>=1; ++maxm; }
    if (q->mips>maxm) return GX_INVALID;
    r.mip_count=q->mips;
    uint32_t w=q->width,h=q->height;
    for (uint32_t m=0;m<q->mips;++m) {
        GxMip *p=&r.mip[m];
        uint64_t row_raw, layer_raw, level_raw, scratch;
        p->width=w; p->height=h;
        p->blocks_x=ceil_div_u32(w,bw); p->blocks_y=ceil_div_u32(h,bh);
        if (!mul_u64(p->blocks_x,b,&row_raw) ||
            !mul_u64(row_raw,q->samples,&p->row_bytes) ||
            !align_u64(p->row_bytes,q->row_align,&p->row_pitch) ||
            !mul_u64(p->row_pitch,p->blocks_y,&layer_raw) ||
            !align_u64(layer_raw,q->sub_align,&p->layer_pitch) ||
            !mul_u64(p->layer_pitch,q->layers,&p->bytes) ||
            !align_u64(total,q->sub_align,&p->offset) ||
            !add_u64(p->offset,p->bytes,&total) ||
            !mul_u64(p->row_bytes,p->blocks_y,&scratch) ||
            !mul_u64(scratch,q->layers,&level_raw) ||
            !add_u64(data,level_raw,&data)) return GX_OVERFLOW;
        w=w>1?w>>1:1; h=h>1?h>>1:1;
    }
    r.payload=data;
    if (!align_u64(total,q->alloc_align,&r.charged)) return GX_OVERFLOW;
    *out=r; return GX_OK;
}
GxResult gx_budget_init(GxLedger *l, uint64_t cap) {
    if (!l || !cap) return GX_INVALID;
    l->magic=GX_MAGIC; l->budget=cap; l->used=l->peak=l->last_ticket=0;
    for (size_t i=0;i<GX_BUDGET_SLOTS;++i) {
        l->slots[i].ticket=0; l->slots[i].bytes=0; l->slots[i].state=GX_FREE;
    }
    return GX_OK;
}
GxResult gx_budget_validate(const GxLedger *l) {
    if (!l) return GX_INVALID;
    if (l->magic!=GX_MAGIC || !l->budget || l->used>l->peak || l->peak>l->budget)
        return GX_BAD_STATE;
    uint64_t sum=0;
    for (size_t i=0;i<GX_BUDGET_SLOTS;++i) {
        const GxSlot *s=&l->slots[i];
        if (s->state==GX_FREE) {
            if (s->ticket || s->bytes) return GX_BAD_STATE;
            continue;
        }
        if (s->state<GX_STAGED || s->state>GX_RETIRED || !s->ticket ||
            s->ticket>l->last_ticket || !s->bytes || !add_u64(sum,s->bytes,&sum) ||
            sum>l->budget) return GX_BAD_STATE;
        for (size_t j=0;j<i;++j)
            if (l->slots[j].ticket==s->ticket) return GX_BAD_STATE;
    }
    return sum==l->used?GX_OK:GX_BAD_STATE;
}
GxResult gx_budget_reserve(GxLedger *l,const GxRequest *q,size_t count,uint64_t *tickets) {
    if (!q || !tickets || !count || count>GX_BUDGET_BATCH) return GX_INVALID;
    GxResult result=gx_budget_validate(l); if (result) return result;
    size_t chosen[GX_BUDGET_BATCH], n=0;
    uint64_t charges[GX_BUDGET_BATCH], sum=l->used;
    if ((uint64_t)count>UINT64_MAX-l->last_ticket) return GX_CAPACITY;
    for(size_t i=0;i<GX_BUDGET_SLOTS && n<count;++i)
        if(l->slots[i].state==GX_FREE) chosen[n++]=i;
    if(n!=count) return GX_CAPACITY;
    for(size_t i=0;i<count;++i) {
        GxLayout layout;
        result=gx_budget_layout(&q[i],&layout); if(result) return result;
        charges[i]=layout.charged;
        /* Bound by remaining budget before sum; overflow is a limit refusal. */
        if(charges[i]>l->budget-sum) return GX_LIMIT;
        sum+=charges[i];
    }
    /* No branch that can fail beyond here. All writes are exclusive logical state. */
    for(size_t i=0;i<count;++i) {
        GxSlot *s=&l->slots[chosen[i]];
        s->ticket=l->last_ticket+(uint64_t)i+1u;
        s->bytes=charges[i]; s->state=GX_STAGED;
        tickets[i]=s->ticket;
    }
    l->last_ticket+=(uint64_t)count; l->used=sum;
    if(sum>l->peak) l->peak=sum;
    return GX_OK;
}
GxResult gx_budget_transition(GxLedger *l,uint64_t ticket,uint32_t action) {
    if (!ticket || action<GX_COMMIT || action>GX_RECLAIM) return GX_INVALID;
    GxResult result=gx_budget_validate(l); if(result) return result;
    for(size_t i=0;i<GX_BUDGET_SLOTS;++i) {
        GxSlot *s=&l->slots[i];
        if(s->ticket!=ticket) continue;
        if(action==GX_COMMIT && s->state==GX_STAGED) {s->state=GX_LIVE; return GX_OK;}
        if(action==GX_RETIRE && s->state==GX_LIVE) {s->state=GX_RETIRED; return GX_OK;}
        if((action==GX_CANCEL && s->state==GX_STAGED) ||
           (action==GX_RECLAIM && s->state==GX_RETIRED)) {
            l->used-=s->bytes; s->ticket=0; s->bytes=0; s->state=GX_FREE;
            return GX_OK;
        }
        return GX_BAD_STATE;
    }
    return GX_STALE;
}
GxResult gx_budget_lookup(const GxLedger *l,uint64_t ticket,GxSlot *out) {
    if(!ticket || !out) return GX_INVALID;
    GxResult result=gx_budget_validate(l); if(result) return result;
    for(size_t i=0;i<GX_BUDGET_SLOTS;++i)
        if(l->slots[i].ticket==ticket) {*out=l->slots[i]; return GX_OK;}
    return GX_STALE;
}

