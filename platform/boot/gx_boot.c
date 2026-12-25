#include "gx_boot.h"
#include <stddef.h>
#include <string.h>
#define GX_BOOT_COOKIE UINT32_C(0x47584254)

static bool intersects(const void *av, size_t an, const void *bv, size_t bn)
{
    uintptr_t a=(uintptr_t)av, b=(uintptr_t)bv;
    return a<=b ? b-a<an : a-b<bn;
}
static bool valid(const gx_boot *b) { return b && b->cookie==GX_BOOT_COOKIE; }
static void phase(gx_boot *b, gx_boot_phase p)
{
    if(b->state.phase!=p) { b->state.phase=p; b->state.attempts=0; }
}
static void failure(gx_boot *b, gx_boot_cause cause)
{
    if(b->state.failure==GX_BOOT_CAUSE_NONE) {
        b->state.failure=cause;
        b->state.failure_stage=b->state.phase;
    }
}
static void retained(gx_boot *b, gx_boot_cause cause)
{
    b->state.retention=cause;
    b->state.retained_stage=b->state.phase;
    phase(b,GX_BOOT_RETAINED);
}
static void rollback(gx_boot *b)
{
    if(b->state.known&GX_BOOT_APP) phase(b,GX_BOOT_DRAIN);
    else if(b->state.known&GX_BOOT_RESOURCE) phase(b,GX_BOOT_RETIRE);
    else if(b->state.failure!=GX_BOOT_CAUSE_NONE)
        phase(b,b->state.ever_owned ? GX_BOOT_REFUSED_RETIRED : GX_BOOT_REFUSED_NO_OBLIGATIONS);
    else phase(b,b->state.ever_owned ? GX_BOOT_LOCAL_RETIRED_REMOTE_UNVERIFIED : GX_BOOT_STOPPED_NO_OBLIGATIONS);
}
bool gx_boot_init(gx_boot *b,const gx_boot_ops *ops,void *ctx)
{
    if(!b || !ops || !ctx || b->cookie ||
       intersects(b,sizeof(*b),ops,sizeof(*ops)) || intersects(b,sizeof(*b),ctx,1) ||
       !ops->prepare || !ops->parse || !ops->start || !ops->drain || !ops->retire) return false;
    memset(b,0,sizeof(*b)); b->ops=*ops; b->ctx=ctx;
    b->state.phase=GX_BOOT_PREPARE; b->cookie=GX_BOOT_COOKIE; return true;
}
gx_boot_phase gx_boot_request_stop(gx_boot *b)
{
    if(!valid(b)) return GX_BOOT_INVALID;
    if(b->busy) return GX_BOOT_BUSY;
    switch(b->state.phase) {
    case GX_BOOT_PREPARE: case GX_BOOT_PARSE: case GX_BOOT_START: case GX_BOOT_RUNNING:
        b->state.stop_requested=true; rollback(b); break;
    case GX_BOOT_DRAIN: case GX_BOOT_RETIRE:
        b->state.stop_requested=true; break;
    default: break;
    }
    return b->state.phase;
}
bool gx_boot_stat(const gx_boot *b,gx_boot_snapshot *out)
{
    if(!valid(b)||b->busy||!out||intersects(b,sizeof(*b),out,sizeof(*out))) return false;
    *out=b->state; return true;
}
gx_boot_phase gx_boot_step(gx_boot *b)
{
    gx_boot_cb cb; gx_boot_cb_result r; gx_boot_event *e; gx_boot_phase p;
    uint32_t before, attempt, acquired=0;
    bool cleanup=false;
    if(!valid(b)) return GX_BOOT_INVALID;
    if(b->busy) return GX_BOOT_BUSY;
    p=b->state.phase;
    switch(p) {
    case GX_BOOT_PREPARE: cb=b->ops.prepare; acquired=GX_BOOT_RESOURCE; break;
    case GX_BOOT_PARSE: cb=b->ops.parse; break;
    case GX_BOOT_START: cb=b->ops.start; acquired=GX_BOOT_APP; break;
    case GX_BOOT_DRAIN: cb=b->ops.drain; cleanup=true; break;
    case GX_BOOT_RETIRE: cb=b->ops.retire; cleanup=true; break;
    default: return p;
    }
    if(b->state.event_count>=GX_BOOT_MAX_EVENTS || b->state.attempts>=GX_BOOT_ATTEMPTS) {
        retained(b,GX_BOOT_CAUSE_JOURNAL_LIMIT); return b->state.phase;
    }
    before=b->state.known;
    attempt=++b->state.attempts;
    b->busy=true; r=cb(b->ctx);
    switch(r) {
    case GX_BOOT_CB_DONE:
        b->state.known|=acquired; b->state.ever_owned|=acquired;
        switch(p) {
        case GX_BOOT_PREPARE: phase(b,GX_BOOT_PARSE); break;
        case GX_BOOT_PARSE: phase(b,GX_BOOT_START); break;
        case GX_BOOT_START: phase(b,GX_BOOT_RUNNING); break;
        case GX_BOOT_DRAIN: b->state.known&=~(uint32_t)GX_BOOT_APP; rollback(b); break;
        case GX_BOOT_RETIRE: b->state.known&=~(uint32_t)GX_BOOT_RESOURCE; rollback(b); break;
        default: break;
        }
        break;
    case GX_BOOT_CB_REFUSED:
        if(cleanup) retained(b,GX_BOOT_CAUSE_REFUSED);
        else { failure(b,GX_BOOT_CAUSE_REFUSED); rollback(b); }
        break;
    case GX_BOOT_CB_RETRY:
        if(attempt==GX_BOOT_ATTEMPTS) {
            if(cleanup) retained(b,GX_BOOT_CAUSE_RETRY_LIMIT);
            else { failure(b,GX_BOOT_CAUSE_RETRY_LIMIT); rollback(b); }
        }
        break;
    case GX_BOOT_CB_OWNED_FAILURE:
        if(!acquired) retained(b,GX_BOOT_CAUSE_BAD_RESULT);
        else {
            b->state.known|=acquired; b->state.ever_owned|=acquired;
            failure(b,GX_BOOT_CAUSE_OWNED_FAILURE); rollback(b);
        }
        break;
    case GX_BOOT_CB_AMBIGUOUS: retained(b,GX_BOOT_CAUSE_AMBIGUOUS); break;
    default: retained(b,GX_BOOT_CAUSE_BAD_RESULT); break;
    }
    e=&b->state.events[b->state.event_count++];
    e->stage=p; e->next=b->state.phase; e->result=r; e->attempt=attempt;
    e->known_before=before; e->known_after=b->state.known;
    b->busy=false; return b->state.phase;
}
