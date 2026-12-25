/* Consolidated own synthetic QA: public portable cores + discrete journal only. */
#include "gx_app.h"
#include "gx_perf.h"
#include "gx_budget.h"
#include "gx_diag_journal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define HZ UINT64_C(1000000) /* invented clock, never a hardware sample */
#define CAP UINT64_C(65536)
static const char *stage="setup";
static unsigned checks;
/* A single main-thread journal. The enum has no scenario IDs: the three
 * INTEGRATION admissions map by ordinal to normal/audio-fault/save-fault.
 * A PASS means the corresponding QA assertions actually all returned. */
static gx_diag_journal *journal;
static unsigned selected,started,passed;
static unsigned scenario_budget=3; /* explicit synthetic admission allowance */
typedef enum {MODE_NORMAL,MODE_ASSERT_FAIL,MODE_CANCEL_SELECTED,MODE_CANCEL_RUNNING,MODE_DEADLINE} Mode;
static Mode mode;
typedef enum {EXIT_OK=0,EXIT_CHECK=1,EXIT_USAGE=2,EXIT_CANCEL=3,EXIT_DEADLINE=4,EXIT_JOURNAL=5} Exit;
static void journal_error(const char *operation,gx_dj_status status){
    fprintf(stderr,"JOURNAL ERROR %s (%u); no consolidated success\n",operation,(unsigned)status);
    if(journal){
        if(gx_dj_seal(journal)==GX_DJ_OK)(void)gx_dj_destroy(&journal);
    }
    exit(EXIT_JOURNAL);
}
static void require_journal(const char *op,gx_dj_status status){
    if(status!=GX_DJ_OK)journal_error(op,status);
}
static void record(gx_dj_kind kind,gx_dj_reason reason){
    require_journal("record",gx_dj_record(journal,kind,GX_DJ_INTEGRATION,reason));
}
static void finish(Exit outcome){
    unsigned failed=outcome==EXIT_CHECK,timed=outcome==EXIT_DEADLINE,cancelled=outcome==EXIT_CANCEL;
    gx_dj_snapshot sum;
    require_journal("seal",gx_dj_seal(journal));
    require_journal("snapshot",gx_dj_snapshot_get(journal,&sum));
    if(!sum.sealed||sum.exhausted||sum.exhausted_refusals||sum.dropped||
       sum.phase!=GX_DJ_IDLE||sum.current_stage!=GX_DJ_NO_STAGE||
       sum.initial_sequence!=1||sum.last_sequence!=sum.accepted||
       sum.accepted!=selected+started+passed+failed+timed+cancelled||
       sum.retained!=sum.accepted||sum.counts[GX_DJ_STAGE]!=selected||
       sum.counts[GX_DJ_START]!=started||sum.counts[GX_DJ_PASS]!=passed||
       sum.counts[GX_DJ_FAIL]!=failed||sum.counts[GX_DJ_TIMEOUT]!=timed||
       sum.counts[GX_DJ_CANCEL]!=cancelled||selected!=passed+failed+timed+cancelled||
       (outcome==EXIT_OK&&(passed!=3||started!=3)))
        journal_error("terminal invariant",GX_DJ_TRANSITION);
    /* Two-pass bounded ASCII: actual output is rendered only after seal;
     * validate exact required size and terminating NUL before printing. */
    char text[GX_DJ_TEXT_MAX];size_t needed=0,actual=0;
    gx_dj_status r=gx_dj_render(journal,NULL,0,&needed);
    if(r!=GX_DJ_NEED_SPACE||!needed||needed>sizeof text)journal_error("render size",r);
    require_journal("render",gx_dj_render(journal,text,sizeof text,&actual));
    if(actual!=needed||text[actual-1]!='\0'||strlen(text)+1!=actual)
        journal_error("render invariant",GX_DJ_RANGE);
    require_journal("destroy",gx_dj_destroy(&journal));
    if(journal)journal_error("destroy invariant",GX_DJ_TRANSITION);
    fputs(text,stdout);
    if(outcome==EXIT_OK)
        printf("PASS consolidated own smoke 3/3 scenarios; %u checks; logical budget and invented ticks ONLY; NOT game/GPU/FPS.\n",checks);
    else printf("INCOMPLETE consolidated own smoke; selected=%u started=%u passed=%u checks=%u status=%u\n",
                selected,started,passed,checks,(unsigned)outcome);
    if(ferror(stdout)||fflush(stdout)==EOF){
        fputs("JOURNAL ERROR summary output; no consolidated success\n",stderr);
        exit(EXIT_JOURNAL);
    }
}
static void check_failed(int line,const char *expression){
    fprintf(stderr,"FAIL %s:%d: %s\n",stage,line,expression);
    record(GX_DJ_FAIL,GX_DJ_ASSERTION);
    /* Fake-only contexts are static, never reused or reported released on
     * an assertion failure; don't guess cleanup after an ambiguous state. */
    finish(EXIT_CHECK);exit(EXIT_CHECK);
}
#define CHECK(x) do { ++checks; if(!(x))check_failed(__LINE__,#x); } while(0)
typedef struct {
    gx_input_state input;
    gx_audio audio;
    gx_save provision,save;
    gx_input_raw raw;
    unsigned char fs[GX_SAVE_SLOTS][GX_SAVE_EXTENT];
    unsigned char copy[GX_AUDIO_SLOTS][GX_AUDIO_PAGE];
    unsigned mask,release,calls,polls,closes,appends,writes,reads,commits,immutable;
    bool input_live,started,closed,fresh,fail_append,fail_commit;
} Fake;
typedef struct { Fake f; gx_app app; gx_perf perf; GxLedger ledger; } Smoke;
/* Three distinct stable contexts; ambiguous audio/save ownership NOT reset or reused. */
static Smoke normal, audio_fault, save_fault;
static const unsigned char domain[16]={8,9,10};
static const gx_input_config cfg=GX_INPUT_DEFAULT_CONFIG;
static const unsigned char numeric_samples[16]={1,0,2,0,3,0,4,0}; /* bytes only; no playback */
static void audio_unchanged(Fake *f){
    for(unsigned i=0;i<GX_AUDIO_SLOTS;i++) if(f->mask&(1u<<i)){
        CHECK(!memcmp(f->copy[i],f->audio.page[i],GX_AUDIO_PAGE));f->immutable++;
    }
}
static bool start(void *p){Fake*f=p;f->calls++;audio_unchanged(f);CHECK(!f->started&&!f->mask&&!f->closed);f->started=true;return true;}
static bool stop(void *p){Fake*f=p;f->calls++;audio_unchanged(f);f->started=false;return true;}
static bool flush(void*p){Fake*f=p;f->calls++;audio_unchanged(f);return true;}
static bool append(void*p,uint32_t slot,const void*page,size_t bytes){
    Fake*f=p;f->calls++;f->appends++;audio_unchanged(f);
    CHECK(slot<GX_AUDIO_SLOTS&&f->started&&!(f->mask&(1u<<slot))&&page==f->audio.page[slot]&&bytes&&bytes<=GX_AUDIO_PAGE);
    memcpy(f->copy[slot],page,GX_AUDIO_PAGE);f->mask|=1u<<slot;return !f->fail_append;
}
static int release(void*p,uint32_t*slot){
    Fake*f=p;f->calls++;audio_unchanged(f);
    for(unsigned i=0;i<GX_AUDIO_SLOTS;i++)if(f->mask&f->release&(1u<<i)){f->mask&=~(1u<<i);f->release&=~(1u<<i);*slot=i;return 1;}
    return 0;
}
static void close_audio(void*p){Fake*f=p;f->calls++;CHECK(!f->mask&&!f->started&&!f->closed);f->closed=true;}
static const gx_audio_provider AUD={start,stop,flush,append,release,close_audio};
static bool read_mem(void*p,unsigned slot,size_t off,void*dst,size_t n){
    Fake*f=p;f->calls++;f->reads++;
    CHECK(slot<GX_SAVE_SLOTS&&off<=GX_SAVE_EXTENT&&n<=GX_SAVE_EXTENT-off);
    memcpy(dst,f->fs[slot]+off,n);return true;
}
static bool write_mem(void*p,unsigned slot,size_t off,const void*src,size_t n){
    Fake*f=p;f->calls++;f->writes++;
    CHECK(slot<GX_SAVE_SLOTS&&off<=GX_SAVE_EXTENT&&n<=GX_SAVE_EXTENT-off);
    memcpy(f->fs[slot]+off,src,n);return true;
}
static bool commit(void*p){Fake*f=p;f->calls++;f->commits++;return !f->fail_commit;}
static const gx_save_provider FS={read_mem,write_mem,commit};
static gx_input_status input_init(void*p,gx_input_config c){Fake*f=p;f->calls++;gx_input_status r=gx_input_init(&f->input,c);f->input_live=r==GX_INPUT_OK;return r;}
static gx_input_status poll(void*p,uint64_t id,bool suspended,gx_input_frame*out){
    Fake*f=p;f->calls++;f->polls++;CHECK(f->input_live);gx_input_raw r=f->raw;r.suspended|=suspended;
    return gx_input_update(&f->input,id,&r,out);
}
static void close_input(void*p){Fake*f=p;f->calls++;f->closes++;CHECK(f->input_live);f->input_live=false;}
static bool current(void*p){Fake*f=p;f->calls++;return f->fresh;}
static bool audio_init(void*p){Fake*f=p;f->calls++;return gx_audio_init(&f->audio,AUD,f,GX_AUDIO_RATE,GX_AUDIO_CHANNELS,GX_AUDIO_PCM_S16LE);}
static gx_audio_result tick(void*p,bool suspended,bool running){Fake*f=p;f->calls++;return gx_audio_update(&f->audio,!suspended,suspended,running);}
static gx_audio_result submit(void*p,const void*data,size_t n){Fake*f=p;f->calls++;return gx_audio_submit(&f->audio,data,n);}
static uint32_t pending(void*p){Fake*f=p;f->calls++;return gx_audio_pending(&f->audio);}
static gx_save_result save_open(void*p){
    Fake*f=p;f->calls++;CHECK(gx_save_init(&f->save,FS,f,domain,false));
    unsigned char bytes[16];size_t n=0;uint64_t gen=0;gx_save_result r=gx_save_load(&f->save,bytes,sizeof bytes,&n,&gen);
    return r==GX_SAVE_EMPTY||r==GX_SAVE_OK||r==GX_SAVE_RECOVERED?GX_SAVE_OK:r;
}
static gx_save_result load(void*p,void*dst,size_t cap,size_t*n,uint64_t*g){Fake*f=p;f->calls++;return gx_save_load(&f->save,dst,cap,n,g);}
static gx_save_result store(void*p,const void*src,size_t n,uint64_t*g){Fake*f=p;f->calls++;return gx_save_store(&f->save,src,n,g);}
static const gx_app_provider OPS={input_init,poll,close_input,current,audio_init,tick,submit,pending,save_open,load,store};

static void setup(Smoke*s){
    Fake*f=&s->f; /* static zero-init, no copying or reset */
    CHECK(gx_save_init(&f->provision,FS,f,domain,true));
    CHECK(gx_save_format_fresh(&f->provision)==GX_SAVE_OK); /* provisioning ends before app open */
    f->raw.running=f->raw.focused=f->raw.connected=f->fresh=true;f->raw.sources=GX_INPUT_SOURCE_NO1;f->raw.style=1;
    /* Fault-control changes only the second admitted scenario's budget.
     * Real gx_budget_init refuses zero; the unchanged check must fail. */
    CHECK(gx_budget_init(&s->ledger,mode==MODE_ASSERT_FAIL&&selected==2?0:CAP)==GX_OK);
    CHECK(gx_perf_init(&s->perf,HZ));CHECK(gx_app_start(&s->app,OPS,f,cfg,true)==GX_APP_FRAME);
}
static const GxRequest reqs[4]={
    {.kind=GX_TEXTURE,.format=GX_RGBA8,.width=64,.height=64,.layers=1,.mips=7,.samples=1,.row_align=64,.sub_align=256,.alloc_align=4096},
    {.kind=GX_VERTEX,.stride=24,.row_align=1,.sub_align=1,.alloc_align=4096,.element_count=128},
    {.kind=GX_INDEX,.stride=2,.row_align=1,.sub_align=1,.alloc_align=4096,.element_count=128},
    {.kind=GX_TARGET,.format=GX_RGBA8,.width=128,.height=64,.layers=1,.mips=1,.samples=1,.row_align=64,.sub_align=256,.alloc_align=4096}
};
static void plan(Smoke*s,uint64_t ids[4]){
    const uint64_t expect[]={24576,4096,4096,32768};
    for(unsigned i=0;i<4;i++){GxLayout q;CHECK(gx_budget_layout(&reqs[i],&q)==GX_OK&&q.charged==expect[i]);}
    CHECK(s->ledger.used==0);
    CHECK(gx_budget_reserve(&s->ledger,reqs,4,ids)==GX_OK&&s->ledger.used==CAP);
    for(unsigned i=0;i<4;i++)CHECK(gx_budget_transition(&s->ledger,ids[i],GX_COMMIT)==GX_OK);
    CHECK(gx_budget_validate(&s->ledger)==GX_OK);
}
static void logical_finish(Smoke*s,const uint64_t ids[4]){
    /* Only these abstract planning entries; no GPU/PCM/save backing is attached. */
    for(unsigned i=0;i<4;i++)CHECK(gx_budget_transition(&s->ledger,ids[i],GX_RETIRE)==GX_OK);
    CHECK(s->ledger.used==CAP); /* retired still charged */
    for(unsigned i=0;i<4;i++)CHECK(gx_budget_transition(&s->ledger,ids[i],GX_RECLAIM)==GX_OK);
    CHECK(!s->ledger.used&&gx_budget_validate(&s->ledger)==GX_OK);
    CHECK(gx_budget_transition(&s->ledger,ids[0],GX_RECLAIM)==GX_STALE);
}
static unsigned refused_budget, inactive, stale, completed, long_spans;
static void run_normal(void){
    stage="normal lifecycle + budget + synthetic clock";
    Smoke*s=&normal;Fake*f=&s->f;setup(s);
    uint64_t gen=0;
    for(uint64_t id=0;id<384;id++){
        uint64_t now=id*UINT64_C(100000);
        bool enabled=id%11!=0,oversized=id%7==3,stale_gate=id%13==5;
        /* Delayed-release behavior is checked separately during shutdown; these
           generated release observations authorize healthy normal per-step reuse. */
        f->release=f->mask;f->raw.focused=enabled;f->fresh=true;f->raw.held=(id%3)?GX_BTN_A:0;
        gx_app_frame y={0};unsigned polls=f->polls;CHECK(gx_app_step(&s->app,id,false,&y)==GX_APP_FRAME&&f->polls==polls+1&&y.gate==enabled);
        gx_perf_result begin=gx_perf_begin(&s->perf,id,now,HZ,y.gate);
        if(!enabled){
            inactive++;CHECK(begin==GX_PERF_INACTIVE);
            unsigned appends=f->appends,writes=f->writes;
            CHECK(gx_app_submit(&s->app,id,numeric_samples,4)==GX_AUD_WAIT);
            CHECK(gx_app_store(&s->app,id,numeric_samples,sizeof numeric_samples,&gen)==GX_SAVE_REJECT);
            CHECK(f->appends==appends&&f->writes==writes&&!gx_perf_can_end(&s->perf,id));continue;
        }
        CHECK(begin==GX_PERF_OK||begin==GX_PERF_REBASED);
        CHECK(gx_perf_phase_begin(&s->perf,id,GX_PERF_UPDATE,now+100,HZ)==GX_PERF_OK);
        if(oversized){
            GxRequest q[2]={reqs[1],reqs[3]};q[1].width=q[1].height=512;
            uint64_t ids[2]={UINT64_C(0x55),UINT64_C(0xaa)};unsigned char before[sizeof s->ledger];memcpy(before,&s->ledger,sizeof before);
            unsigned appends=f->appends,writes=f->writes;
            CHECK(gx_budget_reserve(&s->ledger,q,2,ids)==GX_LIMIT&&ids[0]==0x55&&ids[1]==0xaa&&!memcmp(before,&s->ledger,sizeof before));
            CHECK(gx_perf_cancel(&s->perf)==GX_PERF_INACTIVE&&!gx_perf_can_end(&s->perf,id));
            CHECK(f->appends==appends&&f->writes==writes);refused_budget++;continue;
        }
        uint64_t ids[4];plan(s,ids);
        CHECK(gx_perf_phase_end(&s->perf,id,GX_PERF_UPDATE,now+1100,HZ)==GX_PERF_OK);
        if(stale_gate){
            f->fresh=false;unsigned appends=f->appends,writes=f->writes;
            CHECK(gx_app_submit(&s->app,id,numeric_samples,4)==GX_AUD_WAIT);
            CHECK(gx_app_store(&s->app,id,numeric_samples,sizeof numeric_samples,&gen)==GX_SAVE_REJECT);
            CHECK(f->appends==appends&&f->writes==writes);
            CHECK(gx_perf_cancel(&s->perf)==GX_PERF_INACTIVE&&!gx_perf_can_end(&s->perf,id));
            logical_finish(s,ids);stale++;continue;
        }
        CHECK(y.audio==GX_AUD_READY);
        CHECK(gx_perf_phase_begin(&s->perf,id,GX_PERF_AUDIO,now+2000,HZ)==GX_PERF_OK);
        CHECK(gx_app_submit(&s->app,id,numeric_samples,4)==GX_AUD_SUBMITTED);
        CHECK(gx_perf_phase_end(&s->perf,id,GX_PERF_AUDIO,now+4000,HZ)==GX_PERF_OK);
        unsigned char own_data[16]={0},got[16]={0};own_data[0]=(unsigned char)id;own_data[15]=(unsigned char)(id>>8);
        size_t n=0;uint64_t g=0,old=gen;
        CHECK(gx_perf_phase_begin(&s->perf,id,GX_PERF_SAVE,now+5000,HZ)==GX_PERF_OK);
        CHECK(gx_app_store(&s->app,id,own_data,sizeof own_data,&gen)==GX_SAVE_OK&&gen==old+1);
        CHECK(gx_app_load(&s->app,id,got,sizeof got,&n,&g)==GX_SAVE_OK&&n==sizeof got&&g==gen&&!memcmp(got,own_data,sizeof got));
        CHECK(gx_perf_phase_end(&s->perf,id,GX_PERF_SAVE,now+8000,HZ)==GX_PERF_OK);
        logical_finish(s,ids);
        uint64_t delta=id%2?20000:40000;long_spans+=delta==40000;completed++;
        CHECK(gx_perf_end(&s->perf,id,now+delta,HZ,(gx_perf_memory){false,0,0})==GX_PERF_COMPLETE);
        gx_perf_sample sample;CHECK(gx_perf_read(&s->perf,s->perf.count-1,&sample)&&sample.frame==id&&sample.elapsed_ns==delta*1000&&!sample.memory.known);
        CHECK(sample.phase_mask==((1u<<GX_PERF_UPDATE)|(1u<<GX_PERF_AUDIO)|(1u<<GX_PERF_SAVE)));
        CHECK(sample.phase_ns[GX_PERF_UPDATE]==1000000&&sample.phase_ns[GX_PERF_AUDIO]==2000000&&sample.phase_ns[GX_PERF_SAVE]==3000000);
        CHECK(sample.over_30hz_budget==(delta==40000));
    }
    gx_perf_summary stats;CHECK(gx_perf_stats(&s->perf,&stats)&&stats.completed==completed&&stats.dropped==refused_budget+stale&&stats.memory_known==0&&!stats.bad_clock);
    CHECK(completed+inactive+refused_budget+stale==384);
    CHECK(stats.count==(completed>GX_PERF_RING?GX_PERF_RING:completed)&&stats.overwritten==completed-stats.count);
    CHECK(stats.min_ns==20000000&&stats.max_ns==40000000);
    uint64_t sum=0;unsigned over=0;
    for(unsigned i=0;i<stats.count;i++){gx_perf_sample q;CHECK(gx_perf_read(&s->perf,i,&q)&&!q.memory.known);sum+=q.elapsed_ns;over+=q.over_30hz_budget;}
    CHECK(stats.mean_ns==sum/stats.count&&stats.over_budget==over);
    /* Last frame is active and successful; hold its fake borrowed page until explicit release. */
    CHECK(f->mask!=0&&s->ledger.used==0&&s->ledger.peak==CAP);
    f->release=0;unsigned polls=f->polls;
    CHECK(gx_app_shutdown(&s->app)==GX_APP_DRAINING&&f->polls==polls&&!f->closed&&f->mask);
    audio_unchanged(f);f->release=f->mask;
    CHECK(gx_app_shutdown(&s->app)==GX_APP_DONE&&f->polls==polls&&f->closed&&!f->mask&&f->closes==1);
    unsigned calls=f->calls;CHECK(gx_app_shutdown(&s->app)==GX_APP_DONE&&f->calls==calls);
    printf("PASS normal frames=384 planned_completed=%u inactive=%u budget_refused=%u stale=%u synthetic_long_spans=%u ring=%u overwritten=%llu\n",
           completed,inactive,refused_budget,stale,long_spans,stats.count,(unsigned long long)stats.overwritten);
}
static void run_audio_fault(void){
    stage="ambiguous fake audio append";
    Smoke*s=&audio_fault;Fake*f=&s->f;setup(s);gx_app_frame y;
    CHECK(gx_app_step(&s->app,1,false,&y)==GX_APP_FRAME&&y.gate);
    CHECK(gx_perf_begin(&s->perf,1,100,HZ,true)==GX_PERF_REBASED);
    uint64_t ids[4];plan(s,ids);f->fail_append=true;
    CHECK(gx_app_submit(&s->app,1,numeric_samples,4)==GX_AUD_FAULT&&s->app.audio_retained&&f->mask&&!f->closed);
    CHECK(gx_perf_cancel(&s->perf)==GX_PERF_INACTIVE&&!gx_perf_can_end(&s->perf,1));
    logical_finish(s,ids);audio_unchanged(f);
    unsigned calls=f->calls;CHECK(gx_app_shutdown(&s->app)==GX_APP_FAILED&&f->calls==calls&&f->mask&&!f->closed&&f->closes==1);
    gx_perf_summary q;CHECK(gx_perf_stats(&s->perf,&q)&&!q.completed&&q.dropped==1);
    puts("PASS injected audio fault retained fake page; no retry or terminal callback");
}
static void run_save_fault(void){
    stage="uncertain fake save commit";
    Smoke*s=&save_fault;Fake*f=&s->f;setup(s);gx_app_frame y;
    CHECK(gx_app_step(&s->app,1,false,&y)==GX_APP_FRAME&&y.gate&&y.save==GX_APP_SAVE_READY);
    CHECK(gx_perf_begin(&s->perf,1,100,HZ,true)==GX_PERF_REBASED);
    uint64_t ids[4];plan(s,ids);f->fail_commit=true;uint64_t gen=99;size_t n=77;unsigned char out[16];memset(out,0xa5,sizeof out);
    CHECK(gx_app_store(&s->app,1,numeric_samples,sizeof numeric_samples,&gen)==GX_SAVE_UNCERTAIN&&gen==99);
    unsigned calls=f->calls,writes=f->writes;
    CHECK(gx_app_store(&s->app,1,numeric_samples,sizeof numeric_samples,&gen)==GX_SAVE_QUARANTINED);
    CHECK(gx_app_load(&s->app,1,out,sizeof out,&n,&gen)==GX_SAVE_QUARANTINED&&n==77&&gen==99);
    unsigned char expected[sizeof out];memset(expected,0xa5,sizeof expected);
    CHECK(!memcmp(out,expected,sizeof out));
    CHECK(f->calls==calls&&f->writes==writes);
    CHECK(gx_perf_cancel(&s->perf)==GX_PERF_INACTIVE&&!gx_perf_can_end(&s->perf,1));
    logical_finish(s,ids);CHECK(gx_app_shutdown(&s->app)==GX_APP_DONE&&f->closed&&!f->mask&&f->closes==1);
    calls=f->calls;CHECK(gx_app_shutdown(&s->app)==GX_APP_DONE&&f->calls==calls);
    gx_perf_summary q;CHECK(gx_perf_stats(&s->perf,&q)&&!q.completed&&q.dropped==1);
    puts("PASS injected save commit uncertainty quarantined; no retries, healthy audio closed");
}

static Exit run_case(void(*fn)(void),const char*name){
    stage=name;
    record(GX_DJ_STAGE,GX_DJ_NONE);selected++;
    /* All stop requests are injected at a safe admission boundary: no
     * scenario code, pending resource, signal handler, or elapsed clock.
     * Prior scenario really completed; later scenarios are not visited. */
    if(selected==2&&mode==MODE_CANCEL_SELECTED){
        record(GX_DJ_CANCEL,GX_DJ_REQUESTED);return EXIT_CANCEL;
    }
    record(GX_DJ_START,GX_DJ_NONE);started++;
    if(selected==2&&mode==MODE_CANCEL_RUNNING){
        record(GX_DJ_CANCEL,GX_DJ_REQUESTED);return EXIT_CANCEL;
    }
    if(!scenario_budget){record(GX_DJ_TIMEOUT,GX_DJ_DEADLINE);return EXIT_DEADLINE;}
    scenario_budget--;
    fn(); /* FAIL exits through check_failed; a normal return is PASS. */
    record(GX_DJ_PASS,GX_DJ_NONE);passed++;
    return EXIT_OK;
}
int main(int argc,char **argv){
    if(argc==2){
        if(!strcmp(argv[1],"--inject-fail"))mode=MODE_ASSERT_FAIL;
        else if(!strcmp(argv[1],"--cancel-selected"))mode=MODE_CANCEL_SELECTED;
        else if(!strcmp(argv[1],"--cancel-running"))mode=MODE_CANCEL_RUNNING;
        else if(!strcmp(argv[1],"--deadline-expired")){mode=MODE_DEADLINE;scenario_budget=1;}
        else{fprintf(stderr,"unknown smoke control\n");return EXIT_USAGE;}
    }else if(argc!=1){fprintf(stderr,"unexpected smoke arguments\n");return EXIT_USAGE;}
    require_journal("create",gx_dj_create(&journal,1));
    Exit result=run_case(run_normal,"normal lifecycle + budget + synthetic clock");
    if(result==EXIT_OK)result=run_case(run_audio_fault,"ambiguous fake audio append");
    if(result==EXIT_OK)result=run_case(run_save_fault,"uncertain fake save commit");
    finish(result);return result;
}
