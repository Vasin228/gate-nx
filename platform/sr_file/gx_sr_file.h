#ifndef GX_SR_FILE_H
#define GX_SR_FILE_H
#include "gx_session_reader.h"

typedef enum {GX_SRF_IO_OK=0,GX_SRF_IO_ERROR,GX_SRF_IO_AMBIGUOUS} gx_srf_io_result;
typedef enum {GX_SRF_REJECT=0,GX_SRF_WRONG_THREAD,GX_SRF_REENTRANT,GX_SRF_SNAPSHOT,
    GX_SRF_LOCAL_RETIRED_REMOTE_UNVERIFIED,GX_SRF_STOPPED,GX_SRF_QUARANTINED} gx_srf_result;
typedef enum {GX_SRF_OPEN=0,GX_SRF_LOCAL_RETIRED,GX_SRF_POISON} gx_srf_phase;
typedef struct {
    gx_srf_io_result (*size)(void *ctx,uint64_t *size);
    gx_srf_io_result (*read)(void *ctx,uint64_t off,void *stage,size_t bytes,size_t *actual);
} gx_srf_ops;
typedef struct {
    uint64_t expected,requests,size_calls,read_calls,exact_reads,bytes_read,
        short_reads,size_mismatches,io_errors,ambiguous;
    gx_srf_phase phase;
} gx_srf_stats;
typedef struct gx_sr_file {
    const struct gx_sr_file *self;
    pthread_t owner;
    gx_srf_ops ops;
    void *ctx;
    gx_srf_stats stats;
    bool busy;
    uint64_t size_reply;
    size_t read_reply;
    unsigned char scratch[GX_SR_MAX_READ];
} gx_sr_file;

/* Owner-only pure initialization: no provider call, open, close or transfer
   of a resource. Caller already owns a valid authorized immutable read-only
   resource of expected size <=INT64_MAX, keeps it and all provider state
   alive throughout the session, and synchronizes valid live owner identity.
   Never access after owner exits or reuses its pthread identity. No reentry.
   Synchronous known callback results retain no output/size/count pointer.
   Successful size/read must set exact reported values, read fills reported
   bytes within supplied extent. AMBIGUOUS or malformed result may retain
   OWN adapter storage; permanently keep whole context/resource on poison.
   Valid typed disjoint external output storage, no alias to provider state. */
bool gx_srf_init(gx_sr_file *s,uint64_t expected,gx_srf_ops ops,void *ctx);
/* Exact gx_sr_read_backend signature. Every admitted in-range request
   verifies immutable actual size then reads into adapter scratch; publishes
   into session-owned stage only on exact successful count. Known size
   mismatch latches refusal of future reads (no subsequent provider calls).
   Known short/error leave output and count unchanged; unknown poisons.
   No cancellation interruption, open, close, mount or write. */
gx_sr_backend_result gx_srf_read(void *s,uint64_t off,void *stage,size_t bytes,size_t *actual);
gx_srf_result gx_srf_stat(gx_sr_file *s,gx_srf_stats *out);
/* After caller has proven normal local session reader retirement and no
   further callbacks: seal adapter local capability only. Never invoke
   physical close, no claim of remote release. Caller owns separate resource
   lifecycle. Repeated retire stops; poisoned context cannot retire/reclaim. */
gx_srf_result gx_srf_retire(gx_sr_file *s);
#endif
