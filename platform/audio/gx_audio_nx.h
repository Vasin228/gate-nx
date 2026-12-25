#ifndef GX_AUDIO_NX_H
#define GX_AUDIO_NX_H
#include "gx_audio.h"
/* Singleton, exclusive audout owner and stable static storage for entire app
   lifetime. Main application thread only, AppletType_Application, HOS >= 4.
   Caller retains appletMainLoop responsibility and passes its running state +
   explicit suspend flag to tick; wrapper additionally gates applet focus.
   Tick frequently to drain outstanding slots, including while shutting down. 
   Permanent FAULT means no re-init, no close or buffer reuse; process must retain
   static storage until exit. No global/device volume changes. */
bool gx_audio_nx_init(void);
gx_audio_result gx_audio_nx_tick(bool suspended,bool running);
gx_audio_result gx_audio_nx_submit(const void *pcm,size_t frames);
uint32_t gx_audio_nx_pending(void);
#endif
