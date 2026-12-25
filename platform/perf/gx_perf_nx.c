#include "gx_perf_nx.h"
#include <switch.h>
#include <stdatomic.h>
static uint64_t tick(void){
    atomic_signal_fence(memory_order_seq_cst);
    uint64_t t=armGetSystemTick();
    atomic_signal_fence(memory_order_seq_cst);
    return t;
}
static gx_perf_memory self_memory(void){
    gx_perf_memory m={0};u64 total=0,used=0;
    /* Exactly two documented self-only queries, subid 0; never another handle. */
    Result a=svcGetInfo(&total,InfoType_TotalMemorySize,CUR_PROCESS_HANDLE,0);
    Result b=svcGetInfo(&used,InfoType_UsedMemorySize,CUR_PROCESS_HANDLE,0);
    if(R_SUCCEEDED(a)&&R_SUCCEEDED(b)&&total&&used<=total){m.known=true;m.total=total;m.used=used;}
    return m;
}
bool gx_perf_nx_init(gx_perf_nx *s){return s&&gx_perf_init(&s->core,armGetSystemTickFreq());}
gx_perf_result gx_perf_nx_begin(gx_perf_nx *s,uint64_t f,bool active){
    if(!s)return GX_PERF_REJECT;
    uint64_t hz=armGetSystemTickFreq(),t=tick();return gx_perf_begin(&s->core,f,t,hz,active);
}
gx_perf_result gx_perf_nx_phase_begin(gx_perf_nx *s,uint64_t f,gx_perf_phase p){if(!s)return GX_PERF_REJECT;uint64_t hz=armGetSystemTickFreq(),t=tick();return gx_perf_phase_begin(&s->core,f,p,t,hz);}
gx_perf_result gx_perf_nx_phase_end(gx_perf_nx *s,uint64_t f,gx_perf_phase p){if(!s)return GX_PERF_REJECT;uint64_t hz=armGetSystemTickFreq(),t=tick();return gx_perf_phase_end(&s->core,f,p,t,hz);}
gx_perf_result gx_perf_nx_end(gx_perf_nx *s,uint64_t f,bool memory){
    if(!s||!gx_perf_can_end(&s->core,f))return GX_PERF_REJECT;
    uint64_t hz=armGetSystemTickFreq(),t=tick(); /* Span ends before the two non-atomic memory queries. */
    gx_perf_memory m={0};if(memory&&hz==s->core.frequency)m=self_memory();
    return gx_perf_end(&s->core,f,t,hz,m);
}
gx_perf_result gx_perf_nx_cancel(gx_perf_nx *s){return s?gx_perf_cancel(&s->core):GX_PERF_REJECT;}
bool gx_perf_nx_read(const gx_perf_nx *s,uint32_t i,gx_perf_sample *out){return s&&gx_perf_read(&s->core,i,out);}
bool gx_perf_nx_stats(const gx_perf_nx *s,gx_perf_summary *out){return s&&gx_perf_stats(&s->core,out);}
