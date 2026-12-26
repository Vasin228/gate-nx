# GATE-nx Win32 Startup Compatibility Layer (`platform/win32_compat/`)

Real, zero-stub platform implementations of the core Win32 APIs required by the lifted AMD64 startup chain (`__security_init_cookie`, CRT timing/identity, `Sleep`).

- **Switch (`__SWITCH__`)**: uses official `libnx` / Horizon OS APIs (`clock_gettime(CLOCK_REALTIME)`, `threadGetCurHandle()`, `svcGetProcessId()`, `armGetSystemTick()`, `armGetSystemTickFreq()`, `svcSleepThread()`).
- **Host (POSIX)**: uses `clock_gettime()`, `pthread_self()`, `getpid()`, `nanosleep()`.
- **ABI**: matches `gx_gate_cpu` in `tools/lifter/ir_lifter.py` (`void iat_<DLL>_<Symbol>(gx_gate_cpu *cpu)`).

No game code, offsets, or assets are included.
