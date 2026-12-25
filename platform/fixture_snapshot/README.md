# Bounded generated fixture snapshot

Project-authored portable C11 component for a single, pre-existing, generated test file. It is deliberately separate from a session-owned borrowed file or a stronger provider closure contract. It does not read game data, parse a format, mount anything or implement gameplay.

## Contract

- The caller chooses a trusted, isolated working directory containing its own generated regular file named `gx-fixture-snapshot.bin`. The production routine has no pathname parameter and uses only `fopen(..., "rb")`. It does not authenticate path identity, prevent malicious replacement or assert the underlying file is immutable; do not call it on untrusted directories, devices or unknown files. Keep the working directory stable and do not concurrently mutate the fixture during a call.
- The caller supplies valid stable expected bytes and writable output capacity. Length is 1 through 65,536 bytes (length plus one must also fit in size_t); insufficient capacity/null/zero/oversized arguments refuse before allocation or file I/O. The private stage allocation is exactly length plus one byte; the single synchronous bounded read must report the exact expected length, EOF, no file error, and byte-for-byte equality. There is no pointer retention or global mutable state. The caller keeps its spans live and serializes mutation; overlap of valid expected/output spans is allowed because comparison precedes publication.
- Every acquired local `FILE` receives exactly one `fclose` attempt. A successful local close and all verification gates are required before copying the stage into caller output. Every failure leaves output unchanged; a close error overrides an otherwise known result, no second close or retry of the invalidated stream. The local synchronous scratch is freed in every acquired-allocation return path. This is local stdio retirement only, **not** physical or remote release confirmation. No local result grants permission to close or reuse any separately owned resource. No wall-clock deadline or cancellation guarantee for synchronous stdio.
- Standard C file and memory APIs only. This module never creates, writes, deletes, renames, or mounts files and does not change working directory. It has no native SDK, hardware, game assets or file-format dependency. The fixture generator is separate QA.

## Build and test (host only)

The portable core is just `gx_fixture_snapshot.c/.h`. On a Linux host with Python 3 and a C compiler:

```sh
python3 check.py
python3 check.py --sanitizers
# Only if the host cannot run LeakSanitizer:
python3 check.py --sanitizers --no-leak-check
```

The checker creates fresh isolated directories and exact generated input bytes, compiles the actual component and a separate QA translation unit, asserts actual exit status and expected PASS marker, verifies file names/sizes/SHA-256 remain unchanged, and discards only its own temporary scratch. Tests cover exact and maximum length, one byte, missing/empty/short/long (including one byte past the maximum accepted size)/modified files, destination boundaries/aliasing, invalid arguments and allocation/read/EOF/close fault controls. Fault controls are scoped to the actual snapshot translation unit via a QA-only forced include (`qa_fixture_redirect.h`); the QA translation unit, libc and sanitizer runtime retain ordinary symbols. Both translation units and the link use the requested sanitizer profile. Exact operation counts remain mandatory, and unrelated stdio queries in QA must not affect them. Simulated close errors happen after a single actual close, not by leaving a live stream or pretending to verify a remote closure.

The optional leak-check exclusion is explicit; allocation/free balance is independently asserted by the QA redirects. Host-tested only. No ARM64 SDK build, NRO, device execution, physical resource closure, original engine startup or game compatibility has been established.
