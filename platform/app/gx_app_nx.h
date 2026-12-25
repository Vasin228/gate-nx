#ifndef GX_APP_NX_H
#define GX_APP_NX_H
#include "gx_app.h"
#include <switch.h>
/* Singleton stable native coordinator. Exactly one input adapter owns the
   applet loop and hook. Caller must NOT also pump appletMainLoop or register
   duplicate lifecycle hook. Optional already-open dedicated own FsFileSystem
   is borrowed (no create/mount/close), caller retains it until terminal.
   No hardware activity occurs in link-only QA. Owner main thread only. */
gx_app_result gx_app_nx_start(gx_input_config cfg,FsFileSystem *optional_save_fs,const uint8_t domain[16]);
gx_app_result gx_app_nx_step(uint64_t frame,bool suspended,gx_app_frame *out);
gx_app_result gx_app_nx_shutdown(void);
gx_audio_result gx_app_nx_submit(uint64_t frame,const void *pcm,size_t nframes);
gx_save_result gx_app_nx_load(uint64_t frame,void *dst,size_t cap,size_t *len,uint64_t *gen);
gx_save_result gx_app_nx_store(uint64_t frame,const void *src,size_t len,uint64_t *gen);
#endif
