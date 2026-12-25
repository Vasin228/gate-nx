# Session-owned read-only reader and logical-loan ledger

Standalone own portable C and pthread module. A caller-owned immutable read resource stays live for the complete reader session. This module has **no open/close/free callback**, no filesystem, no mount and no physical handle. Logical loans are not physical handle claims; never translate a loan retirement to a remote close confirmation or reuse it as a stronger provider's close status.

## Contract

- Stable zeroed same-address context, caller-selected distinct nonzero domain and generation, actual live initializing pthread is sole owner. Caller publishes initialized context safely, keeps all resource/provider state and typed buffers valid/disjoint, and never invokes after owner exit or pthread identity reuse. No reentry. A foreign thread checks only immutable identity and refuses.
- Four bounded logical loan slots. Borrow copies a typed domain/generation/nonzero monotonic serial/slot identity and immutable total. No backend acquisition. Stale/foreign identities reject, no wrap. Exact loan release only marks its local slot retired; no callback, no physical close, no claim of remote release. Active loans prevent session teardown, and callback reentry refuses every operation.
- Exact nonzero in-range read <=64KiB via owner's synchronous callback. Provider must fill exactly the reported bytes within its supplied session stage, no data into external output directly. Known callback results cannot retain stage or count after return. Reader publishes exact known OK only; short/IO/cancel leave caller data/count unchanged. Optional caller-owned atomic cancel checked before/after callback; no interrupt promise, late cancel after final check may complete OK. Cancel pointer is never passed to backend.
- Ambiguous/invalid callback result permanently quarantines all live logical loans, session, resource, owned stage **and owned actual-count object**. In the unknown-result branch reader does not even inspect count after callback returns, because unknown backend may retain it. Known count > request also quarantines. No further backend calls, release, loan reuse or shutdown; owner-only diagnostic snapshot remains available without touching stage/count. Caller retains entire domain until process exit, never reclaims on timeout or thread join alone.
- Normal session shutdown only after all loans retired, no active callback; returns distinctly `GX_SR_LOCAL_RETIRED_REMOTE_UNVERIFIED`, not a physical close status. It seals only local reader capability, invokes no callback, transfers/frees no underlying resource. Subsequent operations stop. Separate resource lifecycle remains caller's responsibility; any actual remote disposition needs its own qualified contract. No retry of an invalidated/unknown closure or pretending a void API returned success.

## Minimal build and QA

Portable C11 host, e.g.:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -pthread gx_session_reader.c qa_session_reader.c -o qa_session_reader
./qa_session_reader
```

The generated own numeric memory fixture exercises 8192 repeated loan retire/reborrow cycles, 8193 exact reads and 270124275 byte-oracle checks, 8197 stale refusals, 49 controls/refusals, three retained ambiguity domains and two local-only teardowns. Actual pthread wrong-role check alongside owner reads, actual cooperative running-cancel signal, reentrant callback probes and a deliberately asynchronous ambiguity writer retaining stage/count prove tested lifetimes; no hardware claim. Normal three runs, ASan/UBSan and TSan passed on GCC14 host; no LeakSanitizer claim.

ARM64 link-only compiled twice with ordinary SDK pthread and C memory APIs: archive and QA ELF byte-identical across two builds, no final undefined symbols. Provider object imports only memcpy, memset, pthread_equal, pthread_self. Native QA not executed, no NRO or device. No actual remote resource or FS closure asserted.
