# GATE-nx Triangle (NOT GAME)

A standalone, project-authored homebrew diagnostic for the ordinary healthy
deko3d render/present/exit path. It is not Abiotic Factor, a port milestone
proving the original engine runs, or proof of the strict P5 runtime admission
gate. Its ARM64 ELF and NRO have been built; **a visible colored triangle
on a physical Switch was confirmed by a screenshot from the project owner**.
Normal exit, robustness and FPS remain unverified.

No original game files, copied game shaders, real saves, SDK sources,
generated shader binaries, or NRO are distributed here. The two GLSL shaders
and the application code are project-authored. The build generates the exact
own DKSH pair and an embedded header locally.

## Build offline

Use an existing official devkitPro installation containing devkitA64, libnx,
deko3d, and switch-tools, plus Python 3 and the official UAM shader compiler.
The verified source/toolchain basis is
[deko3d 0.5.0](https://github.com/devkitPro/deko3d/tree/373bfd43d8b2d805fa2eb7d406dbb823032df958),
[libnx 4.12.0](https://github.com/switchbrew/libnx/tree/v4.12.0), devkitA64
GCC 16.2.0 and
[UAM 1.1.0](https://github.com/devkitPro/uam/tree/5a5afc2bae8b55409ab36ba45be63fcb73f68993).
Other versions are not certified; unexpected shader output refuses rather
than accepting different executable shader bytes. No SDK patches or
automatic tool installation/downloads.

Set `DEVKITPRO`; `DEVKITA64` defaults to its `devkitA64` subdirectory.
`UAM` can name the official compiler executable (otherwise found on PATH).
The optional `DEKO3D_INCLUDE` and `DEKO3D_LIB` variables point to a separately
built/installed official deko3d header directory and archive, respectively;
defaults are the installed libnx include directory and libdeko3d.a.

From the repo root, choose a fresh output directory:

```sh
python3 diagnostics/triangle/build.py --out build/own-triangle
```

On Windows use an existing Python 3 executable with the same arguments
and your selected output directory. Output includes
`gate-nx-own-triangle-NOT-GAME.nro`; the build script does not copy, install,
or launch it. No icon or RomFS is added.

For a separate shader-compilation environment:

```sh
python3 diagnostics/triangle/build.py --out build/own-shaders --shaders-only
python3 diagnostics/triangle/build.py --out build/own-triangle \
  --shader-input-dir build/own-shaders
```

The optional directory is accepted only for the two exact documented
project-owned shader outputs, checked by SHA-256 and DKSH format before
embedding. It is not a loader for arbitrary shaders or game data.

## Normal-path scope and limits

- Requires an ordinary, focused, running full Application with the
  exclusive default NWindow; it refuses before graphics creation if
  the required Application context is unavailable.
- The intended image is one colored triangle on a plain background.
  Two independent 1280×720 RGBA8_UNORM images, actual native layout
  size/alignment, the two own shaders, vertex/uniform buffers, and two
  immutable per-image command lists. One outstanding acquired image.
- Ordinary native acquire, submit, signal/flush, finite fence-wait
  requests, then present only after an observed successful fence and
  healthy queue. These API returns are not evidence of displayed frames.
  Plus, applet exit/focus loss, or 600 returned present calls end the
  normal loop between frames. Native acquire/present can block.
- The requested own blocks are bounded to two images of at most 8 MiB
  each plus five 64 KiB blocks. This is not a hardware memory or VRAM
  measurement; SDK allocations and native hidden resources are separate.
- A healthy normal exit requires a fresh positive retirement fence with
  no acquired image, followed by the ordinary documented QueueWaitIdle
  and destruction order: queue, both command objects, command/data/code
  backing, swapchain, both image backings, device. This order follows
  the known normal API usage in the official
  [deko_basic example](https://github.com/switchbrew/switch-examples/blob/669786898205b7beb25ff1731e72982e6d0397d3/graphics/deko3d/deko_basic/source/main.c).
  An API return is not proof of kernel/compositor physical release.
- A partial creation, timeout, detected queue error or inconsistent
  ownership after graphics creation does not take this normal cleanup
  path or retry; the diagnostic uses the documented non-returning libnx
  diagnostic abort. This is not fault recovery. Official APIs may block,
  abort, or perform opaque internal cleanup on errors. Late faults may
  hang/abort during normal synchronous teardown. Internal queue mappings,
  physical retirement/release, and abnormal terminal ordering are not
  independently established.
- The owner-provided screenshot confirms visible triangle output from a
  hardware run. It does not confirm normal exit, frame counts, measured FPS,
  original game execution or save compatibility.

The previously verified diagnostic is a separate ordinary example;
its existence does not lift the port's strict runtime gate. Review
and separate hardware authorization are required before device testing.
