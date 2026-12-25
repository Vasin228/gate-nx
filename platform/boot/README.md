# Own boot/session transaction coordinator

This is a portable application transaction, not an engine bootstrap. It uses
caller-implemented typed callbacks; no platform or process launch API, file,
network, device, memory allocation, parser, or application implementation is
inside the coordinator. A concrete adapter can call its already-qualified
resource, metadata and app lifecycle on the same live owner.

Initialize fresh zero storage with a stable, disjoint callback context and
complete ops table. The owner serializes all access for the entire transaction
(including completion and subsequent observation); there is no internal thread
identification or synchronization. No direct mutation/copy/reinitialization
of the live object. Callback code must not directly modify the boot object or
throw/longjmp across it, and callback/owner lifetimes must outlive the ledger.
The callback contract is cooperative: each call must return or the caller
remains blocked; the coordinator cannot impose a time limit on callback code.

## Results and known obligations

- Prepare DONE acquires the resource obligation, start DONE acquires the app
  obligation, parse DONE acquires nothing. Metadata remains inside the
  caller's context/resource; parse must never establish an independent lifetime.
- REFUSED during prepare/parse/start is a known no-new-obligation failure;
  prior obligations remain and reverse cleanup is selected. OWNED_FAILURE is
  valid only for prepare/start, where the failing callback certifies that a
  known new obligation was established and can be drained/retired. A partial
  acquisition with unknown obligation or uncertain safe cleanup is AMBIGUOUS.
- RETRY certifies the current obligation ledger remains exact and no ambiguous
  operation escaped; known internal progress (e.g. partial drain) is allowed.
  At most eight calls per stage, including the first; exhausting forward retries
  is a known failure, exhausting cleanup retries retains the context.
- Drain DONE proves the owner's app obligation ended; retire DONE proves the
  owner's resource obligation ended locally. Any cleanup REFUSED, unexpected
  OWNED_FAILURE/unknown code, or AMBIGUOUS retains context with no later calls.
  No physical handle or remote release is inferred, including any underlying
  platform void-close. The known bitmap indicates only confirmed obligations;
  a retained stage may have additional unknown obligations or effects.
- A successful run pauses in RUNNING, then owner stop selects drain before
  retire. Stop during forward work skips not-yet-entered steps, cleans up only
  confirmed obligations. Stop during cleanup does not reset its attempt count.
  A non-callback stop never fabricates a journal callback event.
- Terminal outcomes distinguish stop/refusal before any acquisition, local
  retirement (remote unverified), known failure followed by local retirement,
  and retained. RETAINED is terminal and forbids automatic cleanup, free,
  retry, or reuse; external recovery requires a separate qualified contract.

One step calls at most one callback; no internally waiting or spinning. The
fixed 40-event journal records actual stage/attempt/result/known mask before
and after/next phase; a stop request and failure/retention causes are recorded
separately. Reentrant step/stop/stat/init fail without mutating outputs or
calling another callback. Caller must provide valid naturally aligned nonaliasing
storage; no raw-pointer validation beyond basic local overlap guards.

QA uses only synthetic scripted provider outcomes and a separate reference
ordered-segment model. All 8^5 combinations with four cut schedules verify
known obligation masks, order, exact journal, retention and terminal stability,
including maximal eight attempts per stage and no app/resource execution
on stop-before-prepare. Native build is link-only, no native device, game or
hardware execution. Host results test the portable generic coordinator only.
