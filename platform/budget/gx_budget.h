#ifndef GX_RESOURCE_BUDGET_H
#define GX_RESOURCE_BUDGET_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Pure logical planning. No allocator, device, pointer ownership or GPU calls. */
#define GX_BUDGET_SLOTS 64u
#define GX_BUDGET_BATCH 16u
#define GX_BUDGET_MIPS 15u
#define GX_BUDGET_DIM 16384u
#define GX_BUDGET_LAYERS 2048u
#define GX_BUDGET_ALIGN (1u<<21)
#define GX_BUDGET_STRIDE 4096u

typedef enum {
    GX_OK=0, GX_INVALID=1, GX_OVERFLOW=2, GX_LIMIT=3,
    GX_CAPACITY=4, GX_BAD_STATE=5, GX_STALE=6
} GxResult;
typedef enum {GX_TEXTURE=1, GX_VERTEX=2, GX_INDEX=3, GX_TARGET=4} GxKind;
/* Declared synthetic block geometry; no promise of native backing/storage. */
typedef enum {
    GX_RGBA8=1, GX_BGRA8=2, GX_RGBA16F=3, GX_D16=4,
    GX_D24S8=5, GX_D32F=6, GX_BLOCK4_8=7, GX_BLOCK4_16=8,
    GX_R8=9
} GxFormat;
typedef enum {GX_FREE=0, GX_STAGED=1, GX_LIVE=2, GX_RETIRED=3} GxStage;
typedef enum {GX_COMMIT=1, GX_CANCEL=2, GX_RETIRE=3, GX_RECLAIM=4} GxAction;
/* Image requests: element_count and stride are 0. Buffer requests:
 * format, width, height, layers, mips, samples are 0; row/sub Align are 1.
 * Alignments nonzero powers of 2 <= GX_BUDGET_ALIGN, ordered
 * row_align <= sub_align <= alloc_align. No magic defaults. */
typedef struct {
    uint32_t kind, format, width, height, layers, mips, samples, stride;
    uint32_t row_align, sub_align, alloc_align;
    uint64_t element_count;
} GxRequest;
typedef struct {
    uint32_t width, height, blocks_x, blocks_y;
    uint64_t offset, row_bytes, row_pitch, layer_pitch, bytes;
} GxMip;
typedef struct {
    uint64_t payload, charged;
    uint32_t mip_count;
    GxMip mip[GX_BUDGET_MIPS];
} GxLayout;
typedef struct {
    uint64_t ticket, bytes;
    uint32_t state;
} GxSlot;
/* Caller-owned exclusive ledger. Initialization only on fresh/quiesced object;
 * no old tickets may cross lifetimes, snapshots or independent ledgers.
 * All fields private to API by contract. No concurrency or copying live ledger.
 */
typedef struct {
    uint64_t magic, budget, used, peak, last_ticket;
    GxSlot slots[GX_BUDGET_SLOTS];
} GxLedger;

GxResult gx_budget_layout(const GxRequest *request, GxLayout *out);
GxResult gx_budget_init(GxLedger *ledger, uint64_t byte_budget);
GxResult gx_budget_validate(const GxLedger *ledger);
/* Atomic logical reserve, all-or-none. Inputs/out/ledger nonalias, trusted
 * adequately sized immutable storage. On refusal neither ledger nor outputs
 * change. count in [1,16]; caller already has valid pointer ranges. */
GxResult gx_budget_reserve(GxLedger *ledger, const GxRequest *requests,
                           size_t count, uint64_t *tickets);
GxResult gx_budget_transition(GxLedger *ledger, uint64_t ticket, uint32_t action);
/* Logical inspection only. Same lifetime and nonalias contract. */
GxResult gx_budget_lookup(const GxLedger *ledger, uint64_t ticket, GxSlot *out);
#ifdef __cplusplus
}
#endif
#endif

