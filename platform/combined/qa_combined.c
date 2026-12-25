/* Own single-process synthetic QA aggregator; no device APIs. */
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

/* Existing fixture sources are built as separate translation units with
 * only their main symbol renamed. Their assertions, worker, watchdogs,
 * and process-exit behavior are unchanged. Each is called at most once. */
int gx_combined_smoke_main(int argc,char **argv);
int gx_combined_parts_main(void);

typedef enum {
    BEGIN=0,SMOKE_RUNNING,SMOKE_NONZERO,SMOKE_RETURNED_ZERO,
    PARTS_RUNNING,PARTS_NONZERO,BOTH_RETURNED_ZERO
} phase;
_Static_assert(ATOMIC_INT_LOCK_FREE==2,"ordinary atomic progress required");
static atomic_uint progress=ATOMIC_VAR_INIT(BEGIN);
static atomic_int result=ATOMIC_VAR_INIT(0);

/* On ordinary process exit, the observer may execute on the parts worker,
 * not the original owner. It observes only atomic aggregate progress; never
 * touches the owner journal, queue, fake provider, pthread lifetime, or
 * caller buffers. No attempt to keep running or clean ambiguous leases.
 * A signal, abort, _Exit, or hard watchdog kill need not run atexit.
 * External harness requires both exit status 0 and the complete PASS line. */
static void report_process_exit(void){
    unsigned p=atomic_load_explicit(&progress,memory_order_acquire);
    switch((phase)p){
    case BEGIN:
        puts("COMBINED INCOMPLETE smoke=NOT_RUN parts_dispatch=NOT_RUN");break;
    case SMOKE_RUNNING:
        puts("COMBINED INCOMPLETE smoke=UNRETURNED parts_dispatch=NOT_RUN");break;
    case SMOKE_NONZERO:
        printf("COMBINED INCOMPLETE smoke=RETURNED_NONZERO code=%d parts_dispatch=NOT_RUN\n",
               atomic_load_explicit(&result,memory_order_relaxed));break;
    case SMOKE_RETURNED_ZERO:
        puts("COMBINED INCOMPLETE smoke=PASS parts_dispatch=NOT_RUN");break;
    case PARTS_RUNNING:
        puts("COMBINED INCOMPLETE smoke=PASS parts_dispatch=UNRETURNED");break;
    case PARTS_NONZERO:
        printf("COMBINED INCOMPLETE smoke=PASS parts_dispatch=RETURNED_NONZERO code=%d\n",
               atomic_load_explicit(&result,memory_order_relaxed));break;
    case BOTH_RETURNED_ZERO:
        puts("COMBINED PASS smoke=PASS parts_dispatch=PASS scenarios=2/2 (synthetic only)");break;
    default:
        puts("COMBINED INCOMPLETE invalid aggregate progress");break;
    }
    (void)fflush(stdout);
}
static void mark(phase p){atomic_store_explicit(&progress,(unsigned)p,memory_order_release);}
static int failed(phase p,int code){
    atomic_store_explicit(&result,code,memory_order_relaxed);mark(p);return code;
}
int main(int argc,char **argv){
    /* Both fixtures are post-native CRT only. Existing smoke test-only
     * command controls pass through unchanged; no parts run after any
     * nonzero return or process exit from the first fixture. */
    if(atexit(report_process_exit)!=0){
        puts("COMBINED INCOMPLETE smoke=NOT_RUN parts_dispatch=NOT_RUN observer_unavailable");
        return 5;
    }
    mark(SMOKE_RUNNING);
    int rc=gx_combined_smoke_main(argc,argv);
    if(rc)return failed(SMOKE_NONZERO,rc);
    mark(SMOKE_RETURNED_ZERO);
    mark(PARTS_RUNNING);
    rc=gx_combined_parts_main();
    /* The existing owner watchdog can return 1 before worker join. Never
     * continue, recycle context, or invent closing it; main returns to CRT. */
    if(rc)return failed(PARTS_NONZERO,rc);
    mark(BOTH_RETURNED_ZERO);
    return 0;
}
