#ifndef GX_AUDIO_H
#define GX_AUDIO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Own little-endian interleaved signed PCM16 stereo, 48 kHz; no mixer/resampler.
   Four page-aligned slots, each 1024 frames (4096 bytes); max 85.33 ms queued. */
enum { GX_AUDIO_SLOTS=4, GX_AUDIO_PAGE=4096, GX_AUDIO_FRAME_BYTES=4,
       GX_AUDIO_MAX_FRAMES=1024, GX_AUDIO_RATE=48000, GX_AUDIO_CHANNELS=2,
       GX_AUDIO_PCM_S16LE=1 };
typedef enum { GX_AUD_REJECT=0, GX_AUD_READY, GX_AUD_WAIT, GX_AUD_CLOSED,
               GX_AUD_FAULT, GX_AUD_SUBMITTED } gx_audio_result;
typedef enum { GX_AUD_NEW=0, GX_AUD_STOPPED, GX_AUD_ACTIVE, GX_AUD_DRAIN,
               GX_AUD_TERMINAL, GX_AUD_QUARANTINE } gx_audio_phase;
/* Provider calls are synchronous, owner-thread-only, no reentrancy. append borrows
   slot data until release identifies exactly one returned slot. Failed append is
   ambiguous: retain all storage. release: 0=no token, 1=one slot, -1=error.
   flush success never implies release. close only after STOP and no borrowed slots. */
typedef struct {
    bool (*start)(void *ctx);
    bool (*stop)(void *ctx);
    bool (*flush)(void *ctx);
    bool (*append)(void *ctx, uint32_t slot, const void *page, size_t bytes);
    int (*release)(void *ctx, uint32_t *slot);
    void (*close)(void *ctx);
} gx_audio_provider;
typedef struct gx_audio {
    _Alignas(GX_AUDIO_PAGE) unsigned char page[GX_AUDIO_SLOTS][GX_AUDIO_PAGE];
    const struct gx_audio *self;
    gx_audio_provider ops;
    void *ctx;
    gx_audio_phase phase;
    uint32_t borrowed;
    bool shutdown;
} gx_audio;
/* Stable zero-initialized, page-aligned own object, exclusive owner thread.
   It must outlive the provider; never move, re-init or mutate directly.
   On QUARANTINE never free or reuse, even after shutdown. */
bool gx_audio_init(gx_audio *s, gx_audio_provider ops, void *ctx,
                   uint32_t rate, uint32_t channels, uint32_t format);
gx_audio_result gx_audio_update(gx_audio *s, bool focused, bool suspended, bool running);
/* Copies frames immediately; accepts only active, valid disjoint sample bytes.
   Until next update, caller must ensure focus lifecycle has not changed. */
gx_audio_result gx_audio_submit(gx_audio *s, const void *pcm, size_t frames);
uint32_t gx_audio_pending(const gx_audio *s);
#endif
