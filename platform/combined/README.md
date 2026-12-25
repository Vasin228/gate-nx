# Optional combined synthetic QA

Run both existing integration fixtures in one process, without running the
ordinary independent checker again. Nine portable cores are linked, and
only the `main` symbols of the existing smoke+journal and parts+dispatch
tests are renamed at compile time. Their sources, assertions, real worker
thread, and shutdown behavior are unchanged.

From the repository root in a POSIX shell:

```sh
sh platform/combined/check.sh host
ASAN_OPTIONS=detect_leaks=0 sh platform/combined/check.sh sanitize
sh platform/combined/check.sh link
```

The host modes require GCC or Clang, POSIX threads, GNU coreutils `timeout`,
and, for the sanitizer mode, ASan/UBSan. The script starts one executable
with an external 150-second limit and a five-second forced-kill fallback.
If an external deadline is unavailable, the script refuses host execution.
The original parts test has internal watchdogs, but its final
`pthread_join` is not a timed join.

The link mode requires an existing devkitPro installation with devkitA64 and
libnx (`DEVKITPRO`; optional `DEVKITA64`) and only links an AArch64 ELF.
It does not execute, package, or deploy it. A native time limit and native
runtime behavior have not been established. Each run uses a new output
directory; set `OUT_DIR` to a new path when repeating.

The single-process aggregate reports PASS only after both fixture entry
points actually return zero. The checker requires zero process exit, the
two individual expected pass summaries, exactly one aggregate summary as
the last line, and no stderr. The normal case includes 16,916 smoke
checks and 1,037 submitted/collected parts-dispatch jobs.

On ordinary process termination, the aggregate's `atexit` observer reads
only atomic progress. A pre-return assertion may exit the entire process
from the parts worker; the observer reports UNRETURNED rather than a pass,
without touching its owner-thread journal, queue, or fake provider.
A nonzero fixture return prevents further testing; no cleanup of an
ambiguous lease is invented. A hard timeout, signal, or abnormal termination
may omit the summary and is never a successful run.

The smoke fixture's existing failure controls remain available through its
entry arguments; this optional checker runs only its normal successful
case. The tests use invented data, fake provider calls, invented telemetry
ticks and logical resource costs. No game code/assets, actual file-provider
access, real playback, GPU frames, console interactions, or FPS
measurements are involved.

## Diagnostic NRO hardware result

A separately packaged diagnostic NRO using the same two synthetic fixtures
was run on a physical Nintendo Switch on 2026-12-25. The project owner
reported `COMBINED PASS` and both fixture return values were zero. This
verifies the synthetic portable-code path on hardware, not the native
file/audio adapters, game loading, graphics or performance. The optional
checker documented above remains link-only in its native mode; this test
does not distribute the NRO or any game materials.
