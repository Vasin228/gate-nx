#ifndef GX_SESSION_READER_H
#define GX_SESSION_READER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <pthread.h>

enum { GX_SR_LOANS_MAX=4,GX_SR_MAX_READ=65536 };
typedef enum {
    GX_SR_REJECT=0,GX_SR_WRONG_THREAD,GX_SR_REENTRANT,GX_SR_BORROWED,GX_SR_READ_OK,
    GX_SR_READ_SHORT,GX_SR_READ_IO,GX_SR_READ_CANCELLED,GX_SR_LOAN_RETIRED,GX_SR_SNAPSHOT,
    GX_SR_LOCAL_RETIRED_REMOTE_UNVERIFIED,GX_SR_BUSY,GX_SR_CAPACITY,GX_SR_STALE,
    GX_SR_RANGE,GX_SR_STOPPED,GX_SR_QUARANTINED
} gx_sr_result;
typedef enum {GX_SR_BACKEND_OK=0,GX_SR_BACKEND_SHORT,GX_SR_BACKEND_IO,
    GX_SR_BACKEND_CANCELLED,GX_SR_BACKEND_AMBIGUOUS} gx_sr_backend_result;
typedef enum {GX_SR_OPEN=0,GX_SR_LOCAL_RETIRED,GX_SR_POISON} gx_sr_phase;
typedef struct {uint64_t domain,generation,serial;uint32_t slot;} gx_sr_loan;
/* Only owner invokes synchronous immutable read callback. stage and actual
   are session-owned, valid only until known callback return. Known outcomes
   retain no pointer; AMBIGUOUS or malformed status/count permanently retains
   the whole session/stage/count and blocks further operations. Never call
   back into reader. No open, close or resource release callback. */
typedef gx_sr_backend_result (*gx_sr_read_backend)(void *ctx,uint64_t off,void *stage,size_t bytes,size_t *actual);
typedef struct {
    uint64_t domain,generation,total,issued,released,read_requests,backend_calls,
        exact_reads,bytes_read,short_reads,io_errors,cancelled,ambiguous;
    unsigned live;
    gx_sr_phase phase;
} gx_sr_stats;
typedef struct {uint64_t serial;bool live;} gx_sr_slot;
typedef struct gx_session_reader {
    const struct gx_session_reader *self;
    pthread_t owner;
    gx_sr_read_backend read;
    void *ctx;
    gx_sr_stats stats;
    bool busy;
    gx_sr_slot slots[GX_SR_LOANS_MAX];
    size_t backend_actual;
    unsigned char stage[GX_SR_MAX_READ];
} gx_session_reader;
/* Stable zeroed same-address context, caller-selected distinct nonzero
   domain/generation per live session; never reuse identities across
   contexts. The actual live initializing pthread is sole owner through
   local retirement; caller synchronizes publication and lifetime, never
   calls after owner exits or reuses its identity. Caller already owns the
   authorized immutable resource and retains it, backend, and all contexts
   throughout session (permanently in quarantine). Reader never acquires
   or releases physical resource. Valid typed/aligned external outputs,
   distinct from reader, backend-owned resource/state and each other. */
bool gx_sr_init(gx_session_reader *s,uint64_t domain,uint64_t generation,uint64_t total,
                gx_sr_read_backend read,void *ctx);
/* Logical loan only. Bounded 4 slots, monotonic serial. No backend call. */
gx_sr_result gx_sr_borrow(gx_session_reader *s,gx_sr_loan *out,uint64_t *size);
/* Exact nonzero in-range read <=64KiB. Publish bytes/count only on exact
   known OK. Optional stable external atomic cancel checked before/after
   synchronous backend, not passed to it; no interruption promise. Late
   request after final check may complete OK. Unknown result retains own
   stage/count and all loans; no further backend calls. */
gx_sr_result gx_sr_read(gx_session_reader *s,gx_sr_loan loan,uint64_t off,void *dst,size_t bytes,
                       size_t *actual,const atomic_bool *cancel);
/* Retires only exact local logical loan. NO close or remote release claim. */
gx_sr_result gx_sr_release(gx_session_reader *s,gx_sr_loan loan);
/* Owner-only snapshot, including retired/poisoned sessions, not during
   reentrant callback. */
gx_sr_result gx_sr_stat(gx_session_reader *s,gx_sr_stats *out);
/* No live loans or active read. Seals only the local reader capability;
   explicitly REMOTE_UNVERIFIED even on success. No physical close invoked,
   no underlying resource ownership transferred or freed. Caller handles
   separate resource lifetime; unknown closure is never converted to success
   or retried. Poison refuses retirement/reclamation permanently. */
gx_sr_result gx_sr_shutdown(gx_session_reader *s);
#endif
