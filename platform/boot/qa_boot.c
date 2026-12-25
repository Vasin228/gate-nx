#include "gx_boot.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const gx_boot_phase stages[5]={GX_BOOT_PREPARE,GX_BOOT_PARSE,GX_BOOT_START,GX_BOOT_DRAIN,GX_BOOT_RETIRE};
static const gx_boot_phase success[3]={GX_BOOT_PARSE,GX_BOOT_START,GX_BOOT_RUNNING};
static const uint32_t acquisitions[3]={GX_BOOT_RESOURCE,0,GX_BOOT_APP};
typedef struct {
    gx_boot *b;
    unsigned plan[5], calls[5], total, reentrant, fake_known;
} fixture;
static gx_boot_cb_result response(unsigned pattern,unsigned attempt)
{
    static const gx_boot_cb_result fixed[6]={GX_BOOT_CB_DONE,GX_BOOT_CB_REFUSED,
        GX_BOOT_CB_RETRY,GX_BOOT_CB_OWNED_FAILURE,GX_BOOT_CB_AMBIGUOUS,(gx_boot_cb_result)77};
    if(pattern<6) return fixed[pattern];
    return attempt<(pattern==6?2u:8u)?GX_BOOT_CB_RETRY:GX_BOOT_CB_DONE;
}
static gx_boot_cb_result act(fixture *f,unsigned s)
{
    gx_boot_snapshot out, prior;
    gx_boot_cb_result r=response(f->plan[s],++f->calls[s]);
    ++f->total;
    memset(&out,0x6d,sizeof(out)); memcpy(&prior,&out,sizeof(prior));
    assert(gx_boot_step(f->b)==GX_BOOT_BUSY);
    assert(gx_boot_request_stop(f->b)==GX_BOOT_BUSY);
    assert(!gx_boot_stat(f->b,&out) && !memcmp(&out,&prior,sizeof(out)));
    assert(!gx_boot_init(f->b,&f->b->ops,f));
    ++f->reentrant;
    if(s==0) assert(f->fake_known==0);
    if(s==1 || s==2) assert(f->fake_known==GX_BOOT_RESOURCE);
    if(s==3) assert(f->fake_known==(GX_BOOT_RESOURCE|GX_BOOT_APP));
    if(s==4) assert(f->fake_known==GX_BOOT_RESOURCE);
    if((s==0||s==2)&&(r==GX_BOOT_CB_DONE||r==GX_BOOT_CB_OWNED_FAILURE))
        f->fake_known|=acquisitions[s];
    if(s==3 && r==GX_BOOT_CB_DONE) f->fake_known&=~(unsigned)GX_BOOT_APP;
    if(s==4 && r==GX_BOOT_CB_DONE) f->fake_known&=~(unsigned)GX_BOOT_RESOURCE;
    return r;
}
static gx_boot_cb_result prepare(void *p){return act(p,0);}
static gx_boot_cb_result parse(void *p){return act(p,1);}
static gx_boot_cb_result start(void *p){return act(p,2);}
static gx_boot_cb_result drain(void *p){return act(p,3);}
static gx_boot_cb_result retire(void *p){return act(p,4);}
static const gx_boot_ops ops={prepare,parse,start,drain,retire};

/* Independent reference: walk ordered acquisition segments, followed by
 * reverse release segments. Scripted responses and masks are known values. */
static gx_boot_phase ending(unsigned known,unsigned ever,gx_boot_cause fail)
{
    if(known&2) return GX_BOOT_DRAIN;
    if(known&1) return GX_BOOT_RETIRE;
    if(fail!=GX_BOOT_CAUSE_NONE) return ever?GX_BOOT_REFUSED_RETIRED:GX_BOOT_REFUSED_NO_OBLIGATIONS;
    return ever?GX_BOOT_LOCAL_RETIRED_REMOTE_UNVERIFIED:GX_BOOT_STOPPED_NO_OBLIGATIONS;
}
static void expected_event(gx_boot_snapshot *o,unsigned s,unsigned a,gx_boot_cb_result r,
                           unsigned before,gx_boot_phase next)
{
    gx_boot_event *e=&o->events[o->event_count++];
    assert(o->event_count<=GX_BOOT_MAX_EVENTS);
    e->stage=stages[s]; e->attempt=a; e->result=r; e->known_before=before;
    e->known_after=o->known; e->next=next; o->phase=next;
}
static void predict(const unsigned plan[5],unsigned cut,gx_boot_snapshot *o)
{
    memset(o,0,sizeof(*o)); o->phase=GX_BOOT_PREPARE;
    for(unsigned s=0;s<3;s++) {
        for(unsigned a=1;a<=8;a++) {
            if(o->event_count>=cut) {
                o->stop_requested=true; o->phase=ending(o->known,o->ever_owned,o->failure); goto release;
            }
            unsigned before=o->known;
            gx_boot_cb_result r=response(plan[s],a);
            if(r==GX_BOOT_CB_DONE) {
                o->known|=acquisitions[s]; o->ever_owned|=acquisitions[s];
                expected_event(o,s,a,r,before,success[s]); break;
            }
            if(r==GX_BOOT_CB_RETRY && a<8) {
                expected_event(o,s,a,r,before,stages[s]); continue;
            }
            if(r==GX_BOOT_CB_REFUSED || r==GX_BOOT_CB_RETRY ||
               (r==GX_BOOT_CB_OWNED_FAILURE && acquisitions[s])) {
                o->failure_stage=stages[s];
                o->failure=r==GX_BOOT_CB_REFUSED?GX_BOOT_CAUSE_REFUSED:
                    r==GX_BOOT_CB_RETRY?GX_BOOT_CAUSE_RETRY_LIMIT:GX_BOOT_CAUSE_OWNED_FAILURE;
                if(r==GX_BOOT_CB_OWNED_FAILURE) {
                    o->known|=acquisitions[s]; o->ever_owned|=acquisitions[s];
                }
                expected_event(o,s,a,r,before,ending(o->known,o->ever_owned,o->failure)); goto release;
            }
            o->retained_stage=stages[s];
            o->retention=r==GX_BOOT_CB_AMBIGUOUS?GX_BOOT_CAUSE_AMBIGUOUS:GX_BOOT_CAUSE_BAD_RESULT;
            expected_event(o,s,a,r,before,GX_BOOT_RETAINED); return;
        }
    }
    o->stop_requested=true; o->phase=GX_BOOT_DRAIN;
release:
    for(unsigned s=3;s<5;s++) {
        unsigned bit=s==3?GX_BOOT_APP:GX_BOOT_RESOURCE;
        if(!(o->known&bit)) continue;
        for(unsigned a=1;a<=8;a++) {
            unsigned before=o->known;
            gx_boot_cb_result r=response(plan[s],a);
            if(r==GX_BOOT_CB_DONE) {
                o->known&=~bit;
                expected_event(o,s,a,r,before,ending(o->known,o->ever_owned,o->failure)); break;
            }
            if(r==GX_BOOT_CB_RETRY && a<8) {
                expected_event(o,s,a,r,before,stages[s]); continue;
            }
            o->retained_stage=stages[s];
            switch(r) {
            case GX_BOOT_CB_REFUSED: o->retention=GX_BOOT_CAUSE_REFUSED; break;
            case GX_BOOT_CB_RETRY: o->retention=GX_BOOT_CAUSE_RETRY_LIMIT; break;
            case GX_BOOT_CB_AMBIGUOUS: o->retention=GX_BOOT_CAUSE_AMBIGUOUS; break;
            default: o->retention=GX_BOOT_CAUSE_BAD_RESULT; break;
            }
            expected_event(o,s,a,r,before,GX_BOOT_RETAINED); return;
        }
    }
}
static bool active(gx_boot_phase p){return p>=GX_BOOT_PREPARE&&p<=GX_BOOT_RETIRE;}
static bool forward(gx_boot_phase p){return p>=GX_BOOT_PREPARE&&p<=GX_BOOT_RUNNING;}
static unsigned scenarios,events,retained,refused,normal,empty,bounds,reentrant;
static void scenario(unsigned code,unsigned cut)
{
    gx_boot b={0}; fixture f={0}; f.b=&b; gx_boot_snapshot expected,actual,old;
    gx_boot_phase p=GX_BOOT_PREPARE;
    for(unsigned i=0;i<5;i++){f.plan[i]=code%8;code/=8;}
    predict(f.plan,cut,&expected);
    assert(gx_boot_init(f.b,&ops,&f));
    for(unsigned steps=0;active(p);steps++) {
        unsigned before=f.total;
        assert(steps<=GX_BOOT_MAX_EVENTS+1);
        assert(gx_boot_stat(f.b,&old)&&old.phase==p&&old.known==f.fake_known);
        if(p==GX_BOOT_RUNNING) {
            for(unsigned i=0;i<4;i++) assert(gx_boot_step(f.b)==p&&f.total==before);
        }
        if(forward(p)&&(p==GX_BOOT_RUNNING||f.total>=cut)) {
            p=gx_boot_request_stop(f.b); assert(f.total==before);
        } else {
            p=gx_boot_step(f.b); assert(f.total==before+1);
        }
    }
    assert(gx_boot_stat(f.b,&actual));
    assert(p==expected.phase&&actual.phase==p&&actual.known==expected.known&&f.fake_known==actual.known);
    assert(actual.ever_owned==expected.ever_owned&&actual.failure==expected.failure&&
           actual.failure_stage==expected.failure_stage&&actual.retention==expected.retention&&
           actual.retained_stage==expected.retained_stage&&actual.stop_requested==expected.stop_requested);
    assert(actual.event_count==expected.event_count&&actual.event_count==f.total&&actual.attempts==0);
    for(unsigned i=0;i<actual.event_count;i++){
        gx_boot_event a=actual.events[i], e=expected.events[i];
        assert(a.stage==e.stage&&a.next==e.next&&a.result==e.result&&a.attempt==e.attempt&&
               a.known_before==e.known_before&&a.known_after==e.known_after);
    }
    unsigned before=f.total;
    assert(gx_boot_step(f.b)==p&&gx_boot_request_stop(f.b)==p&&f.total==before);
    assert(gx_boot_stat(f.b,&old)&&old.phase==actual.phase&&old.known==actual.known&&
           old.event_count==actual.event_count&&old.retention==actual.retention&&old.failure==actual.failure&&
           old.stop_requested==actual.stop_requested);
    ++scenarios; events+=f.total; reentrant+=f.reentrant;
    if(f.total==GX_BOOT_MAX_EVENTS) ++bounds;
    if(p==GX_BOOT_RETAINED) ++retained;
    else if(p==GX_BOOT_REFUSED_RETIRED||p==GX_BOOT_REFUSED_NO_OBLIGATIONS) ++refused;
    else if(p==GX_BOOT_LOCAL_RETIRED_REMOTE_UNVERIFIED) ++normal;
    else {assert(p==GX_BOOT_STOPPED_NO_OBLIGATIONS);++empty;}
}
static void cleanup_stop_control(void)
{
    gx_boot b={0}; fixture f={0}; gx_boot_snapshot s; f.b=&b;
    f.plan[3]=6; f.plan[4]=6;
    assert(gx_boot_init(&b,&ops,&f));
    assert(gx_boot_step(&b)==GX_BOOT_PARSE);
    assert(gx_boot_step(&b)==GX_BOOT_START);
    assert(gx_boot_step(&b)==GX_BOOT_RUNNING);
    assert(gx_boot_request_stop(&b)==GX_BOOT_DRAIN&&f.total==3);
    assert(gx_boot_step(&b)==GX_BOOT_DRAIN&&f.total==4);
    assert(gx_boot_stat(&b,&s)&&s.attempts==1&&s.known==3);
    assert(gx_boot_request_stop(&b)==GX_BOOT_DRAIN&&f.total==4);
    assert(gx_boot_stat(&b,&s)&&s.attempts==1);
    assert(gx_boot_step(&b)==GX_BOOT_RETIRE&&f.total==5);
    assert(gx_boot_step(&b)==GX_BOOT_RETIRE&&f.total==6);
    assert(gx_boot_stat(&b,&s)&&s.attempts==1&&s.known==1);
    assert(gx_boot_request_stop(&b)==GX_BOOT_RETIRE&&f.total==6);
    assert(gx_boot_stat(&b,&s)&&s.attempts==1);
    assert(gx_boot_step(&b)==GX_BOOT_LOCAL_RETIRED_REMOTE_UNVERIFIED&&f.total==7);
    assert(gx_boot_stat(&b,&s)&&s.known==0&&s.event_count==7&&
           s.events[4].attempt==2&&s.events[6].attempt==2);
}
int main(void)
{
    gx_boot b={0}; gx_boot_ops bad=ops; gx_boot_snapshot snap={0}; unsigned ctx=0;
    bad.drain=NULL;
    assert(gx_boot_step(NULL)==GX_BOOT_INVALID&&gx_boot_step(&b)==GX_BOOT_INVALID);
    assert(gx_boot_request_stop(&b)==GX_BOOT_INVALID&&!gx_boot_stat(&b,&snap));
    assert(!gx_boot_init(&b,&bad,&ctx)&&b.cookie==0);
    assert(!gx_boot_init(&b,&ops,NULL)&&b.cookie==0);
    assert(!gx_boot_init(&b,&ops,&b)&&b.cookie==0);
    assert(gx_boot_init(&b,&ops,&ctx));
    assert(!gx_boot_stat(&b,&b.state)&&!gx_boot_init(&b,&ops,&ctx));
    assert(gx_boot_request_stop(&b)==GX_BOOT_STOPPED_NO_OBLIGATIONS);
    assert(gx_boot_step(&b)==GX_BOOT_STOPPED_NO_OBLIGATIONS);
    cleanup_stop_control();
    /* All 8^5 scripted combinations, plus three stop boundaries. */
    const unsigned cuts[]={0,2,7,UINT32_MAX};
    for(unsigned code=0;code<32768;code++) for(unsigned i=0;i<4;i++) scenario(code,cuts[i]);
    assert(scenarios==131072&&retained+refused+normal+empty==scenarios&&events==reentrant&&bounds==2);
    printf("BOOT PASS scenarios=%u events=%u reentrant=%u retained=%u refused=%u retired=%u empty=%u max40=%u cleanup_stop=PASS\n",
           scenarios,events,reentrant,retained,refused,normal,empty,bounds);
    return 0;
}
