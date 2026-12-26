#include "gx_win32_compat.h"

#include <stdio.h>
#include <string.h>

int main(void) {
    gx_gate_cpu cpu;
    memset(&cpu, 0, sizeof(cpu));

    /* FILETIME UTC must be >= 2024-01-01 (133485408000000000) */
    uint64_t ft = 0;
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&ft;
    iat_KERNEL32_dll_GetSystemTimeAsFileTime(&cpu);
    if (ft < UINT64_C(133485408000000000)) {
        fprintf(stderr, "FAIL filetime too small: %llu\n", (unsigned long long)ft);
        return 1;
    }

    /* Thread ID non-zero and stable */
    iat_KERNEL32_dll_GetCurrentThreadId(&cpu);
    uint64_t tid1 = cpu.r[GX_REG_RAX];
    iat_KERNEL32_dll_GetCurrentThreadId(&cpu);
    uint64_t tid2 = cpu.r[GX_REG_RAX];
    if (!tid1 || tid1 != tid2) {
        fprintf(stderr, "FAIL tid: %llu vs %llu\n", (unsigned long long)tid1, (unsigned long long)tid2);
        return 2;
    }

    /* Process ID non-zero and stable */
    iat_KERNEL32_dll_GetCurrentProcessId(&cpu);
    uint64_t pid1 = cpu.r[GX_REG_RAX];
    iat_KERNEL32_dll_GetCurrentProcessId(&cpu);
    uint64_t pid2 = cpu.r[GX_REG_RAX];
    if (!pid1 || pid1 != pid2) {
        fprintf(stderr, "FAIL pid: %llu vs %llu\n", (unsigned long long)pid1, (unsigned long long)pid2);
        return 3;
    }

    /* QPC frequency positive, counter monotonic across Sleep(15ms) */
    int64_t freq = 0, c1 = 0, c2 = 0;
    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&freq;
    iat_KERNEL32_dll_QueryPerformanceFrequency(&cpu);
    if (cpu.r[GX_REG_RAX] != 1 || freq <= 0) {
        fprintf(stderr, "FAIL qpf: rax=%llu freq=%lld\n", (unsigned long long)cpu.r[GX_REG_RAX], (long long)freq);
        return 4;
    }

    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&c1;
    iat_KERNEL32_dll_QueryPerformanceCounter(&cpu);
    if (cpu.r[GX_REG_RAX] != 1) {
        fprintf(stderr, "FAIL qpc1\n");
        return 5;
    }

    cpu.r[GX_REG_RCX] = 15u;
    iat_KERNEL32_dll_Sleep(&cpu);

    cpu.r[GX_REG_RCX] = (uint64_t)(uintptr_t)&c2;
    iat_KERNEL32_dll_QueryPerformanceCounter(&cpu);
    if (cpu.r[GX_REG_RAX] != 1 || c2 <= c1) {
        fprintf(stderr, "FAIL qpc monotonic: %lld -> %lld\n", (long long)c1, (long long)c2);
        return 6;
    }

    /* Null pointer safety on QPC/QPF */
    cpu.r[GX_REG_RCX] = 0;
    iat_KERNEL32_dll_QueryPerformanceCounter(&cpu);
    if (cpu.r[GX_REG_RAX] != 0) {
        fprintf(stderr, "FAIL qpc null\n");
        return 7;
    }

    printf("WIN32_COMPAT PASS: ft=%llu tid=%llu pid=%llu qpf=%lld dt=%lld\n",
           (unsigned long long)ft, (unsigned long long)tid1, (unsigned long long)pid1,
           (long long)freq, (long long)(c2 - c1));
    return 0;
}
