#ifndef GX_PARTS_H
#define GX_PARTS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
enum { GX_PART_NAME_MAX=120,GX_PARTS_MAX=8,GX_PART_HANDLES=4,GX_PART_READ_MAX=65536 };
typedef enum { GX_PART_REJECT=0,GX_PART_OK,GX_PART_EOF,GX_PART_SHORT,GX_PART_CANCELLED,GX_PART_RANGE,
               GX_PART_STALE,GX_PART_CAPACITY,GX_PART_IO,GX_PART_MISMATCH,GX_PART_BUSY,GX_PART_STOPPED } gx_part_result;
typedef struct {const char *name;size_t name_bytes;uint64_t length;} gx_part_spec;
typedef struct {uint64_t domain,serial;uint32_t slot;} gx_part_handle;
/* Stable independent cancellation flag; only request() may run concurrently
   with read, flag must outlive read. Initialize/reset only when no read active.
   No interrupt of an in-flight IPC; cooperative checks before/after each call. */
typedef struct {atomic_bool requested;} gx_part_cancel;
void gx_part_cancel_init(gx_part_cancel *c);
void gx_part_cancel_request(gx_part_cancel *c);
typedef struct {
    bool (*open)(void *ctx,unsigned handle_slot,unsigned part_index,const char *name);
    bool (*size)(void *ctx,unsigned handle_slot,unsigned part_index,uint64_t *size);
    bool (*read)(void *ctx,unsigned handle_slot,unsigned part_index,uint64_t off,void *dst,size_t bytes,size_t *actual);
    void (*close)(void *ctx,unsigned handle_slot,unsigned part_index);
} gx_part_provider;
typedef struct {bool live;uint64_t serial;unsigned opened;} gx_part_lease;
typedef struct gx_parts {
    const struct gx_parts *self;
    gx_part_provider ops;void *ctx;uint64_t domain,total,next_serial;
    unsigned count;bool busy,stopped;
    char name[GX_PARTS_MAX][GX_PART_NAME_MAX+1];uint64_t length[GX_PARTS_MAX];
    gx_part_lease lease[GX_PART_HANDLES];
    unsigned char scratch[GX_PART_READ_MAX];
} gx_parts;
/* Explicit lowercase ASCII relative path subset; 1..120 bytes, slash-separated
   nonempty components beginning [a-z0-9], remaining [a-z0-9_.-], final char
   not '.'; no NUL, ':' '\\', absolute path, dot components or duplicate names.
   No path lookup is exposed after initialization. */
bool gx_parts_name_ok(const char *name,size_t bytes);
/* Stable zeroed same-owner object; exclusive authorized immutable provider.
   domain nonzero unique per live capability context (caller responsibility;
   never reuse domain between contexts); per-context serial monotonic no wrap.
   Paths copied, each physical size <=INT64_MAX; logical sum checked u64.
   Valid caller-owned typed/aligned storage, no alias to provider handles/state.
   No storage writes, dynamic allocation, mounts or deletion. */
bool gx_parts_init(gx_parts *s,gx_part_provider ops,void *ctx,uint64_t domain,const gx_part_spec *parts,unsigned count);
gx_part_result gx_parts_open(gx_parts *s,gx_part_handle *out);
gx_part_result gx_parts_size(gx_parts *s,gx_part_handle h,uint64_t *out);
/* Logical read_at, max64KiB. Logical end may return EOF and exact prefix,
   including zero bytes. Physical short/size mismatch/error/cancel → output
   and got unchanged (staged). bytes=0 at valid offset returns OK/got=0.
   Offset>logical size refuses. Read may block inside synchronous provider.
   No concurrent pool operations/reentrancy; only cancel request concurrently. */
gx_part_result gx_parts_read(gx_parts *s,gx_part_handle h,uint64_t off,void *dst,size_t bytes,size_t *got,const gx_part_cancel *cancel);
gx_part_result gx_parts_close(gx_parts *s,gx_part_handle h);
/* Refuses live leases or busy operation; caller owns underlying FS lifetime. */
gx_part_result gx_parts_shutdown(gx_parts *s);
#endif
