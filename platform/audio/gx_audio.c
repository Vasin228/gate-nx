#include "gx_audio.h"
#include <string.h>
_Static_assert(GX_AUDIO_MAX_FRAMES*GX_AUDIO_FRAME_BYTES==GX_AUDIO_PAGE,"frames");
_Static_assert(_Alignof(gx_audio)>=GX_AUDIO_PAGE,"alignment");
_Static_assert(offsetof(gx_audio,page)==0,"alignment");
static bool aligned(const gx_audio *s){return s&&((uintptr_t)s%GX_AUDIO_PAGE)==0;}
static bool valid(const gx_audio *s){return aligned(s)&&s->self==s;}
bool gx_audio_init(gx_audio *s,gx_audio_provider ops,void *ctx,uint32_t rate,uint32_t channels,uint32_t format){
    if(!aligned(s)||s->self||rate!=GX_AUDIO_RATE||channels!=GX_AUDIO_CHANNELS||format!=GX_AUDIO_PCM_S16LE||
       !ops.start||!ops.stop||!ops.flush||!ops.append||!ops.release||!ops.close)return false;
    memset(s,0,sizeof *s);s->self=s;s->ops=ops;s->ctx=ctx;s->phase=GX_AUD_STOPPED;return true;
}
static gx_audio_result fault(gx_audio *s){
    /* Permanent quarantine: best-effort cancellation only, no close, writes to PCM,
       release-based recycle or retry. A failed operation may have succeeded remotely. */
    s->phase=GX_AUD_QUARANTINE;s->shutdown=true;
    (void)s->ops.stop(s->ctx);(void)s->ops.flush(s->ctx);return GX_AUD_FAULT;
}
static bool drain(gx_audio *s){
    /* No wait API, bounded IPC calls. Observe at most SLOTS tokens, plus empty
       sentinel. Unexpected slot/duplicate or provider error quarantines. */
    for(unsigned i=0;i<=GX_AUDIO_SLOTS;i++){
        uint32_t slot=UINT32_MAX;int r=s->ops.release(s->ctx,&slot);
        if(r==0)return true;
        if(r!=1||slot>=GX_AUDIO_SLOTS||!(s->borrowed&(UINT32_C(1)<<slot)))return false;
        s->borrowed&=~(UINT32_C(1)<<slot);
    }
    return false;
}
gx_audio_result gx_audio_update(gx_audio *s,bool focused,bool suspended,bool running){
    if(!valid(s))return GX_AUD_REJECT;
    if(s->phase==GX_AUD_QUARANTINE)return GX_AUD_FAULT;
    if(s->phase==GX_AUD_TERMINAL)return GX_AUD_CLOSED;
    if(!running)s->shutdown=true;
    bool want=focused&&!suspended&&!s->shutdown;
    if(s->phase==GX_AUD_ACTIVE&&!want){
        if(!s->ops.stop(s->ctx))return fault(s);
        s->phase=GX_AUD_DRAIN;
        if(s->borrowed&&!s->ops.flush(s->ctx))return fault(s);
    }
    if(!drain(s))return fault(s);
    if(s->phase==GX_AUD_DRAIN&&!s->borrowed)s->phase=GX_AUD_STOPPED;
    if(s->phase==GX_AUD_STOPPED){
        if(s->shutdown){s->ops.close(s->ctx);s->phase=GX_AUD_TERMINAL;return GX_AUD_CLOSED;}
        if(want){if(!s->ops.start(s->ctx))return fault(s);s->phase=GX_AUD_ACTIVE;}
    }
    return s->phase==GX_AUD_ACTIVE?GX_AUD_READY:GX_AUD_WAIT;
}
static bool disjoint(const gx_audio *s,const void *p,size_t n){
    uintptr_t a=(uintptr_t)s,b=(uintptr_t)p;
    if(!p||a>UINTPTR_MAX-sizeof *s||b>UINTPTR_MAX-n)return false;
    return b+n<=a||a+sizeof *s<=b;
}
gx_audio_result gx_audio_submit(gx_audio *s,const void *pcm,size_t frames){
    if(!valid(s))return GX_AUD_REJECT;
    if(s->phase==GX_AUD_QUARANTINE)return GX_AUD_FAULT;
    if(s->phase==GX_AUD_TERMINAL)return GX_AUD_CLOSED;
    if(s->phase!=GX_AUD_ACTIVE)return GX_AUD_WAIT;
    if(!frames||frames>GX_AUDIO_MAX_FRAMES)return GX_AUD_REJECT;
    size_t bytes=frames*GX_AUDIO_FRAME_BYTES;
    if(!disjoint(s,pcm,bytes))return GX_AUD_REJECT;
    if(s->borrowed==((UINT32_C(1)<<GX_AUDIO_SLOTS)-1))return GX_AUD_WAIT;
    for(uint32_t i=0;i<GX_AUDIO_SLOTS;i++)if(!(s->borrowed&(UINT32_C(1)<<i))){
        memcpy(s->page[i],pcm,bytes);memset(s->page[i]+bytes,0,GX_AUDIO_PAGE-bytes);
        s->borrowed|=UINT32_C(1)<<i;
        if(!s->ops.append(s->ctx,i,s->page[i],bytes))return fault(s);
        return GX_AUD_SUBMITTED;
    }
    return fault(s);
}
uint32_t gx_audio_pending(const gx_audio *s){
    if(!valid(s))return 0;
    uint32_t n=0,m=s->borrowed;for(unsigned i=0;i<GX_AUDIO_SLOTS;i++)n+=(m>>i)&1U;return n;
}
