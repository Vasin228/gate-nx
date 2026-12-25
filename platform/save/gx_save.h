#ifndef GX_SAVE_H
#define GX_SAVE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { GX_SAVE_SLOTS=2, GX_SAVE_OWNER=64, GX_SAVE_HEADER=64,
       GX_SAVE_MAX=65536, GX_SAVE_DATA=128, GX_SAVE_EXTENT=GX_SAVE_DATA+GX_SAVE_MAX };
typedef enum { GX_SAVE_REJECT=0, GX_SAVE_OK, GX_SAVE_RECOVERED, GX_SAVE_EMPTY, GX_SAVE_CORRUPT,
               GX_SAVE_IO, GX_SAVE_UNCERTAIN, GX_SAVE_CAPACITY, GX_SAVE_EXHAUSTED,
               GX_SAVE_QUARANTINED } gx_save_result;
/* Synchronous exclusive own domain, no reentrancy. read exact. write_sync writes
   exact bytes, flushes and closes; false may indicate partial write or committed
   bytes. commit after all files closed. No resize, delete, rename. */
typedef struct {
    bool (*read)(void *ctx,unsigned slot,size_t off,void *dst,size_t bytes);
    bool (*write_sync)(void *ctx,unsigned slot,size_t off,const void *src,size_t bytes);
    bool (*commit)(void *ctx);
} gx_save_provider;
typedef struct gx_save {
    const struct gx_save *self;
    gx_save_provider ops;
    void *ctx;
    uint8_t domain[16];
    bool formatted,quarantined,fresh;
    unsigned char scratch[GX_SAVE_MAX],stage[GX_SAVE_MAX];
} gx_save;
/* Stable zero-initialized object; caller lends exclusive dedicated fixed-size
   two-slot domain. fresh=true ONLY after creating both files in a new empty own
   domain, never for existing files. 16-byte nonzero opaque domain identity.
   On uncertain mutation, never reuse; remount/reopen with fresh context. */
bool gx_save_init(gx_save *s,gx_save_provider ops,void *ctx,const uint8_t domain[16],bool fresh);
gx_save_result gx_save_format_fresh(gx_save *s);
/* load outputs unchanged unless OK/RECOVERED. cap<=MAX, dst, length and
   generation must be disjoint owned valid ranges, dst may be NULL iff cap=0. */
gx_save_result gx_save_load(gx_save *s,void *dst,size_t cap,size_t *length,uint64_t *generation);
/* src length 0..MAX, stable disjoint readable bytes, NULL allowed only at 0.
   generation is updated only on success and must be disjoint from src/object. */
gx_save_result gx_save_store(gx_save *s,const void *src,size_t length,uint64_t *generation);
uint32_t gx_save_crc32(const void *src,size_t length);
#endif
