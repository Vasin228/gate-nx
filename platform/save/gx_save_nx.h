#ifndef GX_SAVE_NX_H
#define GX_SAVE_NX_H
#include "gx_save.h"
#include <switch.h>
typedef struct gx_save_nx {
    const struct gx_save_nx *self;
    FsFileSystem *fs;
    gx_save core;
} gx_save_nx;
/* Caller provides exclusive already-authorized dedicated own save filesystem,
   with no unrelated data/pending changes. No mount, account/title lookup or
   fs handle ownership transfer. Stable zeroed context, same thread only.
   create=true only when root is empty; creates fixed directory + two exact-size
   files once, never deletes/replaces/renames existing entries. Existing domain
   must have exact root and directory listing plus matching owner bytes.
   UNCERTAIN => caller must remount/reopen own FS with new context; no cleanup. */
gx_save_result gx_save_nx_open(gx_save_nx *s,FsFileSystem *fs,const uint8_t domain[16],bool create);
gx_save_result gx_save_nx_load(gx_save_nx *s,void *dst,size_t cap,size_t *length,uint64_t *generation);
gx_save_result gx_save_nx_store(gx_save_nx *s,const void *src,size_t length,uint64_t *generation);
#endif
