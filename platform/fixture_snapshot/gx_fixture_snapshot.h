#ifndef GX_FIXTURE_SNAPSHOT_H
#define GX_FIXTURE_SNAPSHOT_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GX_FS_FIXTURE_NAME "gx-fixture-snapshot.bin"
#define GX_FS_MAX_BYTES 65536u

typedef enum gx_fs_result {
    GX_FS_SNAPSHOT_LOCAL_OK = 0,
    GX_FS_INVALID_ARGUMENT,
    GX_FS_NO_MEMORY,
    GX_FS_OPEN_REFUSED,
    GX_FS_READ_ERROR_LOCAL,
    GX_FS_LENGTH_MISMATCH_LOCAL,
    GX_FS_EOF_UNVERIFIED_LOCAL,
    GX_FS_CONTENT_MISMATCH_LOCAL,
    GX_FS_CLOSE_UNVERIFIED
} gx_fs_result;

/*
 * Synchronous verification of ONE project-owned, pre-existing generated file
 * in the caller's trusted, isolated working directory. No path input, no
 * writes, no working-directory changes. The caller provides valid readable
 * expected[bytes], writable dst[capacity] and keeps these spans and the working
 * directory stable for the complete call. Caller serializes mutations; this
 * routine neither authenticates the path nor proves file identity/immutability.
 *
 * bytes must be in [1, GX_FS_MAX_BYTES] with bytes+1 representable as
 * size_t, capacity >= bytes. Only local OK
 * writes exactly bytes to dst; all other results leave dst unchanged.
 * Expected data is compared before any destination write (overlap is allowed
 * when both caller spans are valid). No pointer is retained.
 *
 * A successful fopen owns exactly one local FILE stream until the one fclose
 * attempt. fclose==0 is local stdio retirement only, never confirmation of
 * remote/physical release. CLOSE_UNVERIFIED dominates prior results; there
 * is no second fclose or retry of that stream, and no destination publication.
 * The caller must not infer remote closure from ANY returned result.
 * No wall-clock deadline or interruption guarantee for stdio is provided.
 */
gx_fs_result gx_fs_snapshot(const void *expected, size_t bytes,
                            void *dst, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
