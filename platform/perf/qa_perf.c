#include "gx_perf.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
__extension__ typedef unsigned __int128 wide;
static uint64_t oracle(uint64_t f,uint64_t d){return (uint64_t)(((wide)d*UINT64_C(1000000000))/f);}
static uint64_t rng=UINT64_C(0xe4c56f394ad19b27);
static uint64_t rnd(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}
static gx_perf s;
static const uint64_t Hz=19200000;
static const gx_perf_memory unknown={false,UINT64_MAX,UINT64_MAX};
static void conversion(void){
    uint64_t ns=123;assert(!gx_perf_ticks_ns(0,0,&ns)&&ns==123);assert(!gx_perf_ticks_ns(UINT64_MAX,0,&ns)&&ns==123);
    assert(!gx_perf_ticks_ns(1,6,&ns)&&ns==123);assert(!gx_perf_ticks_ns(Hz,UINT64_MAX,&ns)&&ns==123);
    assert(gx_perf_ticks_ns(1,5,&ns)&&ns==UINT64_C(5000000000));
    assert(gx_perf_ticks_ns(GX_PERF_MAX_FREQ,UINT64_C(5000000000),&ns)&&ns==UINT64_C(5000000000));
    for(unsigned i=0;i<200000;i++){uint64_t f=1+rnd()%GX_PERF_MAX_FREQ,d=rnd()%(5*f+1);assert(gx_perf_ticks_ns(f,d,&ns)&&ns==oracle(f,d));}
}
static void reset(void){memset(&s,0,sizeof s);assert(gx_perf_init(&s,Hz));assert(!gx_perf_init(&s,Hz));}
static void fixed(void){
    assert(!gx_perf_init(&s,0));assert(!gx_perf_init(&s,UINT64_MAX));reset();
    gx_perf_sample q={0};gx_perf_summary z={0};assert(!gx_perf_read(&s,0,&q));assert(gx_perf_stats(&s,&z)&&!z.have_spans&&!z.count);
    assert(gx_perf_begin(&s,0,100,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_begin(&s,0,100,Hz,true)==GX_PERF_REJECT);
    assert(gx_perf_phase_begin(&s,0,GX_PERF_INPUT,110,Hz)==GX_PERF_OK);
    assert(gx_perf_phase_begin(&s,0,GX_PERF_AUDIO,111,Hz)==GX_PERF_REJECT);
    assert(gx_perf_end(&s,0,111,Hz,unknown)==GX_PERF_REJECT);
    assert(gx_perf_phase_end(&s,0,GX_PERF_UPDATE,112,Hz)==GX_PERF_REJECT);
    assert(gx_perf_phase_end(&s,0,GX_PERF_INPUT,120,Hz)==GX_PERF_OK);
    assert(gx_perf_phase_begin(&s,0,GX_PERF_INPUT,121,Hz)==GX_PERF_REJECT);
    gx_perf_memory m={true,1024,500};
    assert(gx_perf_end(&s,0,130,Hz,m)==GX_PERF_COMPLETE);
    assert(gx_perf_read(&s,0,&q)&&q.frame==0&&q.segment==1&&q.rebase_before&&q.elapsed_ns==oracle(Hz,30)&&q.phase_ns[GX_PERF_INPUT]==oracle(Hz,10));
    assert(q.memory.known&&q.memory.total==1024&&q.memory.used==500&&!q.over_30hz_budget);
    assert(!gx_perf_read(&s,0,(gx_perf_sample*)&s));assert(!gx_perf_stats(&s,(gx_perf_summary*)&s));
    assert(gx_perf_begin(&s,1,130,Hz,true)==GX_PERF_OK);
    assert(gx_perf_end(&s,1,130+Hz/30,Hz,unknown)==GX_PERF_COMPLETE);
    assert(gx_perf_read(&s,1,&q)&&!q.over_30hz_budget&&!q.memory.known&&!q.memory.total&&!q.memory.used);
    assert(gx_perf_begin(&s,2,130+Hz/30,Hz,true)==GX_PERF_OK);
    m=(gx_perf_memory){true,10,11};assert(gx_perf_end(&s,2,130+Hz/30*2+1,Hz,m)==GX_PERF_COMPLETE);
    assert(gx_perf_read(&s,2,&q)&&q.over_30hz_budget&&!q.memory.known);
    uint64_t t=s.last_tick;
    assert(gx_perf_begin(&s,3,t,Hz,false)==GX_PERF_INACTIVE);
    assert(gx_perf_begin(&s,4,t,Hz,false)==GX_PERF_INACTIVE);
    assert(gx_perf_begin(&s,5,t+Hz*9,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_phase_begin(&s,5,GX_PERF_INPUT,t+Hz*9,Hz)==GX_PERF_OK);
    assert(gx_perf_phase_end(&s,5,GX_PERF_INPUT,t+Hz*9-1,Hz)==GX_PERF_DISCONTINUITY);
    assert(gx_perf_end(&s,5,t+Hz*9,Hz,unknown)==GX_PERF_REJECT);
    assert(gx_perf_begin(&s,6,t+Hz*9,0,true)==GX_PERF_DISCONTINUITY);
    assert(gx_perf_begin(&s,7,t+Hz*9,Hz+1,true)==GX_PERF_DISCONTINUITY);
    assert(gx_perf_begin(&s,8,t+Hz*9,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_phase_begin(&s,8,GX_PERF_UPDATE,t+Hz*9,Hz+1)==GX_PERF_DISCONTINUITY);
    assert(gx_perf_begin(&s,9,t+Hz*9,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_end(&s,9,t+Hz*9+1,0,unknown)==GX_PERF_DISCONTINUITY);
    assert(gx_perf_begin(&s,10,t+Hz*9,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_end(&s,10,t+Hz*15,Hz,unknown)==GX_PERF_DISCONTINUITY);
    assert(gx_perf_begin(&s,11,t+Hz*15,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_begin(&s,12,t+Hz*15,Hz,true)==GX_PERF_REBASED); /* Omitted end. */
    assert(gx_perf_cancel(&s)==GX_PERF_INACTIVE);
    assert(gx_perf_begin(&s,14,UINT64_MAX-5,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_end(&s,14,UINT64_MAX,Hz,unknown)==GX_PERF_COMPLETE);
    assert(gx_perf_begin(&s,15,0,Hz,true)==GX_PERF_REBASED); /* Never infer wrap. */
    assert(gx_perf_end(&s,15,0,Hz,unknown)==GX_PERF_COMPLETE);
    assert(gx_perf_stats(&s,&z)&&z.count==5&&z.completed==5&&z.dropped==6&&z.unknown_frequency==4&&z.bad_clock==3&&z.over_budget==1&&z.memory_known==1);
    assert(gx_perf_begin(&s,UINT64_MAX,0,Hz,true)==GX_PERF_REBASED);
    assert(gx_perf_end(&s,UINT64_MAX,1,Hz,unknown)==GX_PERF_COMPLETE);
    assert(gx_perf_begin(&s,0,2,Hz,true)==GX_PERF_REJECT);
}
typedef struct {uint64_t id,duration,phase[GX_PERF_PHASES];uint32_t mask;bool known,over;} expected;
static expected ring[GX_PERF_RING];
static void mixed(void){
    reset();uint64_t tick=0,frame=0;uint32_t count=0,head=0;uint64_t done=0,drops=0,skips=0;
    for(unsigned j=0;j<131072;j++){
        uint64_t v=rnd();frame+=1+(v%19==0);if(v%19==0)skips++;
        tick+=v%100000;
        bool active=(v%23)!=0;
        gx_perf_result r=gx_perf_begin(&s,frame,tick,Hz,active);
        if(!active){assert(r==GX_PERF_INACTIVE);continue;}
        assert(r==GX_PERF_OK||r==GX_PERF_REBASED);
        uint64_t start=tick;expected e={0};e.id=frame;
        for(unsigned p=0;p<GX_PERF_PHASES;p++)if((v>>p)&1){
            tick+=rnd()%5000;uint64_t a=tick;
            assert(gx_perf_phase_begin(&s,frame,(gx_perf_phase)p,tick,Hz)==GX_PERF_OK);
            tick+=rnd()%200000;
            assert(gx_perf_phase_end(&s,frame,(gx_perf_phase)p,tick,Hz)==GX_PERF_OK);
            e.phase[p]=oracle(Hz,tick-a);e.mask|=1U<<p;
        }
        if(v%37==0){assert(gx_perf_cancel(&s)==GX_PERF_INACTIVE);drops++;continue;}
        tick+=rnd()%200000;e.duration=oracle(Hz,tick-start);e.over=(tick-start)*30>Hz;
        gx_perf_memory mem={true,UINT64_C(1)<<32,v%((UINT64_C(1)<<32)+1)};
        if(v%13==0)mem.known=false;
        if(v%17==0)mem.used=mem.total+1;
        e.known=mem.known&&mem.used<=mem.total;
        assert(gx_perf_end(&s,frame,tick,Hz,mem)==GX_PERF_COMPLETE);
        ring[head]=e;head=(head+1)%GX_PERF_RING;if(count<GX_PERF_RING)count++;done++;
        gx_perf_sample q={0};assert(gx_perf_read(&s,count-1,&q)&&q.frame==e.id&&q.elapsed_ns==e.duration&&q.phase_mask==e.mask&&q.over_30hz_budget==e.over&&q.memory.known==e.known);
        assert(!memcmp(q.phase_ns,e.phase,sizeof e.phase));
        if((j&127)==0){
            gx_perf_summary stats;assert(gx_perf_stats(&s,&stats)&&stats.count==count&&stats.completed==done&&stats.dropped==drops);
            uint64_t sum=0,min=UINT64_MAX,max=0;unsigned over=0,known=0;
            for(unsigned k=0;k<count;k++){
                expected *a=&ring[(head+GX_PERF_RING-count+k)%GX_PERF_RING];
                assert(gx_perf_read(&s,k,&q)&&q.frame==a->id&&q.elapsed_ns==a->duration);
                sum+=a->duration;if(a->duration<min)min=a->duration;if(a->duration>max)max=a->duration;over+=a->over;known+=a->known;
            }
            assert(stats.mean_ns==sum/count&&stats.min_ns==min&&stats.max_ns==max&&stats.over_budget==over&&stats.memory_known==known);
        }
    }
    gx_perf_summary stats;assert(gx_perf_stats(&s,&stats)&&stats.count==GX_PERF_RING&&stats.completed==done&&stats.overwritten==done-GX_PERF_RING&&stats.dropped==drops);
    printf("mixed candidate IDs=131072 completed=%llu dropped=%llu skipped-ID events=%llu ring overwritten=%llu\n",(unsigned long long)done,(unsigned long long)drops,(unsigned long long)skips,(unsigned long long)stats.overwritten);
    /* White-box saturation controls on own counters, not an external input. */
    s.completed=UINT64_MAX-1;s.overwritten=UINT64_MAX-1;
    for(unsigned j=0;j<2;j++){tick++;frame++;gx_perf_result r=gx_perf_begin(&s,frame,tick,Hz,true);assert(r==GX_PERF_OK||r==GX_PERF_REBASED);assert(gx_perf_end(&s,frame,tick,Hz,unknown)==GX_PERF_COMPLETE);}
    assert(gx_perf_stats(&s,&stats)&&stats.completed==UINT64_MAX&&stats.overwritten==UINT64_MAX);
}
int main(void){conversion();fixed();mixed();puts("PASS own elapsed-span telemetry; 200000 exact tick conversions, no FPS claims");return 0;}
