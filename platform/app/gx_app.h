#ifndef GX_APP_H
#define GX_APP_H
#include "gx_input.h"
#include "gx_audio.h"
#include "gx_save.h"
typedef enum { GX_APP_NEW=0,GX_APP_RUN,GX_APP_DRAIN,GX_APP_CLOSED,GX_APP_FAULT } gx_app_phase;
typedef enum { GX_APP_REJECT=0,GX_APP_FRAME,GX_APP_DRAINING,GX_APP_DONE,GX_APP_FAILED } gx_app_result;
typedef enum { GX_APP_SAVE_OFF=0,GX_APP_SAVE_PENDING,GX_APP_SAVE_READY,GX_APP_SAVE_REFUSED,GX_APP_SAVE_QUARANTINE } gx_app_save_phase;
/* Same owner thread, synchronous, exclusive valid provider. poll owns exactly
   one applet loop/hook; coordinator never pumps the OS itself. still_current
   must not pump or call hooks; it can conservatively invalidate last snapshot.
   Audio FAULT retains all static PCM/descriptor storage until process exit.
   Save capability is borrowed, not owned; no callback after terminal. */
typedef struct {
    gx_input_status (*input_init)(void*,gx_input_config);
    gx_input_status (*input_poll)(void*,uint64_t,bool,gx_input_frame*);
    void (*input_close)(void*);
    bool (*still_current)(void*);
    bool (*audio_init)(void*);
    gx_audio_result (*audio_tick)(void*,bool,bool);
    gx_audio_result (*audio_submit)(void*,const void*,size_t);
    uint32_t (*audio_pending)(void*);
    gx_save_result (*save_open)(void*);
    gx_save_result (*save_load)(void*,void*,size_t,size_t*,uint64_t*);
    gx_save_result (*save_store)(void*,const void*,size_t,uint64_t*);
} gx_app_provider;
typedef struct {
    gx_input_frame input;
    gx_app_phase phase;
    gx_app_save_phase save;
    gx_audio_result audio;
    uint32_t audio_pending;
    bool gate,audio_retained;
} gx_app_frame;
typedef struct gx_app {
    const struct gx_app *self;
    gx_app_provider ops;
    void *ctx;
    gx_app_phase phase;
    gx_app_save_phase save;
    gx_audio_result audio;
    uint32_t pending;
    uint64_t frame;
    bool have_frame,gate,input_live,audio_live,audio_retained,input_error;
} gx_app;
/* Stable zeroed noncopyable state, caller-owned context may not alias
   provider-owned handles/buffers/outputs; no reinit. Required HID and audio;
   save optional lazy existing-domain open only when first focused/running. */
gx_app_result gx_app_start(gx_app *s,gx_app_provider ops,void *ctx,gx_input_config cfg,bool want_save);
gx_app_result gx_app_step(gx_app *s,uint64_t frame,bool suspended,gx_app_frame *out);
/* Explicit shutdown latches even without another frame and never pumps applet.
   Continue bounded calls while DRAINING; DONE implies audio CLOSED pending=0;
   FAILED implies no further input/save/audio calls, audio retained if uncertain. */
gx_app_result gx_app_shutdown(gx_app *s);
/* Per-frame token, gate and still_current check; stale/suspend/exit rejects.
   No implicit save at shutdown. Typed metadata aligned and disjoint from all
   coordinator/provider state and payload; caller supplies valid buffers. */
gx_audio_result gx_app_submit(gx_app *s,uint64_t frame,const void *pcm,size_t nframes);
gx_save_result gx_app_load(gx_app *s,uint64_t frame,void *dst,size_t cap,size_t *len,uint64_t *gen);
gx_save_result gx_app_store(gx_app *s,uint64_t frame,const void *src,size_t len,uint64_t *gen);
#endif
