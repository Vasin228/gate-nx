# Building the controller and audio adapters

These two modules can be tested independently of Abiotic Factor. They contain
no game code, assets, SDK libraries or recorded input/audio. The `gx_*.c`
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
directory, e.g. `OUT_DIR=build/input-audio-rerun sh platform/check.sh host`.

The host fixtures passed in normal and sanitizer builds. The controller fixture
uses generated stick positions and checks focus changes, reconnects and frame
ordering. The audio fixture uses a fake provider to check submit/release,
buffer ownership, shutdown and ambiguous service failures. Neither test sends
input to a console or plays audio.

## Switch target: compile and link, do not run

Use an existing devkitPro installation with devkitA64 and libnx. Set
`DEVKITPRO` to its root; the script uses `DEVKITA64` if set, otherwise
`$DEVKITPRO/devkitA64`. No SDK files are bundled. From the same shell:

```sh
sh platform/check.sh link
```

This builds two static libraries and links a separate AArch64 test ELF for each
one, then checks that each final ELF has no undefined symbols. It does not
package an NRO, deploy to a console, or run the native fixtures.

## Integration boundary

- **Controller:** one standard libnx pad. The input adapter owns the applet
  loop tick; do not pump it a second time. Held buttons and non-neutral sticks
  are suppressed on focus regain or controller changes until released/centered.
- **Audio:** 48 kHz interleaved stereo PCM16 only. Four 4 KiB aligned output
  slots remain owned by the service until it reports release. Focus loss stops
  the queue. An ambiguous service failure makes the adapter retain the affected
  storage instead of recycling it. The tests use numbers, not actual playback.
- These tests establish portable state behavior and native linkage, not game
  input bindings, an Unreal audio mixer, on-console playback, game boot or FPS.
