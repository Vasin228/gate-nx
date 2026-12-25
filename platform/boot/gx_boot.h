#ifndef GX_BOOT_H
#define GX_BOOT_H
#include <stdbool.h>
#include <stdint.h>

/* Callbacks and all API calls are serialized by the same live owner. Zero-init
 * once; keep boot, callback context and all obligations alive, stable and
 * disjoint. No thread synchronization, waits, allocation, or remote close
 * claim. Callback results are declarations of its own verified obligations. */
enum { GX_BOOT_ATTEMPTS=8, GX_BOOT_MAX_EVENTS=40,
       GX_BOOT_RESOURCE=1u, GX_BOOT_APP=2u };
typedef enum {
    GX_BOOT_CB_DONE=0, GX_BOOT_CB_REFUSED=1, GX_BOOT_CB_RETRY=2,
    GX_BOOT_CB_OWNED_FAILURE=3, GX_BOOT_CB_AMBIGUOUS=4
} gx_boot_cb_result;
typedef gx_boot_cb_result (*gx_boot_cb)(void *);
typedef struct { gx_boot_cb prepare, parse, start, drain, retire; } gx_boot_ops;
typedef enum {
    GX_BOOT_INVALID=0, GX_BOOT_BUSY, GX_BOOT_PREPARE, GX_BOOT_PARSE,
    GX_BOOT_START, GX_BOOT_RUNNING, GX_BOOT_DRAIN, GX_BOOT_RETIRE,
    GX_BOOT_STOPPED_NO_OBLIGATIONS, GX_BOOT_REFUSED_NO_OBLIGATIONS,
    GX_BOOT_LOCAL_RETIRED_REMOTE_UNVERIFIED, GX_BOOT_REFUSED_RETIRED,
    GX_BOOT_RETAINED
} gx_boot_phase;
typedef enum {
    GX_BOOT_CAUSE_NONE=0, GX_BOOT_CAUSE_REFUSED, GX_BOOT_CAUSE_OWNED_FAILURE,
    GX_BOOT_CAUSE_RETRY_LIMIT, GX_BOOT_CAUSE_AMBIGUOUS,
    GX_BOOT_CAUSE_BAD_RESULT, GX_BOOT_CAUSE_JOURNAL_LIMIT
} gx_boot_cause;
typedef struct {
    gx_boot_phase stage, next;
    gx_boot_cb_result result;
    uint32_t attempt, known_before, known_after;
} gx_boot_event;
typedef struct {
    gx_boot_phase phase, failure_stage, retained_stage;
    gx_boot_cause failure, retention;
    uint32_t known, ever_owned, attempts, event_count;
    bool stop_requested;
    gx_boot_event events[GX_BOOT_MAX_EVENTS];
} gx_boot_snapshot;
typedef struct {
    uint32_t cookie;
    bool busy;
    gx_boot_ops ops;
    void *ctx;
    gx_boot_snapshot state;
} gx_boot;
/* Requires a zero-initialized boot. Copies ops; ctx must be nonnull. */
bool gx_boot_init(gx_boot *, const gx_boot_ops *, void *);
/* Exactly zero or one callback per call; never self-spins. Retry attempts
 * (including initial call) are at most GX_BOOT_ATTEMPTS per stage. RUNNING
 * waits until stop is explicitly requested. Terminal calls are idempotent. */
gx_boot_phase gx_boot_step(gx_boot *);
/* Records an owner request, no callback. Forward phases turn into rollback. */
gx_boot_phase gx_boot_request_stop(gx_boot *);
/* Output unchanged on invalid/reentrant/overlapping storage. */
bool gx_boot_stat(const gx_boot *, gx_boot_snapshot *);
#endif
