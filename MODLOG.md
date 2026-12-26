# GATE-nx MODLOG (`gate-nx`, base `e7ae6a8`)

## 2026-12-26 — Workspace Consolidation & First Stock ARM64 Link of `app_renderer`

### Context
- Recovered repo state after Codex subscription ended. Dots (`aeon`/`orbit`, thread `6b2d4158-bec0-83eb-8534-98ad763721b9`) cloud chat transcripts are not stored locally; latest local Codex rollouts end 2026-12-24.
- Cloned canonical `https://github.com/Vasin228/gate-nx` (`e7ae6a8`) into single working directory `D:\Anti\gate-nx`.
- Existing local P1/P2 private artifacts remain intact in `D:\Anti\GATE-nx-native-P1-20261224\private` (150 batches through `p5-renderer-component-v1`, 2026-12-25 23:58).

### Verified Baseline (WSL Ubuntu 24.04)
- `platform/check.sh host` (LF copy): PASS (all 12 modules + smoke 3/3 + parts-dispatch). Note: Windows checkout adds CRLF to `platform/check.sh`, causing `set: Illegal option -` under POSIX `sh`.
- `platform/check.sh link` (LF copy): PASS (14/14 ARM64 link-only ELFs, 0 unresolved).
- `platform/renderer/check_host.py`: PASS.
- `platform/app_renderer/check_host.py`: PASS (synthetic provider + binder compile-only).
- `platform/fixture_snapshot/check.py`: PASS (17/17 cases).

### Root Cause & Fix
- WSL `/opt/devkitpro` packages `deko3d 0.5.0-1` (Nov 2023), which lacks `dkImageFormatGetFlags` and `DkImageFormatFlags_IsDepth` added prior to pinned commit `373bfd43d8b2d805fa2eb7d406dbb823032df958`.
- Built official `fincs/dekotools` (meson/ninja) and pinned `deko3d 373bfd43` locally into gitignored `build/deko3d-373bfd43-dist/` (`libdeko3d.a` SHA-256 `20fe75048932ef09efbe0bb173791d5c59fe08bb0f1c8a8517c70a9b5251c7ed`), leaving `/opt/devkitpro` untouched.
- Fixed real include-order bug in 3 build scripts so `DEKO3D_INCLUDE` precedes `$DEVKITPRO/libnx/include` (previously GCC always picked the older packaged `deko3d.h` even when `DEKO3D_INCLUDE` was set):
  - `platform/renderer/build.py`
  - `platform/app_renderer/build_native.py`
  - `diagnostics/surface/build.py`

### Build Proof (devkitA64 GCC 15.2.0, libnx 4.12.0, deko3d `373bfd43`, UAM 1.1.0)
- `vert` DKSH: `88741430d202f7e1270ef12bcbc2fd4e081fb7a18e927203cae962dfda1eb1d4` (exact pin match)
- `frag` DKSH: `aba7bd6f1b74ab302ef81e4e1090e59d1df797b277a16ca14cdb89e209bf32e0` (exact pin match)
- `build/renderer-native-1798281417/libgx_renderer.a`: `29,476 B`, SHA-256 `0e6808dddd926e5fa80916d5a674d102e411f85ba38c22013dd30f0ca681db75`
- `build/renderer-native-1798281417/gx-renderer-own-consumer-link-only.elf`: `3,996,256 B`, SHA-256 `fb3d05a256d6c5860154bb31574915d02488ef6285599b65662dbb3be78f34dd` (0 unresolved)
- `build/app-renderer-native-1798281417/gx-app-renderer-own-consumer-link-only.elf`: `4,129,376 B`, SHA-256 `6b072ba991f69902139a6d1c3ab0c279c1648b0792018ca1cefc16e71bc38072` (first ARM64 link of `app_renderer`, 0 warnings, 0 unresolved)
- `build/surface-native-1798281417/gate-nx-own-surface-NOT-GAME.nro`: `184,376 B`, SHA-256 `c6838ce056151eea0ee759872c207103509ea7b5afe6488f462e5504a53344df` (0 unresolved)
- Note: devkitA64 15.2.0 differs from Codex's 16.2.0 reference build, so binary SHA-256 values differ while shader DKSH hashes match identically.

### Do Not Repeat
- Do not run `platform/renderer/build.py`, `platform/app_renderer/build_native.py`, or `diagnostics/surface/build.py` against WSL's packaged `deko3d 0.5.0-1` without setting `DEKO3D_INCLUDE` and `DEKO3D_LIB` to `build/deko3d-373bfd43-dist`.
- Do not run `wsl bash -s` with CRLF stdin or run `platform/check.sh` with CRLF line endings.

### Hardware Run — `diagnostics/surface` (`2026-12-26`, Switch FW `23.6.0` / 4IFIR)
- Uploaded `build/surface-native-1798281417/gate-nx-own-surface-NOT-GAME.nro` (`184,376 B`, SHA-256 `c6838ce056151eea0ee759872c207103509ea7b5afe6488f462e5504a53344df`) to `sdmc:/switch/gate-nx-own-surface-NOT-GAME.nro` and verified remote SHA-256 match.
- Launched via Title Override (`010021c000b6a000`, `hbmenu 3.6.1-nvn`). Note: `/process/launch_nro` returned `pmshellLaunchProgram failed: 0xf5800a08` on this setup; manual `R+A` Title Override into `hbmenu` works.
- **Visual PASS**: dark background, warm orange/amber front 3D panel (drawn first) cleanly occluding cyan/blue rear 3D panel (drawn last) via real `ZF32` depth test/write; crisp 8x8 checker+gradient `64x64 RGBA8` block-linear texture upload; 60 Hz (`GPU 16% @ 461 MHz`, `CPU 12% @ 816 MHz`, `39 C`).
- **Normal exit PASS**: returned cleanly to `hbmenu` (`pid 144`, `MEM` back to `1599/2047 MBs`) after the 600-frame cap / `+` exit with zero new Atmosphère crash reports (latest report on SD is from `2026-12-25`, predating this run).

### Hardware Run — `platform/app_renderer` (`2026-12-26`, Switch FW `23.6.0` / 4IFIR)
- Added optional `--package-nro` flag to `platform/app_renderer/build_native.py` (default link-only behavior preserved; verifies `NRO0`/`ASET`/`NACP`).
- Built `build/app-renderer-nro-1798284292/gx-app-renderer-own-consumer-link-only.elf` (`4,129,376 B`, SHA-256 `6b072ba991f69902139a6d1c3ab0c279c1648b0792018ca1cefc16e71bc38072` — bit-identical to previous build) and `build/app-renderer-nro-1798284292/gate-nx-own-app-renderer-NOT-GAME.nro` (`208,952 B`, SHA-256 `3a3be10af0e352ba4ca0678eec736663a56158fd84c70d516e28407e61fd77b9`).
- Uploaded to `sdmc:/switch/gate-nx-own-app-renderer-NOT-GAME.nro`, verified remote SHA-256 match, launched via Title Override (`010021c000b6a000`, `hbmenu 3.6.1-nvn`).
- **Visual PASS**: warm orange front triangle (`z=0.25`) cleanly occluding cyan rear triangle (`z=0.65`) with crisp `16x24 RGBA8` checker/gradient texture via `ZF32` depth test/write; 60 Hz (`GPU 13% @ 461 MHz`, `CPU 14% @ 816 MHz`, `38 C`).
- **Clean Lifecycle Exit PASS**: automatically retired `libgx_renderer.a`, `gx_audio_nx`, and `gx_input_nx` after 180 frames back to `hbmenu` (`pid 145`) with zero new Atmosphère crash reports (latest remains `01798160335_010021c000b6a000.log` from `2026-12-25 00:58:55Z`).

## 2026-12-26 — Generic Whole-Function AMD64→LLVM IR Lifter + `platform/win32_compat`

### What Was Built (public, zero game code/assets)
- `tools/lifter/ir_lifter.py`: generic whole-function AMD64 → LLVM IR lifter (`iced_x86` frontend, explicit `GateCpu` struct ABI with 16 GPRs + `ZF/SF/CF/OF`, multi-block CFG, stack frames `push`/`pop`/`rbp`/`rsp`, integer ALU, shifts, `imul`, `cmp`/`test`/`jcc`/`cmovcc`/`setcc`, `cdq`/`cqo`/`cdqe`, direct calls, tail jumps, RIP-relative globals, and Win64 IAT call thunks).
- `tools/lifter/test_lifter.py`: end-to-end host verification compiling synthetic multi-block AMD64 functions through `opt` + `clang -O2` and executing them live — **PASS**.
- `tools/lifter/lift_startup.py`: generic PE32+ `.pdata` function lifter CLI compiling via `opt` + `llc` (`-mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic` for `aarch64*`, host flags for x86_64).
- `platform/win32_compat/`: real, zero-stub Win32 startup runtime for Switch (`libnx` / Horizon OS) and host (POSIX): `GetSystemTimeAsFileTime`, `GetCurrentThreadId`, `GetCurrentProcessId`, `QueryPerformanceCounter`, `QueryPerformanceFrequency`, `Sleep` + `GateCpu` IAT thunks. Verified on host (normal + ASan/UBSan **PASS**: `ft=134427583611738976`, monotonic QPC across `Sleep(15ms)`).

### Private Verification Against Pinned PE (gitignored `private/`, Switch NOT touched)
- Lifted `fn_684a950` (`PE entry`, 18 B, `0` unsupported) and `fn_685409c` (`__security_init_cookie`, 172 B, `0` unsupported, 4 IAT imports, 2 `.data` globals).
- Also lifted `fn_684a7dc` (`__scrt_common_main_seh`, 369 B, 19 direct calls, 6 data RVAs; 1 indirect CFG dispatch call at `0x684a899` flagged as unsupported — `5,400 B` AArch64 object).
- **Live Host Execution of Real Lifted `fn_685409c`**: **PASS** (`cookie = 0x000095c20331c9e9`, `complement = 0xffff6a3dfcce3616`, exact `~cookie`, 48-bit masked, non-sentinel).
- **ARM64 Link & NRO Proof** (`devkitA64 GCC 15.2.0`, `libnx 4.12.0`, `0` unresolved symbols):
  - `private/p2-lifter-cookie/lifted_aarch64.o`: `2,080 B`, SHA-256 `c7ebfa2a68cb40c5d31cea62345493362827813864d88546fbd7e68b7f880b7a`
  - `private/p2-lifter-cookie/nx-verify/cookie-startup.elf`: `2,937,344 B`, SHA-256 `de86e5c2d4bc01f5d12a371d7ffada61a727f5e59e08a76946b7ba1bf875aafb`
  - `private/p2-lifter-cookie/nx-verify/gate-nx-cookie-proof-NOT-GAME.nro`: `208,952 B`, SHA-256 `918e8ca7d76990a5eabebfedece3c9b01fd86bf0e9df73ce32f716286acf02e2` (not yet deployed — Switch busy).

## 2026-12-26 — Lifter Expansion to 45/46 Clean Startup Closure (`8,317 B` x64 → `60,024 B` AArch64)
- Extended `tools/lifter/ir_lifter.py` with real LLVM IR lowering for: indirect calls/tail-jumps (`@__gate_call_indirect`, IAT tail-jump fast path), conditional outside tail-jumps, `lock cmpxchg`, `lock xadd`, `xchg`, `sbb`, `bt`, `bsr` (`llvm.ctlz`), `int`/`int3` (`llvm.trap`), `prefetchw`, `cpuid`/`xgetbv` runtime helpers, and XMM register bank (`xmm[16][2]` appended to `%GateCpu` / `gx_gate_cpu` preserving all existing offsets) with `xorps`, `movss`, `movups`, `cvtsi2sd`.
- **Whole-closure lift (depth 2 from `PE entry` `0x684a950`, `__security_init_cookie` `0x685409c`, `__scrt_common_main_seh` `0x684a7dc`, `WinMain` `0x3ec0b00`)**:
  - `46` complete `.pdata` functions, `8,317 B` original x86-64 code
  - **`45 / 46` clean (`97.8%`), only `1` unsupported instruction remaining across all 46 functions** (up from `17/44` clean and `75` unsupported)
  - Passed `opt -passes=verify,mem2reg,instcombine,simplifycfg` and compiled via `llc -mtriple=aarch64-none-elf -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`
  - `private/p2-lifter-closure-d2/closure_aarch64.o`: `60,024 B`, SHA-256 `36e653b954855f68fb8ffce3d2959a41a5031ef5cb4990868444b3261b814e89`
- Re-verified `tools/lifter/test_lifter.py` (**PASS**) and `platform/win32_compat/qa_win32_compat.c` (**PASS**).
- Switch not touched (unavailable).

## 2026-12-26 — Complete Win32 Startup IAT Layer (`31/31` Resolved vs `closure_aarch64.o`)
- Expanded `platform/win32_compat/` (`gx_win32_compat.h/.c`, `qa_win32_compat.c`) with real Switch `libnx` + POSIX host implementations for all remaining startup IAT imports and lifter runtime helpers (zero silent stubs):
  - Lifter helpers: `__gate_call_indirect` (registered dispatch table, aborts on unknown target), `__gate_cpuid` (honest baseline `"GATE-NX-A64 "`, no fake AVX/SSE4.2 bits), `__gate_xgetbv` (returns `0`).
  - Sync: `InitializeSRWLock`, `AcquireSRWLockExclusive`, `ReleaseSRWLockExclusive`, `SleepConditionVariableSRW`, `WakeAllConditionVariable`, `DeleteCriticalSection` (real `Mutex`/`CondVar` on Switch, `pthread_mutex_t`/`pthread_cond_t` on host).
  - Process/CRT startup: `GetCurrentProcess`, `GetCommandLineW`, `CommandLineToArgvW` (real UTF-16LE quote-aware tokenizer), `GetModuleHandleW`, `GetStartupInfoW`, `IsDebuggerPresent`, `IsProcessorFeaturePresent`, `SetErrorMode`, `SetUnhandledExceptionFilter`, `UnhandledExceptionFilter`, `TerminateProcess`, `PostQuitMessage`, `_set_invalid_parameter_handler`, `iswspace`, plus fail-closed `RtlCaptureContext`/`RtlLookupFunctionEntry`/`RtlVirtualUnwind`.
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0`, `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - `build/win32-compat-full/gx_win32_compat_nx.o`: `23,296 B`, SHA-256 `b5861a564c5811f3965c5915a9a6c63bed53efc36ad6c6d23638f92f17c6c1c8`
  - `build/win32-compat-full/qa-win32-compat-link-only.elf`: `2,531,368 B`
  - Automated `nm` cross-check vs `private/p2-lifter-closure-d2/closure_aarch64.o`: **`31 / 31` `iat_*` + `__gate_*` symbols resolved (`0` missing)!**

## 2026-12-26 — Depth-3 Startup Closure (`104/105` Clean, `29,695 B` x64 → `190,400 B` AArch64) + PE Globals Emitter
- Added generic `tools/lifter/pe_globals.py` emitting section-backed C global storage (`g_rva_<hex>`) initialized from the user's local PE32+ raw bytes (zero game data in public repo).
- Extended `tools/lifter/ir_lifter.py` with `movaps`, `movdqa`, `movdqu`, `mulsd`, `addsd`, `movsd`, `movq`, `unpckhpd`, `psrldq`, `ucomiss`, `mul` (128-bit widen), `bts`, `btr`, `rol`/`ror` (`llvm.fshl`/`llvm.fshr`).
- **Depth-3 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`105` complete `.pdata` functions, `29,695 B` original x64 code**
  - **`104 / 105` clean (`99.0%`), only `1` unsupported instruction across all 29,695 bytes!**
  - `private/p2-lifter-closure-d3/closure_d3_aarch64.o`: `190,400 B`, SHA-256 `aa13c92a37cda490146931a8987362b61ff47806c57b135cfce14059832c7d89` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`)
  - `private/p2-lifter-closure-d3/pe_globals_d3_nx.o`: `70,696 B`, **`326 / 326` `g_rva_*` globals resolved (`0` missing)**!
- Re-verified `tools/lifter/test_lifter.py` (**PASS**). Switch untouched (unavailable).

## 2026-12-26 — Depth-4 Startup Closure (`327/327` Clean = `100%`, `219,349 B` x64) + `39/39` Depth-3 IATs
- Closed all 8 remaining depth-3 Win32 IATs in `platform/win32_compat/` (`InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, `SetCriticalSectionSpinCount`, `TlsGetValue`, `TlsSetValue`, `__stdio_common_vswprintf`, `srand`).
  - Automated `nm` check vs `private/p2-lifter-closure-d3/closure_d3_aarch64.o`: **`39 / 39` `iat_*` + `__gate_*` resolved (`0` missing)!**
- Extended `tools/lifter/ir_lifter.py` with `subsd`, `divsd`, 1-operand signed `imul` (fixed emit order), `movd`, `rep movsb` (`llvm.memmove`), achieving **`100.0%` clean lifting across depth 4**:
  - **`327 / 327` complete `.pdata` functions, `219,349 B` original x64 code, `0` unsupported instructions!**
  - `private/p2-lifter-closure-d4/closure_d4_aarch64.o`: `928,840 B`, SHA-256 `58cfcb8cc2803f9e007f5aaeda39a6b0de682247bdb87f5d78626d82363030d8` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`)
  - `private/p2-lifter-closure-d4/pe_globals_d4_nx.o`: `388,376 B`, **`1,842 / 1,842` `g_rva_*` globals resolved (`0` missing)!**
  - `build/win32-compat-d4/gx_win32_compat_nx.o`: `26,720 B`, SHA-256 `905cf88c31e8ad45f73759bce62c4539a51545387af6f4f3752e9d721cc8a4c0`.
- Re-verified `tools/lifter/test_lifter.py` (**PASS**) and `platform/win32_compat/qa_win32_compat.c` (**PASS**). Switch untouched.

## 2026-12-26 — Unified 327-Function ARM64 ELF (`60/60` IATs + `1,842/1,842` Globals, `0` Unresolved)
- Implemented all remaining 21 depth-4 Win32 IAT imports in `platform/win32_compat/` (`CreateMutexW`, `ReleaseMutex`, `GetCurrentThread`, `GetLastError`, `GetLocalTime`, `GetCurrentDirectoryW`, `SetCurrentDirectoryW`, `GetModuleFileNameW`, `GetModuleHandleExW`, `GetConsoleWindow`, `SetConsoleCtrlHandler`, `SetThreadAffinityMask` via `svcSetThreadCoreMask` on Switch, `TlsAlloc`, `WINMM.dll!timeBeginPeriod`, `malloc`, `free`, `__acrt_iob_func`, `_fileno`, `_setmode`, `wcsncmp`, `wcsncpy`).
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - Automated `nm` check vs `private/p2-lifter-closure-d4/closure_d4_aarch64.o`: **`60 / 60` `iat_*` + `__gate_*` resolved (`0` missing)!**
  - Linked all **327 lifted functions (`219,349 B` x64)** + **`1,842` PE-initialized globals** + **`60` IATs/helpers** + explicit fail-loud `abort()` boundary traps for the 408 unlifted depth-5 callees into one clean Switch ARM64 ELF (**`0` unresolved symbols**):
    - `build/win32-compat-d4-full/gx_win32_compat_nx.o`: `38,408 B`, SHA-256 `7012c654c30f9707253f39d334da3158025d98054fa368b33d70cbc22c39a6d5`
    - `private/p2-lifter-closure-d4/closure-d4-unified-link-only.elf`: `2,445,320 B`
- Switch untouched (unavailable).

### Next Step
- Expand lifting into depth 6 (closing the 451 boundary `fn_*` callees toward `Launch` / `GuardedMain` / `EngineLoop::Init`), or deploy `gate-nx-cookie-proof-NOT-GAME.nro` when Switch is available.

## 2026-12-26 — Depth-5 Startup Closure (`621/623` Clean = `99.7%`, `305,610 B` x64) + `83/83` IATs + Unified `3.82 MB` ARM64 ELF
- Extended `tools/lifter/ir_lifter.py` with `mulss`, `minss`, `maxss`, `comisd`, `cvtsd2ss`, `cvtdq2ps`, `shufps`, `punpcklbw`, `idiv`.
- **Depth-5 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`623` complete `.pdata` functions, `305,610 B` original x64 code (`0.276%` of `.text`)**
  - **`621 / 623` clean (`99.7%`), only `4` unsupported total** (`2x psraw xmm0,8` in `fn_f38500`, `2x (bad)` data padding in `fn_107a090`).
  - `private/p2-lifter-closure-d5/closure_d5_aarch64.o`: `1,439,088 B`, SHA-256 `835f63c3fdde22062c49bae0c38caa3a631f1604bfae63f5991ebbd3c3ef2732` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`).
  - `private/p2-lifter-closure-d5/pe_globals_d5_nx.o`: `614,872 B`, SHA-256 `c4e4a9e0a2c1eb906373d4f410119516cd1e68f9b57735d9eae127e2be22e339` (**`2,896 / 2,896` `g_rva_*` globals resolved, `0` missing**).
- Implemented all 26 remaining depth-5 Win32 IATs in `platform/win32_compat/` (`FindResourceW`, `LoadResource`, `LockResource`, `SizeofResource`, `GetComputerNameW`, `GetStdHandle`, `GetFileType`, `GetSystemInfo`, `GetLogicalProcessorInformationEx`, `GetNumaNodeProcessorMaskEx`, `GetNumaProcessorNodeEx`, `GetProcAddress`, `GetThreadIdealProcessorEx`, `GlobalMemoryStatusEx` via `svcGetInfo` on Switch, `IsProcessInJob`, `QueryInformationJobObject`, `VerSetConditionMask`, `VerifyVersionInfoW`, `OLEAUT32.dll!_2` (`SysAllocString`), `USER32.dll!GetSystemMetrics`, `_wtof`, `_wtoi`, `CoCreateInstance`, `CoInitializeEx`, `CoInitializeSecurity`, `CoUninitialize`).
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - `private/p2-lifter-closure-d5/gx_win32_compat_nx.o`: `49,480 B`, SHA-256 `33798d9267500f6e421c0bbbdef509d53af96a368968b162458c76a93a1b28a1`
  - Automated `nm` check vs `private/p2-lifter-closure-d5/closure_d5_aarch64.o`: **`83 / 83` `iat_*` + `__gate_*` + `2,896 / 2,896` `g_rva_*` resolved (`0` missing)!**
  - Linked unified ARM64 ELF (`private/p2-lifter-closure-d5/closure-d5-unified-link-only.elf`, `3,823,408 B`, SHA-256 `e23514d6726f6c9648d6d4990495c7f920e732ab3e6c070d2b10419122aa247b`) with explicit fail-loud `abort()` traps for the 451 unlifted depth-6 `fn_*` boundary callees.
## 2026-12-26 — Depth-6 Startup Closure (`910/914` Clean = `99.6%`, `378,146 B` x64) + `91/91` IATs + Unified `4.15 MB` ARM64 ELF
- Extended `tools/lifter/ir_lifter.py` with `psraw`, `cvttss2si`, `bswap` (`llvm.bswap`), `cvtpd2ps`, `cvtdq2pd`, `sfence` (`fence release`), `rep stosb` (`llvm.memset`), and `repe cmpsw` (exact UTF-16 comparison loop).
- **Depth-6 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`914` complete `.pdata` functions, `378,146 B` original x64 code (`0.342%` of `.text`)**
  - **`910 / 914` clean (`99.6%`), only `5` unsupported total** (`2x (bad)` data padding, `1x enter`, `1x comiss`, `1x repe`).
  - `private/p2-lifter-closure-d6/closure_d6_aarch64.o`: `1,810,336 B`, SHA-256 `1aca52ed10e405a7e57cdecb319dffeebcd4c59555ac36dc6a4790fbb5404e14` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`).
  - `private/p2-lifter-closure-d6/pe_globals_d6_nx.o`: `735,336 B`, SHA-256 `bb6868b1091816564b3f495dab05c4b30349b7fda39ce09a189e83b46fff5fce` (**`3,450 / 3,450` `g_rva_*` globals resolved, `0` missing**).
- Implemented all 8 new depth-6 Win32 IATs in `platform/win32_compat/` (`ADVAPI32!GetUserNameW`, `AcquireSRWLockShared`, `ReleaseSRWLockShared`, `GetEnvironmentVariableW`, `OLEAUT32!_6` (`SysFreeString`), `OLEAUT32!_200` (`GetErrorInfo`, verified directly from `C:\Windows\System32\oleaut32.dll`), `iswalpha`, `CoTaskMemFree`).
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - `private/p2-lifter-closure-d6/gx_win32_compat_nx.o`: `53,344 B`, SHA-256 `f6be43fd4a631dbb9a7009be6c719d619ebc6c0a926a2f24e84d7417d54e5b1f`.
  - Automated `nm` check vs `private/p2-lifter-closure-d6/closure_d6_aarch64.o`: **`91 / 91` `iat_*` + `__gate_*` + `3,450 / 3,450` `g_rva_*` resolved (`0` missing)!**
  - Linked unified ARM64 ELF (`private/p2-lifter-closure-d6/closure-d6-unified-link-only.elf`, `4,153,368 B`, SHA-256 `657b6af64b7962f4d6a4c7b49b9c70768066811a16778fc6ea0b0d5c51f9149b`) with explicit fail-loud `abort()` traps for the **413** unlifted depth-7 `fn_*` boundary callees (down from 451 at depth 5).
- Switch untouched (unavailable).

## 2026-12-26 — Depth-7 Startup Closure (`1,122/1,129` Clean = `99.4%`, `439,228 B` x64) + `93/93` IATs + Unified `4.47 MB` ARM64 ELF
- Extended `tools/lifter/ir_lifter.py` with `addss`, `subss`, `comiss`, `cvtss2sd`.
- **Depth-7 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`1,129` complete `.pdata` functions, `439,228 B` original x64 code (`0.397%` of `.text`)**
  - **`1,122 / 1,129` clean (`99.4%`), only `10` unsupported total** (`3x (bad)`, `2x cvtps2pd`, `1x enter`, `1x repe`, `1x roundpd`, `1x retf`, `1x fist`).
  - `private/p2-lifter-closure-d7/closure_d7_aarch64.o`: `2,125,368 B`, SHA-256 `fbf09925c948818d13b31bc4c9bfc0d8d76f22bec67314323477c5628e7581f4` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`).
  - `private/p2-lifter-closure-d7/pe_globals_d7_nx.o`: `839,976 B`, SHA-256 `54639a7b32651d5af2d9a812e3199d001af60fe9f6e22ec7cbd3d763e02c0cc7` (**`3,925 / 3,925` `g_rva_*` globals resolved, `0` missing**).
- Implemented the 2 new depth-7 Win32 IATs in `platform/win32_compat/` (`KERNEL32!FormatMessageW`, `USER32!SystemParametersInfoW`).
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - `private/p2-lifter-closure-d7/gx_win32_compat_nx.o`: `54,976 B`, SHA-256 `7d9c1b91d6bfe5d34bb6a6fabc5407f570791ab4c6829bda47ea0727bdcc73eb`.
  - Automated `nm` check vs `private/p2-lifter-closure-d7/closure_d7_aarch64.o`: **`93 / 93` `iat_*` + `__gate_*` + `3,925 / 3,925` `g_rva_*` resolved (`0` missing)!**
  - Linked unified ARM64 ELF (`private/p2-lifter-closure-d7/closure-d7-unified-link-only.elf`, `4,467,520 B`, SHA-256 `e0c181d16b73cfced68056222eba26ff6e139e3970a0077acc2b1b6df66d7cb4`) with explicit fail-loud `abort()` traps for the **375** unlifted depth-8 `fn_*` boundary callees (continuing convergence: `451 -> 413 -> 375`).
- Switch untouched (unavailable).

## 2026-12-26 — Depth-8 Startup Closure (`1,267/1,273` Clean = `99.5%`, `464,716 B` x64) + `96/96` IATs + Unified `4.59 MB` ARM64 ELF
- Extended `tools/lifter/ir_lifter.py` with `cvtps2pd`, `cvttsd2si`, `unpcklpd`, and `prefetcht0`.
- **Depth-8 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`1,273` complete `.pdata` functions, `464,716 B` original x64 code (`0.420%` of `.text`)**
  - **`1,267 / 1,273` clean (`99.5%`), only `8` unsupported total** (`3x (bad)`, `1x enter`, `1x repe`, `1x roundpd`, `1x retf`, `1x fist`).
  - `private/p2-lifter-closure-d8/closure_d8_aarch64.o`: `2,262,032 B`, SHA-256 `a6c0570c11793fd759c61c1236066ce7f666809bfd649415d3d92aa5cbbc212f` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`).
  - `private/p2-lifter-closure-d8/pe_globals_d8_nx.o`: `855,224 B`, SHA-256 `6a58e1795d33839dbeefa4d58b7e0e7aa554b64d041b1a9c1567cebd4f67ae9a` (**`3,996 / 3,996` `g_rva_*` globals resolved, `0` missing**).
- Implemented the 3 new depth-8 Win32 IATs in `platform/win32_compat/` (`USER32!EnumDisplayDevicesW`, `wcstod`, `iswdigit`; zero-initialized `buf[256]` for `-Werror=maybe-uninitialized`).
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - `private/p2-lifter-closure-d8/gx_win32_compat_nx.o`: `56,792 B`, SHA-256 `4f7dcd8796853f27a3c3892ab1756defe2074a0bd78cd2357b12e30ccd25e07f`.
  - Automated `nm` check vs `private/p2-lifter-closure-d8/closure_d8_aarch64.o`: **`96 / 96` `iat_*` + `__gate_*` + `3,996 / 3,996` `g_rva_*` resolved (`0` missing)!**
  - Linked unified ARM64 ELF (`private/p2-lifter-closure-d8/closure-d8-unified-link-only.elf`, `4,588,840 B`, SHA-256 `5ced3f134544f60d3fcc9af340fa9e2c808ae3ba9ea6e33cee173dabf4e5f00f`) with explicit fail-loud `abort()` traps for the **340** unlifted depth-9 `fn_*` boundary callees (convergence: `451 -> 413 -> 375 -> 340`).
- Switch untouched (unavailable).

## 2026-12-26 — Depth-9 Startup Closure (`1,364/1,369` Clean = `99.6%`, `492,967 B` x64) + `97/97` IATs + Unified `4.73 MB` ARM64 ELF
- Extended `tools/lifter/ir_lifter.py` with unsigned `div` (128-bit widening via `udiv`/`urem`) and `roundpd` (`llvm.roundeven`/`floor`/`ceil`/`trunc`).
- **Depth-9 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`1,369` complete `.pdata` functions, `492,967 B` original x64 code (`0.446%` of `.text`)**
  - **`1,364 / 1,369` clean (`99.6%`), only `7` unsupported total** (`3x (bad)`, `1x enter`, `1x repe`, `1x retf`, `1x fist`).
  - `private/p2-lifter-closure-d9/closure_d9_aarch64.o`: `2,399,488 B`, SHA-256 `cf23a66c356b95c3650ee539ced2234dee417007402d24d15a9fa92c908f1b70` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`).
  - `private/p2-lifter-closure-d9/pe_globals_d9_nx.o`: `874,368 B`, SHA-256 `599d5812e14a2b0fe0b25d7d5a01f98e472e7cd8981f91d8bf3238459d21f81a` (**`4,092 / 4,092` `g_rva_*` globals resolved, `0` missing**).
- Implemented the 1 new depth-9 Win32 IAT in `platform/win32_compat/` (`KERNEL32!TlsFree`).
- Host normal + ASan/UBSan (`-Wall -Wextra -Werror`): **PASS**.
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`, `-Wall -Wextra -Werror`):
  - `private/p2-lifter-closure-d9/gx_win32_compat_nx.o`: `57,328 B`, SHA-256 `3b3c693e099b280d96f27869c43d454946c995661542a03b6124170c98b95acf`.
  - Automated `nm` check vs `private/p2-lifter-closure-d9/closure_d9_aarch64.o`: **`97 / 97` `iat_*` + `__gate_*` + `4,092 / 4,092` `g_rva_*` resolved (`0` missing)!**
  - Linked unified ARM64 ELF (`private/p2-lifter-closure-d9/closure-d9-unified-link-only.elf`, `4,727,552 B`, SHA-256 `a1a0240e4cd238f1b309bae81f73bcaf3d25fb93383949c72eeed3275c5e5112`) with explicit fail-loud `abort()` traps for the **371** unlifted depth-10 `fn_*` boundary callees.
- Switch untouched (unavailable).

## 2026-12-26 — Depth-10 Startup Closure (`1,467/1,472` Clean = `99.7%`, `512,741 B` x64 > 0.5 MB) + `97/97` IATs + Unified `4.82 MB` ARM64 ELF
- Extended `tools/lifter/ir_lifter.py` with `movhlps`.
- **Depth-10 startup closure** from `PE entry` (`0x684a950`), `__security_init_cookie` (`0x685409c`), `__scrt_common_main_seh` (`0x684a7dc`), `WinMain` (`0x3ec0b00`):
  - **`1,472` complete `.pdata` functions, `512,741 B` original x64 code (`0.464%` of `.text`, > 0.5 MB milestone)**
  - **`1,467 / 1,472` clean (`99.7%`), only `7` unsupported total** (`3x (bad)`, `1x enter`, `1x repe`, `1x retf`, `1x fist`).
  - `private/p2-lifter-closure-d10/closure_d10_aarch64.o`: `2,501,240 B`, SHA-256 `dd535753bbcd445b96944b70df906347b60c647f8757b69a4ed2648e405e2104` (`opt -passes=verify,mem2reg,simplifycfg` + `llc -mcpu=cortex-a57 -mattr=+reserve-x18 -relocation-model=pic -O2`).
  - `private/p2-lifter-closure-d10/pe_globals_d10_nx.o`: `895,520 B`, SHA-256 `ca5c7f229e69ffc70a4854580f7a0e22f645a84f612705a8e6729d84b6ec4592` (**`4,186 / 4,186` `g_rva_*` globals resolved, `0` missing**).
- **Zero new Win32 IATs** beyond depth 9 — reused verified `private/p2-lifter-closure-d9/gx_win32_compat_nx.o` (`57,328 B`, SHA-256 `3b3c693e099b280d96f27869c43d454946c995661542a03b6124170c98b95acf`).
- Switch ARM64 (`devkitA64 GCC 15.2.0` + `libnx 4.12.0`):
  - Automated `nm` check vs `private/p2-lifter-closure-d10/closure_d10_aarch64.o`: **`97 / 97` `iat_*` + `__gate_*` + `4,186 / 4,186` `g_rva_*` resolved (`0` missing)!**
  - Linked unified ARM64 ELF (`private/p2-lifter-closure-d10/closure-d10-unified-link-only.elf`, `4,820,504 B`, SHA-256 `f80c84202748ef20aeb03d58bdd27492f9be342a2a3ec7f548e60d342dda0891`) with explicit fail-loud `abort()` traps for the **380** unlifted depth-11 `fn_*` boundary callees.
- Switch untouched (unavailable).

## 2026-12-26 — Live Host Execution Inside Real UE5 `WinMain` (`__gate_teb_base` + 119 Win32 IATs + 181 Leaf Thunks)
- Built real host execution tracer (`private/p2-lifter-closure-d10/host-trace/run_d10_bt`) executing unmodified lifted `AbioticFactor-Win64-Shipping.exe` startup from `fn_684a950` (`PE entry`).
- Classified the 380 depth-11 boundary symbols: **181** were no-`.pdata` Win64 leaf functions / MSVC IAT thunks (`jmp [rip + __imp_*]`), **106** mid-`.pdata`, **93** new `.pdata` starts. Lifted all **181** leaf thunks (`178/181` clean = `98.3%`, `7,899 B`).
- Implemented the **22** newly revealed leaf CRT/Win32 IAT thunks in `platform/win32_compat/` (`OutputDebugStringW`, `SwitchToThread`, `VirtualAlloc`, `SHGetKnownFolderPath` -> `E_NOTIMPL`, `_set_purecall_handler`, `memcpy`, `memmove`, `memset`, `wcschr`, `wcsstr`, `WaitOnAddress`, `_aligned_malloc`, `_aligned_free`, `_register_onexit_function`, `_crt_atexit`, `_cexit`, `exit`, `_exit`, `_get_narrow_winmain_command_line`, `_initterm`, `_initterm_e`, `_register_thread_local_exe_atexit_callback`) -> **`119 / 119` Win32 IATs** verified on host + ARM64 (`devkitA64 GCC 15.2.0`, `-Wall -Wextra -Werror`, `memalign` on Switch).
- Added real thread-local Win64 TEB support (`__gate_teb_base()` in `platform/win32_compat/` + `segment_prefix == R.GS` lowering in `tools/lifter/ir_lifter.py`, wiring **122** real `gs:[...]` accesses across depth 10):
  - Populated `NtTib.StackBase` (`+0x08`), `NtTib.StackLimit` (`+0x10`), `NtTib.Self` (`+0x30`), `ClientId` (`+0x40`/`+0x48`), and `ThreadLocalStoragePointer` (`+0x58` backed by thread-local `g_win64_tls_block[0x4000]`).
- **Verified Live Host Trace Progression** (`fn_684a950` entry):
  1. Initial run: passed `fn_684a950` -> `fn_685409c` -> `fn_684a7dc`, hit leaf `fn_b9c1f0` (`mov al, 1; ret`).
  2. After lifting 181 leaf thunks + 22 IATs: hit `fn_6849a84` (`mov rax, gs:[30h]`).
  3. After adding TEB `Self` (`gs:[0x30]`): **entered real UE5 `WinMain` (`fn_3ec0b00`)** -> `fn_3eb8200` -> `fn_3eb7450` -> `fn_3eb70e0` -> hit `fn_108fdb0` (`mov rax, gs:[58h]`).
  4. After adding TEB `ThreadLocalStoragePointer` (`gs:[0x58]`): **passed `fn_108fdb0`**, reached `fn_109c400` (`[rbx+0x10]` null because singleton pointer at `[0x148a2a718]` is uninitialized under isolated 64 B `g_rva_*` slots).
- Rebuilt artifacts:
  - `private/p2-lifter-closure-d10/closure_d10_aarch64.o`: `2,505,024 B`, SHA-256 `ae4a8d773b64d5620558b03fea23b7f59a1b8fff4b47a5c36c113f4b7db78302`
  - `private/p2-lifter-closure-d10/host-trace/closure_d10_linux.o`: `2,546,448 B`, SHA-256 `d68f61d1db1a2d7ff76e568c9a2843950246d77207cc71c3acd2d7a84e1d5059`
  - `private/p2-lifter-closure-d10/host-trace/leaves_d10_linux.o`: `57,792 B`, SHA-256 `4396b75adecfe5b3264bf970578a1e5ae68f73280e348020694a15ccd7b035f7`
- **Next architectural step:** Replace isolated 64 B `g_rva_*` arrays with a contiguous mapped PE `.data`/`.rdata` image so adjacent-global arithmetic and `.CRT$XIA`..`.CRT$XCZ` constructor tables initialize UE5 singletons cleanly before `WinMain`.
- Switch untouched (unavailable).

## 2026-12-26 — Real Nintendo Switch Hardware PASS: Lifted UE5 `__security_init_cookie` (`fn_685409c`)
- Connected to Switch (`192.168.0.10:4150`, `sys-autopilot v1.7.7`, FW `23.6.0` / 4IFIR, battery `43%`).
- Initial Title Override run (`010021c000b6a000`, `hbmenu 3.6.1-nvn`) crashed cleanly with a diagnostic report (`01798292706_010021c000b6a000.log`): `Data Abort` at `0x4d4e46a008` (8 bytes past Horizon OS stack top `0x4d4e46a000`).
  - **Root cause:** `entry_cookie_nx.c` placed `RSP` at `stack + sizeof(stack) - 16`, leaving only 16 bytes of Win64 shadow/home space above `RSP`. MSVC's prologue `mov [rsp+18h], rbx` wrote 8 bytes past the stack guard page.
  - **Fix:** reserve 128 bytes of Win64 shadow space (`stack + sizeof(stack) - 0x80`).
- Rebuilt & re-deployed `private/p2-lifter-cookie/nx-verify/gate-nx-cookie-proof-NOT-GAME.nro` (`208,952 B`, `2026-12-26 18:46:14`, SHA-256 `fe9004d5ce85194cea44f703b652e571530b52056a05ff49ff7a9d41d56ef622`, remote SHA-256 verified exact match).
- **Hardware Result (`pid 147`, Title Override `010021c000b6a000`) — PASS:**
  - `cookie     = 0x00003064f18c89a9`
  - `complement = 0xffffcf9b0e737656` (exact bitwise `~cookie`, 48-bit masked, non-sentinel, real Horizon OS time/PID/TID/QPC entropy)
  - `result     = PASS`
  - Clean `+` exit back to `hbmenu 3.6.1-nvn` (`shot_07_cookie_pass.jpg`, `shot_08_exit.jpg`).

## 2026-12-26 - Contiguous PE Image + TLS Template + XCA Closure Host Progress (`fn_10df400` Cookie PASS)

- **Contiguous PE image** (`tools/lifter/pe_globals.py`): replaced 64 B `g_rva_*` slots with `__gate_pe_image` (`.bss`, `0x961d000` B) + `.incbin` raw blob (`34,510,296` B, SHA-256 `04f94d78568b84dfd923d8dfb218c2ca12e0d9dd2738aa52d9515128f71fed86`) + `1,131,880` DIR64 relocations + `97,130` `g_rva_*` aliases; `gate_pe_image_init()` copies chunks, applies relocations, sets image base and TLS template.
- **PE TLS template** (`collect_tls_template` + `gx_win32_set_tls_template`): raw RVA `0x8357ce0`, size `0x1010`, copied by `__gate_teb_base()` into `g_win64_tls_block` (dword at `0xEFC` = `0x80000000`).
- **XCA static-init closure** (`private/p2-closure-xca-roots.txt`, 27,409 roots): 32,980 funcs / 32,851 clean / 299 unsupported / `571,007,510` B IR (SHA-256 `152ec86f6c7ec776e3d1905aac12a688ab0ccaa4bb0e4f0329ef5c069261c519`); compiles on host with `clang -O0 -fPIC`.
- **63 + 4 Win32/CRT IATs implemented** in `platform/win32_compat/gx_win32_compat.c` (CRT startup, heap, string/VCRUNTIME, MSVCP140 `_Mtx_*`/`_Cnd_*`, math, BCryptGenRandom, KERNEL32 + USER32, `_cputs`, `LoadLibraryW`, `FreeLibrary`, `K32GetProcessMemoryInfo`); missing traps reduced 162 -> 95.
- **Root cause of stack-cookie failure found & fixed** in `tools/lifter/ir_lifter.py`:
  - `jmp [rip+__imp_*]` IAT tail thunks (`fn_6855fd8` etc.) emitted `call @iat; ret void` without popping the caller's 8-byte return slot -> guest RSP drifted by 8 per thunk call, corrupting `[rsp+0x40]` cookie slot. Fix: add `rsp += 8` before `ret void`.
  - Direct `call [rip+__imp_*]` now pushes/pops a return slot around the host stub so stack args sit at canonical callee offsets `[rsp+0x28]`/`[rsp+0x30]` (fixes `MultiByteToWideChar`, `FormatMessageW`).
  - Added `UCOMISD` support (also fixes `COMISS` duplicate), segment-selector reads (CS/SS/DS/ES/FS/GS) and ignored segment writes for dead-data bytes inside lifted `.pdata` ranges.
  - `tools/lifter/test_lifter.py` extended with IAT tail-thunk stack-balance and direct-IAT stack-arg regression checks: `LIFTER PASS ... thunk stack balance ...`.
- **Host trace progression verified** (`private/p2-closure-xca-host/trace/run_xca_trace`):
  - XIA `_initterm_e` entries #0 (0x684a6f8), #1 (0x684a7b0), #2 (0x6855bfc), #3 (0x10df400) all completed (cookie check passed after RSP fix).
  - `LoadLibraryW` probes ran: `kernelbase.dll`, `ntdll.dll`, `kernel32.dll`.
  - XCA `_initterm` entries: #0 0x684a7c0, #1 0xf14bfc, #2 0xc75b20, #3 0xc767a0; trace reached `K32GetProcessMemoryInfo` (implemented) and then aborted in `__gate_call_indirect` on unregistered target RVA `0xf77f50` (vtable entry at `.rdata` 0x69c7478, table at 0x69c7450 referenced by `fn_f73a60`).
- **Closure pointer-target discovery added** (`tools/lifter/lift_closure.py`): scans data RVAs referenced by lifted code (executable target = function pointer; contiguous 8-byte pointer runs up to 64 slots = vtables/function tables) and includes them as closure roots; lift failure now reports node/rva. Next: after segment-register no-op patch, re-run XCA closure lift/compile (was interrupted), rebuild host trace, verify indirect target `0xf77f50` is registered, continue XCA init until `WinMain` return; then build AArch64/NRO and verify on Switch. All `private/` artifacts remain gitignored.
