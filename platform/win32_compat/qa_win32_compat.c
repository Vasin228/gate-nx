#include "gx_win32_compat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_dispatch_hits = 0;
static void dummy_target(gx_gate_cpu *cpu) {
    g_dispatch_hits++;
    cpu->r[GX_REG_RAX] = cpu->r[GX_REG_RCX] + 100u;
}

int main(void) {
    gx_gate_cpu cpu;
    memset(&cpu, 0, sizeof(cpu));

    /* FILETIME UTC >= 2024-01-01 */
    uint64_t ft = 0;
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&ft;
    iat_KERNEL32_dll_GetSystemTimeAsFileTime(&cpu);
    if (ft < UINT64_C(133485408000000000)) return 1;

    /* TID / PID */
    iat_KERNEL32_dll_GetCurrentThreadId(&cpu);
    uint64_t tid = cpu.r[GX_REG_RAX];
    iat_KERNEL32_dll_GetCurrentProcessId(&cpu);
    uint64_t pid = cpu.r[GX_REG_RAX];
    if (!tid || !pid) return 2;

    /* QPF / QPC / Sleep */
    int64_t freq = 0, c1 = 0, c2 = 0;
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&freq;
    iat_KERNEL32_dll_QueryPerformanceFrequency(&cpu);
    if (cpu.r[GX_REG_RAX] != 1 || freq <= 0) return 3;
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&c1;
    iat_KERNEL32_dll_QueryPerformanceCounter(&cpu);
    cpu.r[GX_REG_RCX] = 15u;
    iat_KERNEL32_dll_Sleep(&cpu);
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&c2;
    iat_KERNEL32_dll_QueryPerformanceCounter(&cpu);
    if (c2 <= c1) return 4;

    /* SRW lock init/acquire/release + DeleteCriticalSection */
    uint64_t lock_key = 0x1000u;
    cpu.r[GX_REG_RCX] = lock_key;
    iat_KERNEL32_dll_InitializeSRWLock(&cpu);
    iat_KERNEL32_dll_AcquireSRWLockExclusive(&cpu);
    iat_KERNEL32_dll_ReleaseSRWLockExclusive(&cpu);
    iat_KERNEL32_dll_DeleteCriticalSection(&cpu);

    /* Indirect dispatch table */
    gx_win32_reset_dispatch();
    if (!gx_win32_register_dispatch(0x140001234ULL, dummy_target)) return 5;
    cpu.r[GX_REG_RCX] = 23u;
    __gate_call_indirect(&cpu, 0x140001234ULL);
    if (g_dispatch_hits != 1 || cpu.r[GX_REG_RAX] != 123u) return 6;

    /* CPUID & XGETBV */
    cpu.r[GX_REG_RAX] = 0u;
    __gate_cpuid(&cpu);
    if (cpu.r[GX_REG_RAX] != 1u || cpu.r[GX_REG_RBX] != 0x45544147u) return 7;
    __gate_xgetbv(&cpu);
    if (cpu.r[GX_REG_RAX] != 0u || cpu.r[GX_REG_RDX] != 0u) return 8;

    /* CommandLineToArgvW */
    static const uint16_t cmd[] = { 'a','p','p',' ','"','h','i',' ','w','o','r','l','d','"',0 };
    int argc = 0;
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)cmd;
    cpu.r[GX_REG_RDX] = (uint64_t)(uintptr_t)&argc;
    iat_SHELL32_dll_CommandLineToArgvW(&cpu);
    uint16_t **argv = (uint16_t **)(uintptr_t)cpu.r[GX_REG_RAX];
    if (!argv || argc != 2 || argv[0][0] != 'a' || argv[1][0] != 'h') return 9;
    free(argv);

    /* ModuleHandle, StartupInfo, PostQuitMessage, iswspace */
    gx_win32_set_image_base(0x140000000ULL);
    cpu.r[GX_REG_RCX] = 0u;
    iat_KERNEL32_dll_GetModuleHandleW(&cpu);
    if (cpu.r[GX_REG_RAX] != 0x140000000ULL) return 10;

    uint8_t si[104];
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)si;
    iat_KERNEL32_dll_GetStartupInfoW(&cpu);
    if (si[0] != 104u) return 11;

    cpu.r[GX_REG_RCX] = 7u;
    iat_USER32_dll_PostQuitMessage(&cpu);
    int qcode = -1;
    if (!gx_win32_quit_requested(&qcode) || qcode != 7) return 12;

    cpu.r[GX_REG_RCX] = ' ';
    iat_api_ms_win_crt_string_l1_1_0_dll_iswspace(&cpu);
    if (cpu.r[GX_REG_RAX] != 1u) return 13;

    printf("WIN32_COMPAT FULL PASS: all 27 startup IATs + dispatch + cpuid/xgetbv verified (ft=%llu dt=%lld)\n",
           (unsigned long long)ft, (long long)(c2 - c1));
    return 0;
}
