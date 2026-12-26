#include "gx_win32_compat.h"

#include <string.h>
#include <time.h>

#if defined(__SWITCH__)
#include <switch.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

/* Seconds between Windows FILETIME epoch (1601-01-01) and Unix epoch (1970-01-01). */
#define GX_WIN32_EPOCH_DIFF_SEC UINT64_C(11644473600)
#define GX_100NS_PER_SEC        UINT64_C(10000000)

uint64_t gx_win32_filetime_utc_100ns(void) {
    struct timespec ts;
    memset(&ts, 0, sizeof(ts));
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || ts.tv_sec < 0) {
        return 0;
    }
    uint64_t sec = (uint64_t)ts.tv_sec + GX_WIN32_EPOCH_DIFF_SEC;
    uint64_t nsec = (uint64_t)(ts.tv_nsec >= 0 ? ts.tv_nsec : 0);
    return sec * GX_100NS_PER_SEC + (nsec / UINT64_C(100));
}

uint32_t gx_win32_current_thread_id(void) {
#if defined(__SWITCH__)
    /* Handle is a non-zero kernel handle uniquely identifying the calling thread. */
    Handle h = threadGetCurHandle();
    return (uint32_t)h;
#else
    uintptr_t tid = (uintptr_t)pthread_self();
    uint32_t folded = (uint32_t)(tid ^ (tid >> 32));
    return folded ? folded : 1u;
#endif
}

uint32_t gx_win32_current_process_id(void) {
#if defined(__SWITCH__)
    u64 pid = 0;
    if (R_SUCCEEDED(svcGetProcessId(&pid, CUR_PROCESS_HANDLE))) {
        return (uint32_t)(pid ^ (pid >> 32));
    }
    return 0;
#else
    int p = (int)getpid();
    return p > 0 ? (uint32_t)p : 0;
#endif
}

int64_t gx_win32_qpc_counter(void) {
#if defined(__SWITCH__)
    return (int64_t)armGetSystemTick();
#else
    struct timespec ts;
    memset(&ts, 0, sizeof(ts));
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0 || ts.tv_sec < 0) {
        return 0;
    }
    return (int64_t)((uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec);
#endif
}

int64_t gx_win32_qpc_frequency(void) {
#if defined(__SWITCH__)
    return (int64_t)armGetSystemTickFreq();
#else
    return INT64_C(1000000000);
#endif
}

void gx_win32_sleep_ms(uint32_t ms) {
#if defined(__SWITCH__)
    svcSleepThread((s64)ms * INT64_C(1000000));
#else
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000u);
    req.tv_nsec = (long)((ms % 1000u) * 1000000u);
    nanosleep(&req, NULL);
#endif
}

void iat_KERNEL32_dll_GetSystemTimeAsFileTime(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) {
        return;
    }
    uint64_t ft = gx_win32_filetime_utc_100ns();
    uint32_t parts[2];
    parts[0] = (uint32_t)(ft & 0xFFFFFFFFu);
    parts[1] = (uint32_t)(ft >> 32);
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], parts, sizeof(parts));
}

void iat_KERNEL32_dll_GetCurrentThreadId(gx_gate_cpu *cpu) {
    if (!cpu) {
        return;
    }
    cpu->r[GX_REG_RAX] = (uint64_t)gx_win32_current_thread_id();
}

void iat_KERNEL32_dll_GetCurrentProcessId(gx_gate_cpu *cpu) {
    if (!cpu) {
        return;
    }
    cpu->r[GX_REG_RAX] = (uint64_t)gx_win32_current_process_id();
}

void iat_KERNEL32_dll_QueryPerformanceCounter(gx_gate_cpu *cpu) {
    if (!cpu) {
        return;
    }
    if (!cpu->r[GX_REG_RCX]) {
        cpu->r[GX_REG_RAX] = 0;
        return;
    }
    int64_t counter = gx_win32_qpc_counter();
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], &counter, sizeof(counter));
    cpu->r[GX_REG_RAX] = 1;
}

void iat_KERNEL32_dll_QueryPerformanceFrequency(gx_gate_cpu *cpu) {
    if (!cpu) {
        return;
    }
    if (!cpu->r[GX_REG_RCX]) {
        cpu->r[GX_REG_RAX] = 0;
        return;
    }
    int64_t freq = gx_win32_qpc_frequency();
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], &freq, sizeof(freq));
    cpu->r[GX_REG_RAX] = 1;
}

void iat_KERNEL32_dll_Sleep(gx_gate_cpu *cpu) {
    if (!cpu) {
        return;
    }
    gx_win32_sleep_ms((uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu));
}
