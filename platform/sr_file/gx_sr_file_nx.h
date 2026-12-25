#ifndef GX_SR_FILE_NX_H
#define GX_SR_FILE_NX_H
#include "gx_sr_file.h"
#include <switch/services/fs.h>
typedef struct {
    FsFile *file;
    s64 size_reply;
    u64 read_reply;
} gx_srf_nx_borrow;
typedef struct gx_sr_file_nx {
    const struct gx_sr_file_nx *self;
    gx_sr_file core;
    gx_srf_nx_borrow borrowed;
} gx_sr_file_nx;
/* Caller supplies already-open authorized valid immutable read-only FsFile,
   stable same-owner throughout session. No inspection of its Service fields,
   no open/close/mount or account/path lookup. Init has no service call.
   Native nonzero Result/malformed output is uncertain for this contract:
   conservatively quarantine all owned buffers, borrowed FsFile and session;
   no inference of remote release or retry. Caller keeps FsFile/parent FS
   lifetime and manages them separately; local adapter retire never closes. */
bool gx_srf_nx_init(gx_sr_file_nx *s,FsFile *file,uint64_t expected);
gx_sr_backend_result gx_srf_nx_read(void *s,uint64_t off,void *stage,size_t bytes,size_t *actual);
gx_srf_result gx_srf_nx_stat(gx_sr_file_nx *s,gx_srf_stats *out);
gx_srf_result gx_srf_nx_retire(gx_sr_file_nx *s);
#endif
