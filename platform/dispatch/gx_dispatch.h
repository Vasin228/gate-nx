#ifndef GX_DISPATCH_H
#define GX_DISPATCH_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <pthread.h>
enum { GX_DISPATCH_SLOTS=4,GX_DISPATCH_MAX_READ=65536 };
typedef enum { GX_DP_REJECT=0,GX_DP_WRONG_THREAD,GX_DP_SUBMITTED,GX_DP_PENDING,GX_DP_READY,
    GX_DP_COLLECTED,GX_DP_REQUESTED,GX_DP_TOO_LATE,GX_DP_PROGRESS,GX_DP_IDLE,GX_DP_REENTRANT,
    GX_DP_STOPPING,GX_DP_BUSY,GX_DP_DONE,GX_DP_QUARANTINED,GX_DP_STALE,GX_DP_CAPACITY } gx_dp_result;
typedef enum { GX_DP_PROVIDER_OK=0,GX_DP_PROVIDER_SHORT,GX_DP_PROVIDER_IO,
    GX_DP_PROVIDER_CANCELLED,GX_DP_PROVIDER_AMBIGUOUS } gx_dp_provider_result;
typedef enum { GX_DP_JOB_OK=0,GX_DP_JOB_SHORT,GX_DP_JOB_IO,GX_DP_JOB_CANCELLED } gx_dp_job_result;
typedef enum { GX_DP_OPEN=0,GX_DP_STOP,GX_DP_CLOSED,GX_DP_POISON } gx_dp_phase;
typedef enum { GX_DP_FREE=0,GX_DP_WRITING,GX_DP_QUEUED,GX_DP_RUNNING,GX_DP_COMPLETE,GX_DP_RETAINED } gx_dp_slot_state;
typedef struct {uint64_t generation,offset;size_t bytes;} gx_dp_request;
typedef struct {uint64_t domain,serial;uint32_t slot;} gx_dp_ticket;
typedef struct {gx_dp_request request;gx_dp_job_result result;size_t actual;} gx_dp_completion;
/* Owner-only synchronous callback, exact in-range read. stage is owned by
   dispatcher, valid until RETURN of known outcome; may not retain it.
   AMBIGUOUS (or invalid result/count) means retain storage permanently;
   no further backend calls. cancel is a cooperative atomic observation,
   no OS interruption promise. Never call back into dispatcher. */
typedef gx_dp_provider_result (*gx_dp_read)(void *ctx,gx_dp_request request,void *stage,size_t *actual,const atomic_bool *cancel);
typedef struct {
    atomic_uint state;
    atomic_bool cancel;
    uint64_t serial;
    gx_dp_request request;
    gx_dp_completion completion;
    unsigned char stage[GX_DISPATCH_MAX_READ];
} gx_dp_slot;
typedef struct gx_dispatch {
    const struct gx_dispatch *self;
    pthread_t owner,worker;
    gx_dp_read provider;
    void *ctx;
    uint64_t domain,generation,total,serial;
    atomic_uint phase;
    atomic_bool worker_detached;
    bool pumping;
    unsigned cursor;
    gx_dp_slot slots[GX_DISPATCH_SLOTS];
} gx_dispatch;
/* SPSC: init by true owner, with valid distinct live pthread_t worker provided
   by caller. Caller synchronizes init before worker starts using this object.
   Stable zeroed same-address context, caller-selected unique domain lifetime,
   nonzero generation identity, immutable logical size. Caller must ensure
   valid naturally-aligned disjoint own output storage, no alias to provider
   state/handles. No direct field use. No implicit wake/wait/spin/threads created.
   Caller schedules owner pump and worker poll/collect via external event/tick.
   Owner cannot wait on worker while worker needs pumping. */
bool gx_dispatch_init(gx_dispatch *s,pthread_t worker,gx_dp_read provider,void *ctx,uint64_t domain,uint64_t generation,uint64_t total);
/* Worker-only request copy, 1..64KiB, generation exact, offset+length in range.
   No backend calls on worker. If stop races submit, accepted before observed
   stop may be queued and owner completes it cancelled, never starts new read. */
gx_dp_result gx_dispatch_submit(gx_dispatch *s,gx_dp_request req,gx_dp_ticket *out);
gx_dp_result gx_dispatch_poll(gx_dispatch *s,gx_dp_ticket ticket,gx_dp_completion *out);
/* Worker collect only COMPLETE. On OK copy exactly request bytes; on known
   short/error/cancel no data published, actual=0. Insufficient cap leaves
   job COMPLETE for retry. On quarantine no collection/recycle at all. */
gx_dp_result gx_dispatch_collect(gx_dispatch *s,gx_dp_ticket ticket,void *dst,size_t cap,gx_dp_completion *out);
/* REQUESTED is not completed cancellation, race after final owner check may
   complete OK; poll/collect terminal outcome. No abort of in-flight call. */
gx_dp_result gx_dispatch_cancel(gx_dispatch *s,gx_dp_ticket ticket);
/* Owner-only, budget 1..4 claims, scans slots at most once per call. No waits
   for worker; callback itself synchronous. STOP makes queued jobs CANCELLED.
   processed is count of claimed jobs, including newly discovered ambiguity.
   Reentrant pump/stop/shutdown forbidden, no state changes on refusal. */
gx_dp_result gx_dispatch_pump(gx_dispatch *s,unsigned budget,unsigned *processed);
gx_dp_result gx_dispatch_stop(gx_dispatch *s);
/* Worker detaches after stop and all jobs collected; after poison may detach
   without reclaim, no further worker calls. Caller joins worker before any
   normal context destruction. Owner shutdown requires detach + all FREE;
   poison refuses shutdown and retains entire domain until process exit. */
gx_dp_result gx_dispatch_worker_detach(gx_dispatch *s);
gx_dp_result gx_dispatch_shutdown(gx_dispatch *s);
#endif
