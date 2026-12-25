#include "gx_perf_nx.h"
/* Static link entry only, default inert and never executed. No output/storage. */
static volatile bool link_only_enable;
static gx_perf_nx state;
int main(void){
    if(!link_only_enable)return 0;
    uint64_t ns=0;if(!gx_perf_ticks_ns(1,1,&ns)||ns!=UINT64_C(1000000000)||!gx_perf_nx_init(&state))return 1;
    if(gx_perf_nx_begin(&state,0,true)!=GX_PERF_REBASED)return 2;
    (void)gx_perf_nx_phase_begin(&state,0,GX_PERF_OTHER);
    (void)gx_perf_nx_phase_end(&state,0,GX_PERF_OTHER);
    (void)gx_perf_nx_end(&state,0,true);
    gx_perf_sample sample;gx_perf_summary summary;
    (void)gx_perf_nx_read(&state,0,&sample);(void)gx_perf_nx_stats(&state,&summary);
    (void)gx_perf_nx_cancel(&state);return 0;
}
