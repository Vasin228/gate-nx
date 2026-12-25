#include "gx_audio_nx.h"
/* Link-only ordinary entry path, NEVER executed by this build.
   Numeric silence/impulse only, no game audio or music. */
static volatile bool qa_link_only_enable;
static const unsigned char own_silence[4]={0,0,0,0};
int main(void){
    if(!qa_link_only_enable)return 0; /* Default inert; linked calls retained. */
    if(!gx_audio_nx_init())return 1;
    if(gx_audio_nx_tick(false,true)==GX_AUD_READY)
        (void)gx_audio_nx_submit(own_silence,1);
    gx_audio_result st=gx_audio_nx_tick(false,false);
    return (st==GX_AUD_CLOSED&&gx_audio_nx_pending()==0)?0:2;
}
