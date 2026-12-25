# Building the platform adapters and application coordinator

These modules can be tested independently of Abiotic Factor. They contain
no game code, assets, SDK libraries, recorded input/audio or game saves. The `gx_*.c`
cores use C11; the `*_nx.c` adapters call the public libnx API.

## Host tests

From the repository root in a POSIX shell, with GCC or Clang on a little-endian
host (set `CC` to a compiler executable if needed):

```sh
sh platform/check.sh host
ASAN_OPTIONS=detect_leaks=0 sh platform/check.sh sanitize
```

The second command requires AddressSanitizer and UndefinedBehaviorSanitizer;
leak detection was not part of this test. Each mode uses a new directory under
`build/`. To repeat without changing earlier outputs, set `OUT_DIR` to a new
directory, e.g. `OUT_DIR=build/platform-rerun sh platform/check.sh host`.

The host fixtures passed in normal and sanitizer builds. The controller fixture
uses generated stick positions and checks focus changes, reconnects and frame
ordering. The audio fixture uses a fake provider to check submit/release,
buffer ownership, shutdown and ambiguous service failures. The save fixture
simulates interrupted writes, corruptions and reopening using only generated
bytes and in-memory storage. The coordinator fixture links the actual portable
controller, audio and storage cores through synthetic providers to test
focus gates, exit, drain and failure handling together. No test sends input
to a console, plays audio, or opens real save files.

## Switch target: compile and link, do not run

Use an existing devkitPro installation with devkitA64 and libnx. Set
`DEVKITPRO` to its root; the script uses `DEVKITA64` if set, otherwise
`$DEVKITPRO/devkitA64`. No SDK files are bundled. From the same shell:

```sh
sh platform/check.sh link
```

This builds the static libraries and links a separate AArch64 test ELF for each
one, then checks that each final ELF has no undefined symbols. The coordinator
ELF links the other three static libraries in the same build. This does not
package an NRO, deploy to a console, or run the native fixtures.

## Integration boundary

- **Controller:** one standard libnx pad. The input adapter owns the applet
  loop tick; do not pump it a second time. Held buttons and non-neutral sticks
  are suppressed on focus regain or controller changes until released/centered.
- **Audio:** 48 kHz interleaved stereo PCM16 only. Four 4 KiB aligned output
  slots remain owned by the service until it reports release. Focus loss stops
  the queue. An ambiguous service failure makes the adapter retain the affected
  storage instead of recycling it. The tests use numbers, not actual playback.
- **Storage:** a project-owned two-slot generation format accepting only an
  explicitly supplied, dedicated, exclusive filesystem. Creation requires an
  empty root. Existing data must pass the expected layout and ownership checks;
  uncertain writes quarantine the current context. An incompatible owner or
  format is rejected, not modified. The wrapper does not mount filesystems,
  select accounts or delete or rename entries. Its CRC is for incidental
  corruption detection, not authentication. Recovery depends on the storage
  provider honoring the stated write/flush/commit and ownership contract.
- **Application coordinator:** combines input, audio and optional storage on
  the same owner thread. Only the input adapter pumps the applet loop. Audio
  and explicit storage requests are gated on the current focus/frame state.
  Storage, when enabled, borrows a caller-authorized, already-open dedicated
  filesystem; the coordinator never creates or mounts it. During shutdown,
  continue bounded shutdown calls while draining audio. If the result is
  faulted, retained audio buffers must not be reused; the adapter owns their
  storage until process exit. No implicit save is performed at shutdown.
- These tests establish portable state behavior and native linkage, not game
  input bindings, an Unreal audio mixer, actual game save compatibility, real
  hardware persistence, on-console playback, game boot or FPS.
