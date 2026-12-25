#ifndef GX_RENDERER_H
#define GX_RENDERER_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define GX_RENDER_ABI 1u
#define GX_RENDER_MAX_VERTICES 512u
#define GX_RENDER_MAX_INDICES 1536u
#define GX_RENDER_MAX_DRAWS 8u
#define GX_RENDER_MAX_TEXTURE 128u
#define GX_RENDER_MAX_PRESENTS 36000u
#define GX_RENDER_WIDTH 1280u
#define GX_RENDER_HEIGHT 720u

typedef struct {
    float position[3], uv[2], tint[3];
} gx_render_vertex;
typedef struct { uint32_t first_index,index_count; } gx_render_draw;
typedef struct {
    uint32_t abi, vertex_count,index_count,draw_count,texture_width,texture_height,max_present_calls;
    const gx_render_vertex *vertices;
    size_t vertices_bytes;
    const uint16_t *indices;
    size_t indices_bytes;
    const uint8_t *rgba8;
    size_t rgba8_bytes;
    float clip_from_model[16]; /* column-major, fixed shader UBO binding 0 */
    gx_render_draw draws[GX_RENDER_MAX_DRAWS];
} gx_render_scene;
typedef enum {
    GX_RENDER_REFUSED=0,GX_RENDER_OK,GX_RENDER_TIMEOUT,GX_RENDER_QUARANTINED
} gx_render_result;
typedef enum {
    GX_RENDER_UNUSED=0,GX_RENDER_OPENING,GX_RENDER_IDLE,GX_RENDER_ACQUIRING,
    GX_RENDER_IN_FLIGHT,GX_RENDER_READY,GX_RENDER_DRAIN_PENDING,
    GX_RENDER_GPU_FENCE_DONE_WINDOW_OWNS,GX_RENDER_FAULT,
    GX_RENDER_NORMAL_CLOSING,GX_RENDER_NORMAL_CLOSED
} gx_render_phase;
typedef struct {
    gx_render_phase phase;
    uint32_t present_calls,max_present_calls,current_fence_wait_requests;
    uint32_t upload_complete,acquired;
    uint64_t owned_memblock_requested_bytes; /* normal tracked requests, not VRAM */
} gx_render_snapshot;

/* Pure layout check only. Caller supplies live, aligned, readable, stable,
 * mutually disjoint scene/payload objects with exact byte counts; no alias
 * with renderer internals. No arbitrary pointer access qualification.
 * Accept fixed own shader layout; ordered nonempty triangle-list spans must
 * exactly partition index_count. No shaders, blending, files or attributes
 * outside position3/uv2/tint3, uint16 indices, RGBA8 unorm supported. */
gx_render_result gx_render_check_scene(const gx_render_scene *scene);
/* Single process-local ordinary graphics session; serialized owner calls
 * only, no concurrent or reentrant calls, no other renderer/window owner.
 * Scene/payload must remain read-only and valid throughout open; copies
 * only, no caller pointers retained afterwards. Caller alone pumps applet,
 * has current running+focused ordinary Application observation. Before
 * native create, refusal permits retry. After attempted create no re-open
 * even after normal close: remote physical release not attested.
 * API may abort/hang in opaque upstream calls; no fault recovery claimed. */
gx_render_result gx_render_open(const gx_render_scene *scene);
/* Caller supplies a *fresh* frame admission (1 only) from its applet/input
 * owner; no input hook or applet loop is pumped by this component. Before
 * acquire verifies focus. OK means acquired and list submitted (not done). */
gx_render_result gx_render_submit(uint32_t fresh_frame_gate);
/* Up to 20 waits of requested 50ms per frame/drain. TIMEOUT permits another
 * poll if not exhausted; OK on poll means observed positive fence only.
 * Complete already-acquired frame regardless of changed focus/exit gate. */
gx_render_result gx_render_poll(void);
/* OK: present returned healthy, not a displayed frame. */
gx_render_result gx_render_present(void);
/* Caller stops admitting new frames. No acquired image allowed at retire. */
gx_render_result gx_render_retire_begin(void);
gx_render_result gx_render_retire_poll(void);
/* Normal documented cleanup only after positive retirement, healthy queue,
 * whole inventory, no acquired image. OK means native destroy calls returned,
 * not physical remote release. Fault/partial state permanently retained.
 * Caller must never return to loader or attempt recovery after quarantine. */
gx_render_result gx_render_close(void);
/* Same owner, valid writable aligned exclusive out, never aliases session.
 * Observation only, no native graphics API calls; available after quarantine. */
gx_render_result gx_render_get_snapshot(gx_render_snapshot *out);

#ifdef __cplusplus
}
#endif
#endif
