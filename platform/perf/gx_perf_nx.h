#ifndef GX_PERF_NX_H
#define GX_PERF_NX_H
#include "gx_perf.h"
/* Optional independent own telemetry context, no applet hook or loop, no FS.
   Caller supplies monotonic frame IDs and app lifecycle gate; cancel when
   suspended/exiting, or discard a span if gate closed during measurement.
   Same owner thread. No system data except self total/used memory (optional).
   Counter read is elapsed wall-time sampling, not serialized cycle profiler. */
typedef struct {gx_perf core;} gx_perf_nx;
bool gx_perf_nx_init(gx_perf_nx *s);
gx_perf_result gx_perf_nx_begin(gx_perf_nx *s,uint64_t frame,bool active);
gx_perf_result gx_perf_nx_phase_begin(gx_perf_nx *s,uint64_t frame,gx_perf_phase phase);
gx_perf_result gx_perf_nx_phase_end(gx_perf_nx *s,uint64_t frame,gx_perf_phase phase);
gx_perf_result gx_perf_nx_end(gx_perf_nx *s,uint64_t frame,bool sample_self_memory);
gx_perf_result gx_perf_nx_cancel(gx_perf_nx *s);
bool gx_perf_nx_read(const gx_perf_nx *s,uint32_t index,gx_perf_sample *out);
bool gx_perf_nx_stats(const gx_perf_nx *s,gx_perf_summary *out);
#endif
