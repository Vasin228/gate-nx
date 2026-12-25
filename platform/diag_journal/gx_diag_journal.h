#ifndef GX_DIAG_JOURNAL_H
#define GX_DIAG_JOURNAL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { GX_DJ_CAPACITY=64, GX_DJ_TEXT_MAX=8192 };
typedef enum gx_dj_stage {
 GX_DJ_NO_STAGE=0,GX_DJ_PLATFORM,GX_DJ_ALLOCATOR,GX_DJ_THREADS,GX_DJ_READER,
 GX_DJ_FORMAT,GX_DJ_PROVIDER,GX_DJ_GRAPHICS,GX_DJ_INTEGRATION
} gx_dj_stage;
typedef enum gx_dj_kind {
 GX_DJ_STAGE=0,GX_DJ_START,GX_DJ_PASS,GX_DJ_FAIL,GX_DJ_TIMEOUT,GX_DJ_CANCEL,
 GX_DJ_KIND_COUNT
} gx_dj_kind;
typedef enum gx_dj_reason {
 GX_DJ_NONE=0,GX_DJ_ASSERTION,GX_DJ_IO,GX_DJ_CONTRACT,GX_DJ_RESOURCE,
 GX_DJ_UNSUPPORTED,GX_DJ_DEADLINE,GX_DJ_REQUESTED
} gx_dj_reason;
typedef enum gx_dj_phase {GX_DJ_IDLE=0,GX_DJ_SELECTED,GX_DJ_RUNNING} gx_dj_phase;
typedef enum gx_dj_status {
 GX_DJ_OK=0,GX_DJ_ARG,GX_DJ_WRONG_OWNER,GX_DJ_TRANSITION,GX_DJ_SEALED,
 GX_DJ_EXHAUSTED,GX_DJ_RANGE,GX_DJ_NEED_SPACE,GX_DJ_NOMEM
} gx_dj_status;
typedef struct gx_dj_event {
 uint64_t sequence;
 gx_dj_stage stage;
 gx_dj_kind kind;
 gx_dj_reason reason;
} gx_dj_event;
typedef struct gx_dj_snapshot {
 uint64_t initial_sequence,last_sequence,accepted,dropped,exhausted_refusals;
 uint64_t counts[GX_DJ_KIND_COUNT];
 size_t retained;
 gx_dj_stage current_stage;
 gx_dj_phase phase;
 bool sealed,exhausted;
} gx_dj_snapshot;
typedef struct gx_diag_journal gx_diag_journal;
/* Own discrete test lifecycle, no clocks, files, network or free text.
 * Ordinary post-native CRT (pthread_self available). Opaque bounded journal,
 * stable live owner thread until seal/destroy; no identity reuse after owner
 * thread exits, no thread death/cancellation during methods. Other threads
 * refused before touching mutable state. Caller must keep live journal and
 * distinct outputs, join other users before destroy; no arbitrary pointer
 * validation/security capability. Initial sequence must be nonzero.
 * Ring overwrites oldest, increments dropped; sequence never wraps. */
gx_dj_status gx_dj_create(gx_diag_journal**out,uint64_t initial_sequence);
/* STAGE requires idle, START selected matching stage, PASS/FAIL/TIMEOUT
 * running matching stage; CANCEL may close a selected (never started) or
 * running matching stage. STAGE/START/PASS require NONE; FAIL assertion,
 * IO, contract, resource, unsupported; TIMEOUT deadline; CANCEL requested.
 * Invalid transition or argument leaves journal unchanged. Sequence-exhausted
 * valid attempts increment saturated exhausted_refusals, no event. */
gx_dj_status gx_dj_record(gx_diag_journal*j,gx_dj_kind kind,gx_dj_stage stage,gx_dj_reason reason);
gx_dj_status gx_dj_snapshot_get(gx_diag_journal*j,gx_dj_snapshot*out);
/* Index relative to oldest retained event, no internal pointer returned. */
gx_dj_status gx_dj_event_get(gx_diag_journal*j,size_t index,gx_dj_event*out);
/* Seal preserves incomplete selected/running phase, never invents success.
 * Sealed journals may be inspected/rendered; destroy requires seal. */
gx_dj_status gx_dj_seal(gx_diag_journal*j);
gx_dj_status gx_dj_destroy(gx_diag_journal**out);
/* Deterministic ASCII summary + retained events, byte count includes NUL.
 * (NULL,0) sizing query returns NEED_SPACE and required bytes. Too-small
 * buffer unchanged, required written. Other refusals leave outputs unchanged.
 * No partial writes, no locale, static labels only, max GX_DJ_TEXT_MAX bytes. */
gx_dj_status gx_dj_render(gx_diag_journal*j,char*buf,size_t capacity,size_t*required);
#endif