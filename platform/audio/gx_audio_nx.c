#include "gx_audio_nx.h"
#include <switch.h>
#include <string.h>
static gx_audio own;
static AudioOutBuffer desc[GX_AUDIO_SLOTS];
static bool attempted,initialized,last_suspend=true,last_running=true;
static bool start(void *ctx){(void)ctx;return R_SUCCEEDED(audoutStartAudioOut());}
static bool stop(void *ctx){(void)ctx;return R_SUCCEEDED(audoutStopAudioOut());}
static bool flush(void *ctx){(void)ctx;bool flushed=false;return R_SUCCEEDED(audoutFlushAudioOutBuffers(&flushed));}
static bool append(void *ctx,uint32_t slot,const void *page,size_t bytes){
    (void)ctx;
    if(slot>=GX_AUDIO_SLOTS||page!=own.page[slot]||((uintptr_t)page%GX_AUDIO_PAGE)||!bytes||
       bytes>GX_AUDIO_PAGE||bytes%GX_AUDIO_FRAME_BYTES)return false;
    AudioOutBuffer *d=&desc[slot];memset(d,0,sizeof *d);
    d->buffer=(void*)page;d->buffer_size=GX_AUDIO_PAGE;d->data_size=bytes;
    armDCacheFlush((void*)page,GX_AUDIO_PAGE); /* Own PCM page only. */
    return R_SUCCEEDED(audoutAppendAudioOutBuffer(d));
}
static int release(void *ctx,uint32_t *slot){
    (void)ctx;AudioOutBuffer *d=NULL;u32 count=0;
    if(R_FAILED(audoutGetReleasedAudioOutBuffer(&d,&count)))return -1;
    if(count==0)return d==NULL?0:-1;
    if(count!=1||!d)return -1;
    for(uint32_t i=0;i<GX_AUDIO_SLOTS;i++)if(d==&desc[i]){*slot=i;return 1;}
    return -1;
}
static void close_service(void *ctx){(void)ctx;audoutExit();}
bool gx_audio_nx_init(void){
    if(attempted||appletGetAppletType()!=AppletType_Application||!hosversionAtLeast(4,0,0))return false;
    attempted=true;
    if(R_FAILED(audoutInitialize()))return false;
    AudioOutState state=AudioOutState_Started;
    if(audoutGetSampleRate()!=GX_AUDIO_RATE||audoutGetChannelCount()!=GX_AUDIO_CHANNELS||
       audoutGetPcmFormat()!=PcmFormat_Int16||R_FAILED(audoutGetAudioOutState(&state))||state!=AudioOutState_Stopped){
        /* No own buffers submitted; don't modify existing output state on rejection. */
        audoutExit();return false;
    }
    gx_audio_provider ops={start,stop,flush,append,release,close_service};
    initialized=gx_audio_init(&own,ops,NULL,GX_AUDIO_RATE,GX_AUDIO_CHANNELS,GX_AUDIO_PCM_S16LE);
    if(!initialized)audoutExit();
    return initialized;
}
gx_audio_result gx_audio_nx_tick(bool suspended,bool running){
    if(!initialized)return GX_AUD_REJECT;
    last_suspend=suspended;last_running=running;
    return gx_audio_update(&own,appletGetFocusState()==AppletFocusState_InFocus,suspended,running);
}
gx_audio_result gx_audio_nx_submit(const void *pcm,size_t frames){
    if(!initialized)return GX_AUD_REJECT;
    /* Recheck focus on submit. Don't silently restart from STOPPED: lifecycle
       changes and release processing are driven by caller tick. */
    if(last_suspend||!last_running||appletGetFocusState()!=AppletFocusState_InFocus)
        return gx_audio_update(&own,false,last_suspend,last_running);
    return gx_audio_submit(&own,pcm,frames);
}
uint32_t gx_audio_nx_pending(void){return initialized?gx_audio_pending(&own):0;}
