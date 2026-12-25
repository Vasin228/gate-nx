#include "gx_audio.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    gx_audio *owner;
    unsigned char snapshot[GX_AUDIO_SLOTS][GX_AUDIO_PAGE];
    const void *ptr[GX_AUDIO_SLOTS];size_t bytes[GX_AUDIO_SLOTS];
    unsigned borrowed,ready,starts,stops,flushes,appends,releases,closes,checks;
    bool started,closed;
    bool fail_start,fail_stop,fail_flush,fail_append,fail_release,bad_slot,duplicate;
} fake;
static void check(fake *f){
    for(unsigned i=0;i<GX_AUDIO_SLOTS;i++)if(f->borrowed&(1U<<i)){
        assert(f->ptr[i]==f->owner->page[i]);
        assert(!memcmp(f->snapshot[i],f->ptr[i],GX_AUDIO_PAGE));f->checks++;
    }
}
static bool start(void *p){fake *f=p;check(f);f->starts++;assert(!f->closed&&!f->started&&!f->borrowed);if(f->fail_start)return false;f->started=true;return true;}
static bool stop(void *p){fake *f=p;check(f);f->stops++;if(f->fail_stop)return false;f->started=false;return true;}
static bool flush(void *p){fake *f=p;check(f);f->flushes++;return !f->fail_flush;}
static bool append(void *p,uint32_t i,const void *page,size_t bytes){
    fake *f=p;check(f);assert(f->started&&!f->closed&&i<GX_AUDIO_SLOTS&&!(f->borrowed&(1U<<i)));
    assert(page==f->owner->page[i]&&((uintptr_t)page%GX_AUDIO_PAGE)==0&&bytes&&bytes<=GX_AUDIO_PAGE&&bytes%4==0);
    memcpy(f->snapshot[i],page,GX_AUDIO_PAGE);
    for(size_t j=bytes;j<GX_AUDIO_PAGE;j++)assert(f->snapshot[i][j]==0);
    f->ptr[i]=page;f->bytes[i]=bytes;f->borrowed|=1U<<i;f->appends++;
    return !f->fail_append; /* Remote side accepted even on simulated failure. */
}
static int release(void *p,uint32_t *slot){
    fake *f=p;check(f);assert(!f->closed);if(f->fail_release)return -1;
    if(f->bad_slot){*slot=UINT32_MAX;return 1;}
    if(f->duplicate){*slot=0;return 1;}
    unsigned eligible=f->ready&f->borrowed;
    if(!eligible)return 0;
    for(int i=GX_AUDIO_SLOTS-1;i>=0;i--)if(eligible&(1U<<i)){
        f->ready&=~(1U<<i);f->borrowed&=~(1U<<i);f->releases++;*slot=(uint32_t)i;return 1;
    }
    return -1;
}
static void close_service(void *p){fake *f=p;check(f);assert(!f->started&&!f->borrowed&&!f->closed);f->closes++;f->closed=true;}
static const gx_audio_provider OPS={start,stop,flush,append,release,close_service};
static gx_audio obj[24];
static fake fixtures[24];
static void init(unsigned i){
    fake *f=&fixtures[i];f->owner=&obj[i];assert(gx_audio_init(&obj[i],OPS,f,48000,2,GX_AUDIO_PCM_S16LE));
    assert(!gx_audio_init(&obj[i],OPS,f,48000,2,GX_AUDIO_PCM_S16LE));assert(gx_audio_pending(&obj[i])==0);
}
static unsigned char pcm[GX_AUDIO_PAGE];
static void pulse(unsigned n){memset(pcm,0,sizeof pcm);pcm[0]=(unsigned char)n;pcm[1]=0x7f;pcm[2]=0x00;pcm[3]=0x80;}
static void fixed(void){
    gx_audio *s=&obj[0];fake *f=&fixtures[0];f->owner=s;
    assert(!gx_audio_init(s,OPS,f,44100,2,GX_AUDIO_PCM_S16LE));assert(!gx_audio_init(s,OPS,f,48000,1,GX_AUDIO_PCM_S16LE));
    assert(!gx_audio_init(s,OPS,f,48000,2,0));gx_audio_provider bad=OPS;bad.release=NULL;assert(!gx_audio_init(s,bad,f,48000,2,GX_AUDIO_PCM_S16LE));
    assert(gx_audio_update(s,true,false,true)==GX_AUD_REJECT);assert(gx_audio_submit(s,pcm,1)==GX_AUD_REJECT);
    init(0);assert(gx_audio_update(s,false,false,true)==GX_AUD_WAIT);
    assert(gx_audio_submit(s,pcm,1)==GX_AUD_WAIT);assert(gx_audio_update(s,true,true,true)==GX_AUD_WAIT);
    assert(gx_audio_update(s,true,false,true)==GX_AUD_READY);
    assert(gx_audio_submit(s,NULL,1)==GX_AUD_REJECT);
    assert(gx_audio_submit(s,pcm,0)==GX_AUD_REJECT);assert(gx_audio_submit(s,pcm,SIZE_MAX)==GX_AUD_REJECT);
    assert(gx_audio_submit(s,pcm,GX_AUDIO_MAX_FRAMES+1)==GX_AUD_REJECT);
    assert(gx_audio_submit(s,s->page[0],1)==GX_AUD_REJECT);
    for(unsigned i=0;i<GX_AUDIO_SLOTS;i++){
        pulse(i);size_t n=i==3?GX_AUDIO_MAX_FRAMES:i+1;
        assert(gx_audio_submit(s,pcm,n)==GX_AUD_SUBMITTED);assert(!memcmp(f->snapshot[i],pcm,n*4));
    }
    memset(pcm,0,sizeof pcm);check(f);assert(gx_audio_pending(s)==GX_AUDIO_SLOTS);assert(gx_audio_submit(s,pcm,9)==GX_AUD_WAIT);
    f->ready=1U<<2;assert(gx_audio_update(s,true,false,true)==GX_AUD_READY);
    assert(gx_audio_pending(s)==3);pulse(73);assert(gx_audio_submit(s,pcm,1)==GX_AUD_SUBMITTED);assert(f->snapshot[2][0]==73);
    assert(gx_audio_update(s,false,false,true)==GX_AUD_WAIT);assert(f->stops==1&&f->flushes==1&&gx_audio_pending(s)==4);
    assert(gx_audio_update(s,true,false,true)==GX_AUD_WAIT);assert(f->starts==1);
    f->ready=0x5;assert(gx_audio_update(s,true,false,true)==GX_AUD_WAIT);assert(gx_audio_pending(s)==2);
    f->ready=0xa;assert(gx_audio_update(s,true,false,true)==GX_AUD_READY);assert(f->starts==2);
    memset(pcm,0,sizeof pcm);assert(gx_audio_submit(s,pcm,1)==GX_AUD_SUBMITTED);
    assert(gx_audio_update(s,true,false,false)==GX_AUD_WAIT);assert(f->stops==2&&f->flushes==2&&!f->closes);
    assert(gx_audio_update(s,true,false,true)==GX_AUD_WAIT);assert(gx_audio_submit(s,pcm,1)==GX_AUD_WAIT);
    f->ready=0xf;assert(gx_audio_update(s,true,false,true)==GX_AUD_CLOSED);assert(f->closes==1);
    assert(gx_audio_update(s,true,false,true)==GX_AUD_CLOSED);assert(gx_audio_submit(s,pcm,1)==GX_AUD_CLOSED);assert(f->closes==1);
    obj[1]=obj[0];assert(gx_audio_update(&obj[1],true,false,true)==GX_AUD_REJECT);
}
static void quarantine(unsigned i,unsigned kind){
    gx_audio *s=&obj[i];fake *f=&fixtures[i];init(i);
    if(kind==0)f->fail_start=true;
    gx_audio_result r=gx_audio_update(s,true,false,true);
    if(kind!=0){
        assert(r==GX_AUD_READY);
        if(kind==1)f->fail_append=true;
        pulse(i);r=gx_audio_submit(s,pcm,1);
        if(kind!=1){
            assert(r==GX_AUD_SUBMITTED);
            if(kind==2)f->fail_stop=true;
            if(kind==3)f->fail_flush=true;
            if(kind==4)f->fail_release=true;
            if(kind==5)f->bad_slot=true;
            if(kind==6)f->duplicate=true; /* first consumes slot 0; second is rejected */
            r=gx_audio_update(s,kind>=4,false,true);
        }
    }
    assert(r==GX_AUD_FAULT&&s->phase==GX_AUD_QUARANTINE&&s->shutdown&&!f->closes);
    unsigned st=f->stops,fl=f->flushes,ap=f->appends,cl=f->closes;
    for(unsigned j=0;j<20;j++){
        assert(gx_audio_update(s,true,false,j%2)==GX_AUD_FAULT);
        assert(gx_audio_submit(s,pcm,1)==GX_AUD_FAULT);check(f);
    }
    assert(st==f->stops&&fl==f->flushes&&ap==f->appends&&cl==f->closes);
}
static uint32_t rng=0x82d2a39b;
static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static void mixed(unsigned i,unsigned *submitted,unsigned *waited,unsigned *released,unsigned *checks){
    gx_audio *s=&obj[i];fake *f=&fixtures[i];init(i);
    for(unsigned j=0;j<16000;j++){
        uint32_t v=next();bool focus=(v&7)!=0,suspend=(v&0x38)==0;
        f->ready|=(v>>9)&15U;
        gx_audio_result r=gx_audio_update(s,focus,suspend,true);
        assert(r==GX_AUD_READY||r==GX_AUD_WAIT);
        assert((r==GX_AUD_READY)==f->started);
        assert(!f->started|| (focus&&!suspend));
        assert(s->borrowed==f->borrowed);
        pulse(j);size_t n=1+(v>>20)%GX_AUDIO_MAX_FRAMES;
        bool expect=f->started&&f->borrowed!=15;
        r=gx_audio_submit(s,pcm,n);
        assert(r==(expect?GX_AUD_SUBMITTED:GX_AUD_WAIT));
        if(expect)(*submitted)++;
        else(*waited)++;
        memset(pcm,0,sizeof pcm);check(f);assert(s->borrowed==f->borrowed);
    }
    gx_audio_result r=gx_audio_update(s,false,true,false);
    assert(r==GX_AUD_WAIT||r==GX_AUD_CLOSED);
    f->ready=15;assert(gx_audio_update(s,true,false,true)==GX_AUD_CLOSED);
    assert(f->appends==f->releases&&f->closes==1);*released+=f->releases;*checks+=f->checks;
}
int main(void){
    fixed();for(unsigned k=0;k<7;k++)quarantine(k+2,k);
    unsigned submitted=0,waited=0,released=0,checks=0;
    for(unsigned i=9;i<17;i++)mixed(i,&submitted,&waited,&released,&checks);
    printf("PASS fixed lifecycle + 7 permanent fault controls, 128000 mixed frames, submitted=%u waited=%u released=%u immutable page checks=%u\n",submitted,waited,released,checks);
    return 0;
}
