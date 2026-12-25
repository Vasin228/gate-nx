#include "gx_budget.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint64_t rng=UINT64_C(0xb13756f72616);
static uint64_t rnd(void) { rng^=rng<<13; rng^=rng>>7; rng^=rng<<17; return rng; }
int main(void) {
    unsigned good=0,bad=0,steps=0;
    for(unsigned i=0;i<200000;++i) {
        GxRequest q={0}; GxLayout out,old;
        q.kind=(uint32_t)(rnd()%6); q.format=(uint32_t)(rnd()%12);
        q.width=(uint32_t)(rnd()%16390); q.height=(uint32_t)(rnd()%16390);
        q.layers=(uint32_t)(rnd()%2050); q.mips=(uint32_t)(rnd()%17); q.samples=1u<<(rnd()%5);
        q.row_align=1u<<(rnd()%23); q.sub_align=1u<<(rnd()%23); q.alloc_align=1u<<(rnd()%23);
        if(i%2==0) {
            q.kind=GX_TEXTURE; q.format=1u+(uint32_t)(rnd()%9);
            q.width=1u+(uint32_t)(rnd()%16384);q.height=1u+(uint32_t)(rnd()%16384);
            q.layers=1u+(uint32_t)(rnd()%2048);q.mips=q.samples=1;
            q.row_align=q.sub_align=q.alloc_align=1u<<(rnd()%22);
        }
        if(i%3==0) {
            q=(GxRequest){0};q.kind=GX_VERTEX;q.stride=1u+(uint32_t)(rnd()%4096);
            q.element_count=rnd();q.row_align=q.sub_align=1;q.alloc_align=1u<<(rnd()%22);
        }
        memset(&out,0x83,sizeof out); memcpy(&old,&out,sizeof old);
        GxResult rc=gx_budget_layout(&q,&out);
        if(rc){assert(!memcmp(&out,&old,sizeof out));++bad;}
        else {assert(out.payload && out.charged>=out.payload && !(out.charged%q.alloc_align));++good;}
    }
    for(unsigned run=0;run<32;++run) {
        GxLedger l,old; memset(&l,0x55,sizeof l);
        assert(gx_budget_init(&l,run%2?UINT64_MAX:UINT64_C(4096))==GX_OK);
        for(unsigned j=0;j<8000;++j) {
            memcpy(&old,&l,sizeof l);
            GxResult s;
            if(rnd()%3==0) {
                GxRequest req[16]={0};uint64_t ids[16];uint64_t saved[16];size_t n=1u+rnd()%16;
                for(size_t i=0;i<n;++i){req[i].kind=GX_VERTEX;req[i].stride=1;req[i].element_count=rnd()%512;req[i].row_align=req[i].sub_align=1;req[i].alloc_align=1u<<(rnd()%8);}
                memset(ids,0x4b,sizeof ids);memcpy(saved,ids,sizeof ids);
                s=gx_budget_reserve(&l,req,n,ids);
                if(s) assert(!memcmp(ids,saved,sizeof ids));
                else for(size_t i=0;i<n;++i){GxSlot a;assert(gx_budget_lookup(&l,ids[i],&a)==GX_OK);assert(a.state==GX_STAGED);}
            } else {
                uint64_t t=l.slots[rnd()%64].ticket;uint32_t action=(uint32_t)(rnd()%6);
                if(rnd()%4==0)t=rnd();
                s=gx_budget_transition(&l,t,action);
            }
            if(s)assert(!memcmp(&l,&old,sizeof l));
            assert(gx_budget_validate(&l)==GX_OK);++steps;
        }
    }
    printf("sanitized layout=%u valid=%u refused=%u ledger=%u\n",good+bad,good,bad,steps);
    return 0;
}

