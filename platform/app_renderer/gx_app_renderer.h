#ifndef GX_APP_RENDERER_H
#define GX_APP_RENDERER_H
#include "gx_app.h"
#include "gx_renderer.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The provider class labels its declared boundary; it is not an attestation.
 * Native adapter binds exact gx_render_*; host tests use synthetic declarations. */
typedef enum { GX_AR_PROVIDER_NATIVE=1,GX_AR_PROVIDER_SYNTHETIC=2 } gx_ar_provider_class;
typedef struct {
    gx_ar_provider_class kind;
    gx_render_result (*open)(void*,const gx_render_scene*);
    gx_render_result (*submit)(void*,uint32_t);
    gx_render_result (*poll)(void*);
    gx_render_result (*present)(void*);
    gx_render_result (*retire_begin)(void*);
    gx_render_result (*retire_poll)(void*);
    gx_render_result (*close)(void*);
    gx_render_result (*snapshot)(void*,gx_render_snapshot*);
} gx_ar_renderer;
typedef enum {
    GX_AR_REJECT=0, GX_AR_FRAME, GX_AR_PROGRESS,
    GX_AR_LOCAL_RETIRED, GX_AR_RETAINED
} gx_ar_result;
typedef enum {
    GX_AR_CAUSE_NONE=0,GX_AR_CAUSE_APP_START,GX_AR_CAUSE_APP_STATUS,
    GX_AR_CAUSE_APP_FAULT,GX_AR_CAUSE_RENDER_STATUS,
    GX_AR_CAUSE_RENDER_OBSERVATION,GX_AR_CAUSE_RENDER_WAIT_LIMIT,
    GX_AR_CAUSE_APP_DRAIN_LIMIT
} gx_ar_cause;
enum { GX_AR_FENCE_LIMIT=20,GX_AR_APP_DRAIN_LIMIT=128 };
typedef struct {
    gx_ar_result result;
    gx_ar_cause cause;
    gx_ar_provider_class provider_class;
    gx_app_phase app_phase;
    gx_app_result app_result;
    gx_render_phase renderer_phase; /* local phase, FAULT after uncertain render */
    bool stop_requested,have_app_frame,renderer_observed,renderer_ever_opened; /* ever_opened = positive open return only */
    uint32_t app_shutdown_calls;
    uint64_t last_frame;
    gx_app_frame app_frame; /* latest step, not a fresh gate token */
    gx_render_snapshot renderer; /* last consistent declared observation */
} gx_ar_snapshot;

/* Stable zero-init once, exclusive live serialized owner, no external access
 * to embedded app or provider state, no reentrancy, contexts/payloads/outputs
 * live and disjoint. Caller certifies fresh unused renderer, no other owner.
 * Retained state is not reusable or clean exit. Only native provider callbacks
 * (not this coordinator) can observe actual GPU API returns. */
typedef struct gx_app_renderer {
    const struct gx_app_renderer *self;
    gx_app app;
    gx_ar_renderer ops;
    void *render_ctx;
    gx_ar_snapshot state;
    bool busy, stop_on_plus;
} gx_app_renderer;

/* Starts real app coordinator with save disabled. No renderer native calls. */
gx_ar_result gx_ar_start(gx_app_renderer*,gx_app_provider,void *app_ctx,gx_input_config,
                         gx_ar_renderer,void *renderer_ctx,bool stop_on_plus);
/* One app step while renderer unused/idle. Optional immutable scene only
 * while never-opened; pure validation before any app/provider callback.
 * Scene and payload stay valid only during this call, no pointer retention.
 * Current running/focus assertion is rechecked after open before submit.
 * No app hook pumping on invalid phase/stale/invalid scene. */
gx_ar_result gx_ar_frame(gx_app_renderer*,uint64_t frame,bool suspended,const gx_render_scene *optional_scene);
/* Zero callbacks; stops new frame admission. Finish any acquired frame via
 * progress, then retire renderer and drain app. Idempotent terminal results. */
gx_ar_result gx_ar_request_stop(gx_app_renderer*);
/* One pending graphics operation (and snapshot) or one app shutdown call per
 * invocation. No app step / applet pump while a renderer frame is acquired.
 * Any contradiction/fault => permanently RETAINED, no more callbacks.
 * LOCAL_RETIRED means ordinary local API return only, remote physical release
 * unverified; never equate to original engine boot or displayed frame. */
gx_ar_result gx_ar_progress(gx_app_renderer*);
/* Valid distinct aligned output; unchanged on invalid/reentrant call. */
bool gx_ar_get_snapshot(const gx_app_renderer*,gx_ar_snapshot*);

/* Direct stock renderer binding (compile-only without the actual SDK backend).
 * ctx argument ignored; integration requires a distinct stable marker object.
 * Caller owns exclusive unused renderer; no fake native fallback. */
gx_ar_renderer gx_ar_public_renderer(void);
#ifdef __cplusplus
}
#endif
#endif
