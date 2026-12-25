# GATE-nx reusable own graphics component, bounded ordinary path

The first reusable C ABI extracted from the two project-authored demonstrations, implemented as a native static library and separate actual consumer ELF. **Link-only, not an NRO or a game renderer.** The original [triangle](../../diagnostics/triangle/) and [surface](../../diagnostics/surface/) diagnostics remain unchanged. The earlier triangle image was visible on hardware, whereas the separate surface NRO and this component have not been run on Switch. No game code, assets, SDK changes, driver bypass, physical release proof, FPS or strict P5 runtime admission.

## API and ownership

Include `gx_renderer.h` (ABI 1); link `libgx_renderer.a` plus the installed official deko3d/libnx libraries. The library stores one process-local native session with an exclusive window and owner thread. Calls must be serialized, non-reentrant and owner-only; no concurrent reads, mutation, other renderers or window ownership. Only the first invocation in an unused process session may interpret REFUSED as a pre-create refusal and correct its inputs. Once device creation has been attempted, all repeated open calls return REFUSED (no **new** create), including after apparent normal API teardown or quarantined failure. This does not imply absence or release of prior obligations, never authorizes reuse or loader exit. Invalid-phase calls after poison also refuse without graphics side effects; they are not recovery. This is a reusable interface, not arbitrary GPU resource allocation or a multi-session renderer.

The pure `gx_render_check_scene` validates exact input shapes before native create: 1..512 position3/UV2/tint3 float vertices (32 bytes/vertex), 3..1536 uint16 indices (multiple of 3; index < vertex_count), 1..8 nonempty ordered draw spans exactly partitioning the indices, a finite column-major mat4 UBO and a strictly bounded positive-W clip volume with margin. Tint and UV are finite in [0,1]. It admits only a caller-owned RGBA8_UNORM texture, width and height independently 8..128 multiples of 8, exact byte count (max 65,536). Formats, nearest/clamp sampling, depth test/write and dimensions 1280x720 are fixed. Unsupported data does not silently select stubs. The caller must supply valid live readable aligned mutually disjoint objects; logical pointer arithmetic checks are not arbitrary memory validation. Input must be stable through synchronous open. All data copied into renderer-owned GPU/code/staging buffers before actual recording/submission; only counts/shape/draw ranges copied to the plan. No external pointers retained or mutation API offered.

```
check_scene(scene) -> REFUSED or OK (no native calls)
open(scene)        -> first-unused REFUSED (pre-create), repeated REFUSED (no new create), OK after positive upload fence, or QUARANTINED
submit(1)          -> OK after acquire/submit/signal/flush or REFUSED (no new acquire), or QUARANTINED
poll()             -> TIMEOUT (retry), OK (positive fence, READY), REFUSED (invalid phase), QUARANTINED
present()          -> OK (returned healthy API call, IDLE), REFUSED, QUARANTINED
retire_begin()     -> OK only from IDLE, no acquired image
retire_poll()      -> positive fresh final fence or TIMEOUT/refuse/quarantine
close()            -> OK only from positive retired phase and full healthy inventory
get_snapshot(out)  -> phase, returned present count and historical attempted MemBlock request bytes, no graphics native calls
```

A fresh frame gate is a **caller assertion**, not a minted token or proof of freshness. The input/app owner must supply it only after its current running/focused observation; the component checks ordinary Application/focus but does not pump applet or attest the caller's prior observation. All fence requests are bounded to 20 calls with a requested 50ms per upload/frame/retirement. Upstream calls can block/abort; **not a wall-clock deadline**. On a returned uncertain failure, retain a poisoned session, no future queue calls or ordinary frees. Caller must not return to loader pretending ambiguous handles have been released. The separate own consumer uses the documented libnx diagnostic abort only for terminal error (may itself abort/hang). The API itself never calls process exit, the diagnostic abort, input update or applet loop. No fault recovery or thin kernel/raw-ioctl path. The earlier stricter P5 admission remains closed due to opaque mapping and release.

## Actual backend and consumer

The existing ordinary deko3d resource model is retained: two RGBA8_UNORM presentable color layouts, one shared ZF32 depth render attachment, one checked variable-sized block-linear RGBA8 texture, seven 64KiB shader/data/staging/command MemBlocks. Real layout queries occur before allocating project blocks. Maximum requested own MemBlock bytes is 25,690,112; actual native layout size or queue/window usage is not measured. Virtual extent/cache-mode checks cover only our own exposed allocations. DATA spans: UBO[0,64), VBO[256,16640), IBO[16640,19712), image descriptor[19712,19744), sampler descriptor[19744,19776). Actual VB/IB extent and texture copy row pitch/layer stride derive from admitted plan; separate backing/owned immutable command lists. Native command recording uses the variable draw-span loop (1..8, each supported triangle-list range), true depth attachment, descriptor sets and original project-owned shader pair. Upload uses real CopyBufferToImage before positive separate fence; no frame acquire prior to that. Normal release: positive retirement fence, no acquired image, healthy queue, WaitIdle and recheck, QueueDestroy, three command objects, nine non-swapchain memory blocks, SwapchainDestroy, two color backing blocks, DeviceDestroy. Normal API calls returned, not physical remote release proof.

`own_consumer.c` is an actual separate native consumer (not a fake driver): 9 vertices, 9 indices in 3 draw spans, 32x48 RGBA generated in memory (6144 bytes, pitch 128), fixed shader and nontrivial transform. It owns the ordinary Application gate and applet/input loop, calls all nine public APIs, finishes acquired frame before rechecking focus, permits Plus/normal exit/cap (300 returned present calls), then explicitly retires and closes. It links the static library archive; no NRO generation or execution.

Existing [`platform/app/gx_app.h`](../app/gx_app.h) makes the input provider the sole owner of its applet hook and coordinates audio/save. The renderer does not change it or call its provider; a future same-owner integration may admit a frame only on a fresh focused caller gate (and current observation), never pump applet twice. Complete acquired frame and explicitly retire before final normal return. A quarantined audio/save/graphics obligation cannot be converted into a clean process exit by another module's local success. No integrated real audio/save/GPU I/O claim.

## Build and verify offline

From this directory, using Python 3 and a pre-existing, official devkitPro installation:

```sh
export DEVKITPRO=/opt/devkitpro
export UAM=/path/to/uam
python3 build.py --out native-local
```

Set DEVKITPRO/UAM to your own installation locations; optional DEVKITA64, DEKO3D_INCLUDE and DEKO3D_LIB support official providers in nondefault locations. The recipe works on Windows Python with corresponding environment variables. A fresh output directory is required. `--shaders-only` compiles/verifies the project-authored GLSL without the Switch SDK. `--shader-input-dir` admits only exact pinned compiler outputs of these own shaders, generated separately with the documented tool. No generated DKSH, headers, SDK or binaries included. Compiles own contract/backend as two objects, archives only those two, compiles separate consumer TU and links with genuine official backend. No nacptool, elf2nro, NRO, device action or execution.

Verified toolchain: [deko3d 0.5.0](https://github.com/devkitPro/deko3d/tree/373bfd43d8b2d805fa2eb7d406dbb823032df958), libnx 4.12.0, devkitA64 GCC 16.2.0, [UAM 1.1.0](https://github.com/devkitPro/uam/tree/5a5afc2bae8b55409ab36ba45be63fcb73f68993). Same own vertex/fragment GLSL pair as the indexed surface. Two distinct native builds produced ten byte-identical artifacts. The reference archive is 28,972 B SHA-256 `3cf25cc65d59b4f1f0f12a540f7caaaf4f0981ab9542d289f469f31effdc1af7`; separate link-only ELF 2,916,592 B SHA-256 `ee88fb672da9e0fa5e522f8dff717471a648ede83cbbef2dfa526c220c6f0fa9`, no unresolved symbols. Other compiler versions may change native binary bytes; build refuses shader-byte drift.

Portable host verification (no Switch SDK, no native graphics API calls):

```sh
python3 check_host.py --out host-local
python3 check_host.py --out host-san --sanitize
```

Use a C11 host compiler (`CC` optional). This checks maximum/minimum layouts, refusal preserving the plan output, nonfinite/out-of-clip values, index/span bounds, and the **exact consumer payload** extracted from its own source. The extractor intentionally refuses changed source markers and generates a host test of scene inputs, not a graphics API mock. GCC 14.2 host normal + ASan/UBSan passed. If local LSan is unavailable under ptrace, explicitly use `--no-leak-check` with `--sanitize` (this was needed in the verification environment; no leak check claimed). No existing CI modules changed; use these isolated commands for this module.

Native static verification of the reference build inspected the actual direct native calls, data-dependent draw-loop arguments, positive upload/retirement checks, all consumer normal returns before resource attempt or after successful normal close, and 18 normal cleanup operations. That is not GPU execution or physical release proof. No NRO or device run.
