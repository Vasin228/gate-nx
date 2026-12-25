#ifndef GX_PERF_H
#define GX_PERF_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { GX_PERF_RING=256,GX_PERF_MAX_SECONDS=5,GX_PERF_MAX_FREQ=1000000000 };
typedef enum { GX_PERF_INPUT=0,GX_PERF_UPDATE,GX_PERF_RENDER_SUBMIT,GX_PERF_AUDIO,GX_PERF_SAVE,GX_PERF_OTHER,GX_PERF_PHASES } gx_perf_phase;
typedef enum { GX_PERF_REJECT=0,GX_PERF_OK,GX_PERF_REBASED,GX_PERF_INACTIVE,GX_PERF_DISCONTINUITY,GX_PERF_COMPLETE } gx_perf_result;
typedef struct {bool known;uint64_t total,used;} gx_perf_memory;
typedef struct {
    uint64_t frame,segment,span_ticks,elapsed_ns;
    uint64_t phase_ns[GX_PERF_PHASES];
    gx_perf_memory memory;
    uint32_t phase_mask;
    bool rebase_before,over_30hz_budget;
} gx_perf_sample;
typedef struct {
    uint64_t completed,overwritten,dropped,discontinuities,bad_clock,unknown_frequency;
    uint32_t count,over_budget,memory_known;
    uint64_t min_ns,max_ns,mean_ns;
    bool have_spans;
} gx_perf_summary;
typedef struct gx_perf {
    const struct gx_perf *self;
    uint64_t frequency,segment,last_frame,last_tick,start_tick,phase_start;
    uint64_t phase_ticks[GX_PERF_PHASES],completed,overwritten,dropped,discontinuities,bad_clock,unknown_frequency;
    uint32_t head,count,phase_mask;
    int active_phase;
    bool have_frame,have_tick,open,need_rebase,rebase_before;
    gx_perf_sample ring[GX_PERF_RING];
} gx_perf;
/* Stable zeroed same-owner object; RAM-only measurement of explicitly bracketed
   monotonic elapsed CPU-side spans (wall elapsed including waits/preemption).
   NOT displayed/presented frames, GPU timing, FPS or CPU utilization.
   Supported frequency 1..1e9 ticks/s and each span <=5 s; exact floor ns.
   No assumed wrap; bad clock/frequency drops current span and marks new segment. */
bool gx_perf_ticks_ns(uint64_t frequency,uint64_t delta,uint64_t *ns);
bool gx_perf_init(gx_perf *s,uint64_t frequency);
/* Strictly increasing frame IDs; an inactive frame consumes its ID, clears
   open span and marks discontinuity. An omitted end drops the prior span.
   Counter regression, >5s gap, skipped ID and resume rebase; unknown/changed
   frequency rejects measurement until pinned frequency is seen again. */
gx_perf_result gx_perf_begin(gx_perf *s,uint64_t frame,uint64_t now,uint64_t frequency,bool active);
gx_perf_result gx_perf_phase_begin(gx_perf *s,uint64_t frame,gx_perf_phase phase,uint64_t now,uint64_t frequency);
gx_perf_result gx_perf_phase_end(gx_perf *s,uint64_t frame,gx_perf_phase phase,uint64_t now,uint64_t frequency);
gx_perf_result gx_perf_end(gx_perf *s,uint64_t frame,uint64_t now,uint64_t frequency,gx_perf_memory memory);
gx_perf_result gx_perf_cancel(gx_perf *s);
bool gx_perf_can_end(const gx_perf *s,uint64_t frame);
bool gx_perf_read(const gx_perf *s,uint32_t oldest_index,gx_perf_sample *out);
bool gx_perf_stats(const gx_perf *s,gx_perf_summary *out);
#endif
