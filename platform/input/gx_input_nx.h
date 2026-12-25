/* Ordinary libnx application's single-controller input adapter. */
#ifndef GX_INPUT_NX_H
#define GX_INPUT_NX_H
#include "gx_input.h"
#include <stdatomic.h>
#include <switch.h>
typedef struct {
 gx_input_state core;
 PadState pad;
 AppletHookCookie hook;
 _Atomic bool rearm,exit_requested;
 bool live;
} gx_input_nx;
#define GX_INPUT_NX_INIT {0}
/* Stable zero-initialized object; init/poll/close only on owning game/main
 * thread, no copy/move while hooked. Own poll pumps appletMainLoop once per
 * accepted frame until exit latched (caller must not also pump it in parallel).
 * Focus/background + caller suspension + resume/event generation gate input.
 * No global system policy changes. */
gx_input_status gx_input_nx_init(gx_input_nx *ctx,gx_input_config config);
gx_input_status gx_input_nx_poll(gx_input_nx *ctx,uint64_t frame,bool suspended,gx_input_frame *out);
void gx_input_nx_close(gx_input_nx *ctx);
#endif
