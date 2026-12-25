#ifndef GX_PARTS_NX_H
#define GX_PARTS_NX_H
#include "gx_parts.h"
#include <switch.h>
typedef struct {
    gx_parts core;
    FsFileSystem *fs;
    FsFile files[GX_PART_HANDLES][GX_PARTS_MAX];
    bool live[GX_PART_HANDLES][GX_PARTS_MAX];
} gx_parts_nx;
/* Borrowed explicit authorized immutable FsFileSystem. Fixed own root
   /gate-nx-owned-parts/, no mount/account/title lookup, read-only handles.
   Owner thread only; no copy/move, caller retains FS until shutdown.
   External buffers/specs/cancel token may not alias context or FS handle. */
bool gx_parts_nx_init(gx_parts_nx *s,FsFileSystem *fs,uint64_t domain,const gx_part_spec *parts,unsigned count);
gx_part_result gx_parts_nx_open(gx_parts_nx *s,gx_part_handle *out);
gx_part_result gx_parts_nx_size(gx_parts_nx *s,gx_part_handle h,uint64_t *out);
gx_part_result gx_parts_nx_read(gx_parts_nx *s,gx_part_handle h,uint64_t off,void *dst,size_t bytes,size_t *got,const gx_part_cancel *cancel);
gx_part_result gx_parts_nx_close(gx_parts_nx *s,gx_part_handle h);
gx_part_result gx_parts_nx_shutdown(gx_parts_nx *s);
#endif
