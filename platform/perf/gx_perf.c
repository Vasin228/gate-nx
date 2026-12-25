#include "gx_perf.h"
#include <string.h>
#define NS UINT64_C(1000000000)
_Static_assert((uint64_t)GX_PERF_RING*GX_PERF_MAX_SECONDS*NS<UINT64_MAX,"summary sum");
static bool freq_ok(uint64_t f){return f&&f<=GX_PERF_MAX_FREQ;}
static bool valid(const gx_perf *s){return s&&s->self==s;}
static bool out_ok(const gx_perf *s,const void *o,size_t n,size_t align){
    uintptr_t a=(uintptr_t)s,b=(uintptr_t)o;
    return o&&b%align==0&&a<=UINTPTR_MAX-sizeof *s&&b<=UINTPTR_MAX-n&&(a+sizeof *s<=b||b+n<=a);
}
static void inc(uint64_t *v){if(*v!=UINT64_MAX)(*v)++;}
bool gx_perf_ticks_ns(uint64_t f,uint64_t d,uint64_t *out){
    if(!out||(uintptr_t)out%_Alignof(uint64_t)||!freq_ok(f)||d>f*GX_PERF_MAX_SECONDS)return false;
    /* d/f<=5, d%f<f<=1e9 => remainder*1e9 <1e18, no overflow. */
    *out=(d/f)*NS+((d%f)*NS)/f;return true;
}
bool gx_perf_init(gx_perf *s,uint64_t f){
    if(!s||s->self||!freq_ok(f))return false;
    memset(s,0,sizeof *s);s->self=s;s->frequency=f;s->active_phase=-1;s->need_rebase=true;return true;
}
static void stream_break(gx_perf *s){
    if(s->open){inc(&s->dropped);s->open=false;s->active_phase=-1;}
    if(!s->need_rebase){inc(&s->discontinuities);s->need_rebase=true;}
    s->have_tick=false;
}
static gx_perf_result clock_fault(gx_perf *s){inc(&s->bad_clock);stream_break(s);return GX_PERF_DISCONTINUITY;}
gx_perf_result gx_perf_begin(gx_perf *s,uint64_t frame,uint64_t now,uint64_t f,bool active){
    if(!valid(s)||(s->have_frame&&frame<=s->last_frame))return GX_PERF_REJECT;
    if(s->open||(s->have_frame&&frame-s->last_frame!=1))stream_break(s);
    s->last_frame=frame;s->have_frame=true;
    if(!active){stream_break(s);return GX_PERF_INACTIVE;}
    if(!freq_ok(f)||f!=s->frequency){inc(&s->unknown_frequency);stream_break(s);return GX_PERF_DISCONTINUITY;}
    if(s->have_tick&&(now<s->last_tick||now-s->last_tick>f*GX_PERF_MAX_SECONDS)){inc(&s->bad_clock);stream_break(s);}
    bool rebase=s->need_rebase;
    if(rebase){
        if(s->segment==UINT64_MAX){stream_break(s);return GX_PERF_DISCONTINUITY;}
        s->segment++;s->need_rebase=false;
    }
    s->rebase_before=rebase;s->start_tick=now;s->last_tick=now;s->have_tick=true;s->open=true;s->active_phase=-1;s->phase_mask=0;
    memset(s->phase_ticks,0,sizeof s->phase_ticks);return rebase?GX_PERF_REBASED:GX_PERF_OK;
}
static bool frame_ok(const gx_perf *s,uint64_t f){return valid(s)&&s->open&&s->last_frame==f;}
static bool same_frequency(gx_perf *s,uint64_t f){
    if(!freq_ok(f)||f!=s->frequency){inc(&s->unknown_frequency);stream_break(s);return false;}
    return true;
}
static bool sample_tick(gx_perf *s,uint64_t tick){
    if(tick<s->last_tick||tick<s->start_tick||tick-s->start_tick>s->frequency*GX_PERF_MAX_SECONDS)return false;
    s->last_tick=tick;return true;
}
gx_perf_result gx_perf_phase_begin(gx_perf *s,uint64_t frame,gx_perf_phase phase,uint64_t tick,uint64_t hz){
    if(!frame_ok(s,frame)||(unsigned)phase>=GX_PERF_PHASES||s->active_phase!=-1||(s->phase_mask&(UINT32_C(1)<<(unsigned)phase)))return GX_PERF_REJECT;
    if(!same_frequency(s,hz))return GX_PERF_DISCONTINUITY;
    if(!sample_tick(s,tick))return clock_fault(s);
    s->active_phase=(int)phase;s->phase_start=tick;return GX_PERF_OK;
}
gx_perf_result gx_perf_phase_end(gx_perf *s,uint64_t frame,gx_perf_phase phase,uint64_t tick,uint64_t hz){
    if(!frame_ok(s,frame)||(unsigned)phase>=GX_PERF_PHASES||s->active_phase!=(int)phase)return GX_PERF_REJECT;
    if(!same_frequency(s,hz))return GX_PERF_DISCONTINUITY;
    if(!sample_tick(s,tick))return clock_fault(s);
    s->phase_ticks[phase]=tick-s->phase_start;s->phase_mask|=UINT32_C(1)<<(unsigned)phase;s->active_phase=-1;return GX_PERF_OK;
}
bool gx_perf_can_end(const gx_perf *s,uint64_t frame){return frame_ok(s,frame)&&s->active_phase==-1;}
gx_perf_result gx_perf_end(gx_perf *s,uint64_t frame,uint64_t tick,uint64_t hz,gx_perf_memory m){
    if(!gx_perf_can_end(s,frame))return GX_PERF_REJECT;
    if(!same_frequency(s,hz))return GX_PERF_DISCONTINUITY;
    if(!sample_tick(s,tick))return clock_fault(s);
    gx_perf_sample q={0};q.frame=frame;q.segment=s->segment;q.rebase_before=s->rebase_before;q.span_ticks=tick-s->start_tick;q.phase_mask=s->phase_mask;
    if(!gx_perf_ticks_ns(s->frequency,q.span_ticks,&q.elapsed_ns))return clock_fault(s);
    uint64_t sum=0;
    for(unsigned i=0;i<GX_PERF_PHASES;i++)if(q.phase_mask&(UINT32_C(1)<<i)){
        if(!gx_perf_ticks_ns(s->frequency,s->phase_ticks[i],&q.phase_ns[i]))return clock_fault(s);
        sum+=q.phase_ns[i];
    }
    if(sum>q.elapsed_ns)return clock_fault(s);
    /* 30 Hz budget is 1/30 s; compare exact ticks, not rounded ns/FPS. */
    q.over_30hz_budget=q.span_ticks*30U>s->frequency;
    if(m.known&&m.total&&m.used<=m.total){q.memory.known=true;q.memory.total=m.total;q.memory.used=m.used;}
    s->ring[s->head]=q;s->head=(s->head+1)%GX_PERF_RING;
    if(s->count<GX_PERF_RING)s->count++;else inc(&s->overwritten);
    inc(&s->completed);s->open=false;return GX_PERF_COMPLETE;
}
gx_perf_result gx_perf_cancel(gx_perf *s){if(!valid(s))return GX_PERF_REJECT;stream_break(s);return GX_PERF_INACTIVE;}
bool gx_perf_read(const gx_perf *s,uint32_t index,gx_perf_sample *out){
    if(!valid(s)||index>=s->count||!out_ok(s,out,sizeof *out,_Alignof(gx_perf_sample)))return false;
    *out=s->ring[(s->head+GX_PERF_RING-s->count+index)%GX_PERF_RING];return true;
}
bool gx_perf_stats(const gx_perf *s,gx_perf_summary *out){
    if(!valid(s)||!out_ok(s,out,sizeof *out,_Alignof(gx_perf_summary)))return false;
    gx_perf_summary q={0};q.count=s->count;q.completed=s->completed;q.overwritten=s->overwritten;q.dropped=s->dropped;
    q.discontinuities=s->discontinuities;q.bad_clock=s->bad_clock;q.unknown_frequency=s->unknown_frequency;
    uint64_t total=0;
    for(unsigned i=0;i<s->count;i++){
        const gx_perf_sample *r=&s->ring[(s->head+GX_PERF_RING-s->count+i)%GX_PERF_RING];
        uint64_t ns=r->elapsed_ns;if(!i||ns<q.min_ns)q.min_ns=ns;if(!i||ns>q.max_ns)q.max_ns=ns;total+=ns;
        q.over_budget+=r->over_30hz_budget;q.memory_known+=r->memory.known;
    }
    q.have_spans=q.count!=0;if(q.count)q.mean_ns=total/q.count;*out=q;return true;
}
