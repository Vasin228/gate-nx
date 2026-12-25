#include "gx_fixture_snapshot.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gx_fs_result gx_fs_snapshot(const void *expected, size_t bytes,
                            void *dst, size_t capacity)
{
    if (!expected || !dst || bytes == 0u || bytes > GX_FS_MAX_BYTES ||
        bytes == SIZE_MAX || capacity < bytes)
        return GX_FS_INVALID_ARGUMENT;

    /* One extra byte distinguishes an exact EOF from a longer input. */
    unsigned char *const stage = malloc(bytes + 1u);
    if (!stage)
        return GX_FS_NO_MEMORY;

    FILE *const file = fopen(GX_FS_FIXTURE_NAME, "rb");
    if (!file) {
        free(stage);
        return GX_FS_OPEN_REFUSED;
    }

    const size_t got = fread(stage, 1u, bytes + 1u, file);
    const int read_error = ferror(file);
    const int at_eof = feof(file);
    gx_fs_result result;
    if (read_error != 0)
        result = GX_FS_READ_ERROR_LOCAL;
    else if (got != bytes)
        result = GX_FS_LENGTH_MISMATCH_LOCAL;
    else if (at_eof == 0)
        result = GX_FS_EOF_UNVERIFIED_LOCAL;
    else if (memcmp(stage, expected, bytes) != 0)
        result = GX_FS_CONTENT_MISMATCH_LOCAL;
    else
        result = GX_FS_SNAPSHOT_LOCAL_OK;

    /* Never inspect or use file again, even when the close reports an error. */
    if (fclose(file) != 0)
        result = GX_FS_CLOSE_UNVERIFIED;

    if (result == GX_FS_SNAPSHOT_LOCAL_OK)
        memcpy(dst, stage, bytes);
    free(stage);
    return result;
}
