#ifndef GX_APP_RENDERER_NX_H
#define GX_APP_RENDERER_NX_H
#include "gx_app_renderer.h"
/* One ordinary Application main thread, untouched app/input/audio/renderer
 * singletons beforehand. No save, no applet pump outside native input poll.
 * Link-only source in this revision; no hardware verification. */
gx_ar_result gx_ar_nx_start(gx_input_config,bool stop_on_plus);
gx_ar_result gx_ar_nx_frame(uint64_t,bool,const gx_render_scene*);
gx_ar_result gx_ar_nx_progress(void);
gx_ar_result gx_ar_nx_request_stop(void);
bool gx_ar_nx_get_snapshot(gx_ar_snapshot*);
#endif
