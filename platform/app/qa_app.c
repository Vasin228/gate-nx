#include "gx_app.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    gx_input_state input;
    gx_audio audio;
    gx_save save;
    gx_input_raw raw;
    unsigned char fs[2][GX_SAVE_EXTENT],durable[2][GX_SAVE_EXTENT];
    unsigned char borrowed[GX_AUDIO_SLOTS][GX_AUDIO_PAGE];
    unsigned mask,release,ic,ip,ix,ai,at,as,ap,so,sl,ss,stops,flushes,ac,immut;
    bool ilive,astarted,aclosed,fresh,fail_iinit,fail_ainit,fail_ipoll,fail_aappend,fail_commit,fail_save_open;
    bool fail_after,stale_after_tick;
} fake;
static const uint8_t ID[16]={1,2,3};
static const gx_input_config CFG=GX_INPUT_DEFAULT_CONFIG;
static gx_app app;
static fake f;
static unsigned char pcm[GX_AUDIO_PAGE],buf[GX_SAVE_MAX],saved[GX_SAVE_MAX];
static void check_audio(fake *x){
    for(unsigned i=0;i<GX_AUDIO_SLOTS;i++)if(x->mask&(1U<<i)){
        assert(!memcmp(x->audio.page[i],x->borrowed[i],GX_AUDIO_PAGE));x->immut++;
    }
}
static bool aud_start(void *p){fake *x=p;check_audio(x);assert(!x->astarted&&!x->mask&&!x->aclosed);x->astarted=true;return true;}
static bool aud_stop(void *p){fake *x=p;check_audio(x);x->stops++;x->astarted=false;return true;}
static bool aud_flush(void *p){fake *x=p;check_audio(x);x->flushes++;return true;}
static bool aud_append(void *p,uint32_t slot,const void *page,size_t bytes){
    fake *x=p;check_audio(x);assert(x->astarted&&slot<4&&!(x->mask&(1U<<slot))&&page==x->audio.page[slot]&&bytes&&bytes<=GX_AUDIO_PAGE);
    memcpy(x->borrowed[slot],page,GX_AUDIO_PAGE);x->mask|=1U<<slot;return !x->fail_aappend;
}
static int aud_release(void *p,uint32_t *slot){
    fake *x=p;check_audio(x);
    for(unsigned i=0;i<4;i++)if(x->mask&x->release&(1U<<i)){x->mask&=~(1U<<i);x->release&=~(1U<<i);*slot=i;return 1;}
    return 0;
}
static void aud_close(void *p){fake *x=p;assert(!x->astarted&&!x->mask&&!x->aclosed);x->aclosed=true;x->ac++;}
static const gx_audio_provider AUD={aud_start,aud_stop,aud_flush,aud_append,aud_release,aud_close};
static bool fs_read(void *p,unsigned slot,size_t off,void *dst,size_t n){
    fake *x=p;assert(slot<2&&n&&off<=GX_SAVE_EXTENT&&n<=GX_SAVE_EXTENT-off);memcpy(dst,x->fs[slot]+off,n);return true;
}
static bool fs_write(void *p,unsigned slot,size_t off,const void *src,size_t n){
    fake *x=p;assert(slot<2&&n&&off<=GX_SAVE_EXTENT&&n<=GX_SAVE_EXTENT-off);memcpy(x->fs[slot]+off,src,n);return true;
}
static bool fs_commit(void *p){fake *x=p;if(!x->fail_commit||x->fail_after)memcpy(x->durable,x->fs,sizeof x->fs);return !x->fail_commit;}
static const gx_save_provider FS={fs_read,fs_write,fs_commit};
static gx_input_status iinit(void *p,gx_input_config c){fake *x=p;x->ic++;if(x->fail_iinit)return GX_INPUT_BAD_CONFIG;gx_input_status r=gx_input_init(&x->input,c);x->ilive=r==GX_INPUT_OK;return r;}
static gx_input_status ipoll(void *p,uint64_t frame,bool suspended,gx_input_frame *out){
    fake *x=p;assert(x->ilive);x->ip++;if(x->fail_ipoll)return GX_INPUT_BAD_ARG;
    gx_input_raw raw=x->raw;raw.suspended|=suspended;return gx_input_update(&x->input,frame,&raw,out);
}
static void iclose(void *p){fake *x=p;assert(x->ilive);x->ilive=false;x->ix++;}
static bool current(void *p){return ((fake*)p)->fresh;}
static bool ainit(void *p){fake *x=p;x->ai++;return !x->fail_ainit&&gx_audio_init(&x->audio,AUD,x,48000,2,GX_AUDIO_PCM_S16LE);}
static gx_audio_result atick(void *p,bool suspended,bool running){fake *x=p;x->at++;gx_audio_result r=gx_audio_update(&x->audio,suspended?false:true,suspended,running);if(x->stale_after_tick){x->fresh=false;x->stale_after_tick=false;}return r;}
static gx_audio_result asubmit(void *p,const void *data,size_t n){fake *x=p;x->as++;return gx_audio_submit(&x->audio,data,n);}
static uint32_t apending(void *p){fake *x=p;x->ap++;return gx_audio_pending(&x->audio);}
static gx_save_result sopen(void *p){
    fake *x=p;x->so++;if(x->fail_save_open)return GX_SAVE_CORRUPT;
    if(!gx_save_init(&x->save,FS,x,ID,false))return GX_SAVE_REJECT;
    size_t n=0;uint64_t g=0;gx_save_result r=gx_save_load(&x->save,NULL,0,&n,&g);
    return r==GX_SAVE_CAPACITY||r==GX_SAVE_OK||r==GX_SAVE_EMPTY||r==GX_SAVE_RECOVERED?GX_SAVE_OK:r;
}
static gx_save_result sload(void *p,void *dst,size_t c,size_t *n,uint64_t *g){fake *x=p;x->sl++;return gx_save_load(&x->save,dst,c,n,g);}
static gx_save_result sstore(void *p,const void *src,size_t n,uint64_t *g){fake *x=p;x->ss++;return gx_save_store(&x->save,src,n,g);}
static const gx_app_provider OPS={iinit,ipoll,iclose,current,ainit,atick,asubmit,apending,sopen,sload,sstore};
static void reset(void){
    memset(&app,0,sizeof app);memset(&f,0,sizeof f);
    /* Own synthetic provisioning outside app, not an actual FS or runtime write. */
    assert(gx_save_init(&f.save,FS,&f,ID,true));assert(gx_save_format_fresh(&f.save)==GX_SAVE_OK);memset(&f.save,0,sizeof f.save);
    f.raw.running=true;f.raw.focused=true;f.raw.connected=true;f.raw.sources=GX_INPUT_SOURCE_NO1;f.raw.style=1;f.fresh=true;
    memset(pcm,0,sizeof pcm);pcm[0]=1;pcm[1]=0x7f;pcm[3]=0x80; /* Numeric impulse, no playback. */
}
static gx_app_result step(uint64_t frame,bool suspend,gx_app_frame *out){
    unsigned before=f.ip;gx_app_result r=gx_app_step(&app,frame,suspend,out);assert(f.ip==before+1);return r;
}
static void lifecycle(void){
    reset();gx_app_frame y={0};uint64_t g=0;size_t n=0;
    assert(gx_app_start(&app,OPS,&f,CFG,true)==GX_APP_FRAME);assert(f.ic==1&&f.ai==1&&!f.ip&&!f.so);
    assert(gx_app_submit(&app,0,pcm,1)==GX_AUD_WAIT);assert(gx_app_store(&app,0,buf,1,&g)==GX_SAVE_REJECT);
    f.raw.focused=false;assert(step(0,false,&y)==GX_APP_FRAME&&!y.gate&&y.save==GX_APP_SAVE_PENDING&&!f.so);
    f.raw.focused=true;assert(step(1,false,&y)==GX_APP_FRAME&&y.gate&&y.save==GX_APP_SAVE_READY&&f.so==1);
    assert(gx_app_step(&app,1,false,&y)==GX_APP_REJECT&&f.ip==2);
    assert(gx_app_step(&app,2,false,(gx_app_frame*)&app)==GX_APP_REJECT&&f.ip==2);
    assert(gx_app_submit(&app,0,pcm,1)==GX_AUD_WAIT);
    assert(gx_app_submit(&app,1,pcm,1)==GX_AUD_SUBMITTED);
    assert(gx_app_submit(&app,1,pcm,2)==GX_AUD_SUBMITTED);
    memset(buf,0x33,32);assert(gx_app_store(&app,1,buf,32,&g)==GX_SAVE_OK&&g==1&&f.ss==1);
    memset(saved,0,32);assert(gx_app_load(&app,1,saved,32,&n,&g)==GX_SAVE_OK&&n==32&&!memcmp(buf,saved,32));
    f.fresh=false;assert(gx_app_store(&app,1,buf,32,&g)==GX_SAVE_REJECT&&f.ss==1);
    assert(gx_app_submit(&app,1,pcm,1)==GX_AUD_WAIT);
    f.fresh=true;f.raw.focused=false;assert(step(2,false,&y)==GX_APP_FRAME&&!y.gate&&y.audio==GX_AUD_WAIT&&y.audio_pending==2);
    assert(f.stops==1&&f.flushes==1&&f.mask==3);check_audio(&f);
    f.raw.focused=true;assert(step(3,false,&y)==GX_APP_FRAME&&y.gate&&y.audio==GX_AUD_WAIT);
    assert(gx_app_submit(&app,3,pcm,1)==GX_AUD_WAIT);
    f.release=15;f.raw.connected=false;f.raw.sources=0;f.raw.style=0;
    assert(step(4,false,&y)==GX_APP_FRAME&&y.gate&&!y.input.active&&y.audio==GX_AUD_READY); /* No controller != app inactive. */
    assert(gx_app_submit(&app,4,pcm,1)==GX_AUD_SUBMITTED);
    f.fail_commit=true;g=123;assert(gx_app_store(&app,4,buf,1,&g)==GX_SAVE_UNCERTAIN&&g==123);
    unsigned stores=f.ss,loads=f.sl;assert(gx_app_store(&app,4,buf,1,&g)==GX_SAVE_QUARANTINED&&f.ss==stores);
    assert(gx_app_load(&app,4,saved,32,&n,&g)==GX_SAVE_QUARANTINED&&f.sl==loads);
    assert(step(5,true,&y)==GX_APP_FRAME&&!y.gate&&y.save==GX_APP_SAVE_QUARANTINE);
    assert(gx_app_submit(&app,5,pcm,1)==GX_AUD_WAIT);
    f.raw.running=false;assert(step(6,false,&y)==GX_APP_DRAINING&&!y.gate&&f.ix==0);
    unsigned polls=f.ip;assert(gx_app_shutdown(&app)==GX_APP_DRAINING&&f.ip==polls);
    assert(gx_app_step(&app,7,false,&y)==GX_APP_DRAINING&&f.ip==polls);
    f.release=15;assert(gx_app_shutdown(&app)==GX_APP_DONE&&f.ip==polls&&f.ix==1&&f.ac==1&&!f.mask);
    unsigned ticks=f.at;assert(gx_app_shutdown(&app)==GX_APP_DONE&&f.at==ticks&&f.ix==1);
    assert(gx_app_submit(&app,6,pcm,1)==GX_AUD_CLOSED&&f.ss==stores);
}
static void failure(void){
    gx_app_frame y={0};uint64_t g=77;size_t n=55;
    reset();f.fail_iinit=true;assert(gx_app_start(&app,OPS,&f,CFG,true)==GX_APP_FAILED&&!f.ai&&!f.ix);
    reset();f.fail_ainit=true;assert(gx_app_start(&app,OPS,&f,CFG,true)==GX_APP_FAILED&&f.ix==1&&!f.at&&!f.so);
    reset();f.fail_save_open=true;assert(gx_app_start(&app,OPS,&f,CFG,true)==GX_APP_FRAME);
    assert(step(0,false,&y)==GX_APP_FRAME&&y.save==GX_APP_SAVE_REFUSED&&f.so==1&&y.gate);
    assert(gx_app_load(&app,0,buf,1,&n,&g)==GX_SAVE_REJECT&&n==55&&g==77&&!f.sl);
    assert(step(1,false,&y)==GX_APP_FRAME&&f.so==1);
    assert(gx_app_shutdown(&app)==GX_APP_DONE&&f.ix==1);
    reset();assert(gx_app_start(&app,OPS,&f,CFG,false)==GX_APP_FRAME);
    f.stale_after_tick=true;assert(step(0,false,&y)==GX_APP_FRAME&&!y.gate&&y.audio==GX_AUD_WAIT&&f.at==2&&!f.so);
    f.fresh=true;assert(step(1,false,&y)==GX_APP_FRAME&&y.gate);
    assert(gx_app_submit(&app,1,pcm,1)==GX_AUD_SUBMITTED);f.fail_ipoll=true;assert(step(2,false,&y)==GX_APP_DRAINING&&!y.gate&&f.ix==0);
    f.release=15;assert(gx_app_shutdown(&app)==GX_APP_FAILED&&f.ix==1&&f.ac==1&&!app.audio_retained);
    reset();assert(gx_app_start(&app,OPS,&f,CFG,true)==GX_APP_FRAME);assert(step(0,false,&y)==GX_APP_FRAME);
    f.fail_aappend=true;assert(gx_app_submit(&app,0,pcm,1)==GX_AUD_FAULT&&app.audio_retained&&f.mask==1&&f.ix==1&&!f.ac);
    unsigned ticks=f.at;assert(gx_app_shutdown(&app)==GX_APP_FAILED&&f.at==ticks&&f.mask==1);check_audio(&f);
    reset();assert(gx_app_start(&app,OPS,&f,CFG,false)==GX_APP_FRAME);assert(step(UINT64_MAX,false,&y)==GX_APP_FRAME&&y.gate);
    assert(gx_app_submit(&app,UINT64_MAX,pcm,1)==GX_AUD_SUBMITTED);assert(gx_app_step(&app,0,false,&y)==GX_APP_REJECT);
    assert(gx_app_shutdown(&app)==GX_APP_DRAINING);f.release=15;assert(gx_app_shutdown(&app)==GX_APP_DONE&&f.ix==1);
}
static uint32_t rnd=0x994d4a0b;
static uint32_t next(void){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;return rnd;}
static void mixed(void){
    unsigned frames=0,writes=0,submits=0,waits=0,checks=0;
    for(unsigned session=0;session<64;session++){
        reset();assert(gx_app_start(&app,OPS,&f,CFG,true)==GX_APP_FRAME);
        uint64_t gen=0;gx_app_frame y={0};
        for(uint64_t i=0;i<512;i++){
            uint32_t r=next();f.raw.focused=(r&7)!=0;f.raw.connected=(r&0x18)!=0;f.raw.sources=f.raw.connected?1:0;f.raw.style=f.raw.connected?1:0;
            f.raw.held=(r>>10)&GX_INPUT_BUTTON_MASK;f.release|=(r>>24)&15;f.fresh=(r&0x80)!=0;
            bool suspend=(r&0x60)==0;assert(step(i,suspend,&y)==GX_APP_FRAME);
            bool gate=f.raw.focused&&!suspend&&f.fresh;assert(y.gate==gate);frames++;
            gx_audio_result a=gx_app_submit(&app,i,pcm,1+r%32);
            assert(a==GX_AUD_SUBMITTED||a==GX_AUD_WAIT);assert(gate||a==GX_AUD_WAIT);
            if(a==GX_AUD_SUBMITTED)submits++;else waits++;
            if((i%16)==0){
                memset(buf,(unsigned char)r,16);
                gx_save_result q=gx_app_store(&app,i,buf,16,&gen);
                assert(q==(gate?GX_SAVE_OK:GX_SAVE_REJECT));
                if(gate){writes++;size_t n=0;uint64_t g=0;assert(gx_app_load(&app,i,saved,16,&n,&g)==GX_SAVE_OK&&g==gen&&n==16&&!memcmp(buf,saved,16));}
            }
        }
        gx_app_result end=gx_app_shutdown(&app);assert(end==GX_APP_DRAINING||end==GX_APP_DONE);f.release=15;
        assert(gx_app_shutdown(&app)==GX_APP_DONE&&f.ip==512&&f.ix==1&&f.ac==1&&!f.mask);checks+=f.immut;
    }
    printf("mixed frames=%u save writes=%u submitted=%u waits=%u immutable page checks=%u\n",frames,writes,submits,waits,checks);
}
int main(void){lifecycle();failure();mixed();puts("PASS own application coordinator with actual portable HID/audio/save cores");return 0;}
