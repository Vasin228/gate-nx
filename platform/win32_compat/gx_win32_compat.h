#ifndef GX_WIN32_COMPAT_H
#define GX_WIN32_COMPAT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Portable Win64 CPU state shared with tools/lifter/ir_lifter.py.
 * GPR order: RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8..R15. */
typedef struct gx_gate_cpu {
    uint64_t r[16];
    uint8_t zf;
    uint8_t sf;
    uint8_t cf;
    uint8_t of;
    uint64_t xmm[16][2];
} gx_gate_cpu;

enum {
    GX_REG_RAX = 0,
    GX_REG_RCX = 1,
    GX_REG_RDX = 2,
    GX_REG_RBX = 3,
    GX_REG_RSP = 4,
    GX_REG_RBP = 5,
    GX_REG_RSI = 6,
    GX_REG_RDI = 7,
    GX_REG_R8  = 8,
    GX_REG_R9  = 9
};

/* Real platform primitives (libnx on Switch, POSIX on host). Zero stubs. */
uint64_t gx_win32_filetime_utc_100ns(void);
uint32_t gx_win32_current_thread_id(void);
uint32_t gx_win32_current_process_id(void);
int64_t  gx_win32_qpc_counter(void);
int64_t  gx_win32_qpc_frequency(void);
void     gx_win32_sleep_ms(uint32_t ms);

/* Real Win64 IAT thunks operating on gx_gate_cpu (Microsoft x64 ABI). */
void iat_KERNEL32_dll_GetSystemTimeAsFileTime(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentThreadId(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentProcessId(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_QueryPerformanceCounter(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_QueryPerformanceFrequency(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_Sleep(gx_gate_cpu *cpu);

#ifdef __cplusplus
}
#endif

#endif /* GX_WIN32_COMPAT_H */
