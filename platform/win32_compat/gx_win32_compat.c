#include "gx_win32_compat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <limits.h>

#if defined(__SWITCH__)
#include <malloc.h>
#include <switch.h>
#else
#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#endif

/* Seconds between Windows FILETIME epoch (1601-01-01) and Unix epoch (1970-01-01). */
#define GX_WIN32_EPOCH_DIFF_SEC UINT64_C(11644473600)
#define GX_100NS_PER_SEC        UINT64_C(10000000)
#define GX_DISPATCH_CAP         65536u
#define GX_SRW_CAP              64u

typedef struct {
    uint64_t addr;
    gx_gate_fn fn;
} gx_dispatch_entry;

typedef struct {
    uint64_t guest_key;
    bool in_use;
#if defined(__SWITCH__)
    Mutex mtx;
    CondVar cv;
#else
    pthread_mutex_t mtx;
    pthread_cond_t cv;
#endif
} gx_srw_slot;

static gx_dispatch_entry g_dispatch[GX_DISPATCH_CAP];
static uint32_t g_dispatch_count = 0;

static gx_srw_slot g_srw[GX_SRW_CAP];
static uint64_t g_image_base = 0;
static uint32_t g_error_mode = 0;
static uint64_t g_unhandled_filter = 0;
static uint64_t g_invalid_param_handler = 0;
static bool g_quit_requested = false;
static int g_quit_code = 0;

static const uint16_t g_default_cmdline[] = { 'g', 'a', 't', 'e', '-', 'n', 'x', 0 };
static const uint16_t *g_cmdline = g_default_cmdline;

#if defined(__SWITCH__)
static Mutex g_srw_table_mtx;
static bool g_srw_table_init = false;
static void lock_srw_table(void) {
    if (!g_srw_table_init) { mutexInit(&g_srw_table_mtx); g_srw_table_init = true; }
    mutexLock(&g_srw_table_mtx);
}
static void unlock_srw_table(void) { mutexUnlock(&g_srw_table_mtx); }
#else
static pthread_mutex_t g_srw_table_mtx = PTHREAD_MUTEX_INITIALIZER;
static void lock_srw_table(void) { pthread_mutex_lock(&g_srw_table_mtx); }
static void unlock_srw_table(void) { pthread_mutex_unlock(&g_srw_table_mtx); }
#endif

static gx_srw_slot *srw_get_or_init(uint64_t key, bool allow_create) {
    if (!key) return NULL;
    lock_srw_table();
    for (uint32_t i = 0; i < GX_SRW_CAP; i++) {
        if (g_srw[i].in_use && g_srw[i].guest_key == key) {
            unlock_srw_table();
            return &g_srw[i];
        }
    }
    if (!allow_create) {
        unlock_srw_table();
        return NULL;
    }
    for (uint32_t i = 0; i < GX_SRW_CAP; i++) {
        if (!g_srw[i].in_use) {
            g_srw[i].in_use = true;
            g_srw[i].guest_key = key;
#if defined(__SWITCH__)
            mutexInit(&g_srw[i].mtx);
            condvarInit(&g_srw[i].cv);
#else
            pthread_mutex_init(&g_srw[i].mtx, NULL);
            pthread_cond_init(&g_srw[i].cv, NULL);
#endif
            unlock_srw_table();
            return &g_srw[i];
        }
    }
    unlock_srw_table();
    return NULL;
}

void gx_win32_set_image_base(uint64_t base) { g_image_base = base; }
void gx_win32_set_cmdline_utf16(const uint16_t *cmdline) {
    g_cmdline = cmdline ? cmdline : g_default_cmdline;
}
bool gx_win32_register_dispatch(uint64_t guest_addr, gx_gate_fn fn) {
    if (!guest_addr || !fn) return false;
    for (uint32_t i = 0; i < g_dispatch_count; i++) {
        if (g_dispatch[i].addr == guest_addr) {
            g_dispatch[i].fn = fn;
            return true;
        }
    }
    if (g_dispatch_count >= GX_DISPATCH_CAP) return false;
    g_dispatch[g_dispatch_count].addr = guest_addr;
    g_dispatch[g_dispatch_count].fn = fn;
    g_dispatch_count++;
    return true;
}
void gx_win32_reset_dispatch(void) { g_dispatch_count = 0; }
bool gx_win32_quit_requested(int *out_code) {
    if (out_code) *out_code = g_quit_code;
    return g_quit_requested;
}

void __gate_call_indirect(gx_gate_cpu *cpu, uint64_t target) {
    if (!cpu || !target) abort();
    for (uint32_t i = 0; i < g_dispatch_count; i++) {
        if (g_dispatch[i].addr == target) {
            g_dispatch[i].fn(cpu);
            return;
        }
    }
    /* Fail loud: unregistered indirect target must never silently succeed. */
    abort();
}

void __gate_cpuid(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t leaf = (uint32_t)(cpu->r[GX_REG_RAX] & 0xFFFFFFFFu);
    if (leaf == 0u) {
        /* Max leaf = 1, vendor string "GATE-NX-A64 " */
        cpu->r[GX_REG_RAX] = 1u;
        cpu->r[GX_REG_RBX] = 0x45544147u; /* "GATE" */
        cpu->r[GX_REG_RDX] = 0x2D584E2Du; /* "-NX-" */
        cpu->r[GX_REG_RCX] = 0x20343641u; /* "A64 " */
    } else {
        /* Honest baseline: no AVX/AVX2/FMA/SSE4.2 claims. */
        cpu->r[GX_REG_RAX] = 0u;
        cpu->r[GX_REG_RBX] = 0u;
        cpu->r[GX_REG_RCX] = 0u;
        cpu->r[GX_REG_RDX] = 0u;
    }
}

void __gate_xgetbv(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
    cpu->r[GX_REG_RDX] = 0u;
}

static _Thread_local uint8_t g_win64_teb[0x100];
static _Thread_local uint8_t g_win64_tls_block[0x4000];
static _Thread_local uint64_t g_win64_tls_array[8];
static _Thread_local bool g_win64_teb_init = false;
static const uint8_t *g_tls_template_raw = NULL;
static uint32_t g_tls_template_raw_size = 0u;
static uint32_t g_tls_template_total_size = 0u;

void gx_win32_set_tls_template(const void *raw, uint32_t raw_size, uint32_t total_size) {
    g_tls_template_raw = (const uint8_t *)raw;
    g_tls_template_raw_size = raw_size;
    g_tls_template_total_size = total_size;
}

uint64_t __gate_teb_base(void) {
    if (!g_win64_teb_init) {
        memset(g_win64_teb, 0, sizeof(g_win64_teb));
        memset(g_win64_tls_block, 0, sizeof(g_win64_tls_block));
        if (g_tls_template_raw && g_tls_template_raw_size > 0u) {
            size_t copy_n = g_tls_template_raw_size;
            if (copy_n > sizeof(g_win64_tls_block)) copy_n = sizeof(g_win64_tls_block);
            memcpy(g_win64_tls_block, g_tls_template_raw, copy_n);
        }
        for (size_t i = 0; i < 8u; i++) {
            g_win64_tls_array[i] = (uint64_t)(uintptr_t)g_win64_tls_block;
        }
        uint64_t self = (uint64_t)(uintptr_t)g_win64_teb;
        uint64_t tls_ptr = (uint64_t)(uintptr_t)g_win64_tls_array;
        uint64_t stack_base = (uint64_t)(uintptr_t)&self;
        uint64_t stack_limit = (stack_base > UINT64_C(0x100000)) ? (stack_base - UINT64_C(0x100000)) : 0u;
        memcpy(g_win64_teb + 0x08u, &stack_base, 8u);  /* NtTib.StackBase */
        memcpy(g_win64_teb + 0x10u, &stack_limit, 8u); /* NtTib.StackLimit */
        memcpy(g_win64_teb + 0x30u, &self, 8u);        /* NtTib.Self (gs:[0x30]) */
        uint32_t pid = gx_win32_current_process_id();
        uint32_t tid = gx_win32_current_thread_id();
        memcpy(g_win64_teb + 0x40u, &pid, 4u);         /* ClientId.UniqueProcess */
        memcpy(g_win64_teb + 0x48u, &tid, 4u);         /* ClientId.UniqueThread */
        memcpy(g_win64_teb + 0x58u, &tls_ptr, 8u);     /* ThreadLocalStoragePointer (gs:[0x58]) */
        g_win64_teb_init = true;
    }
    return (uint64_t)(uintptr_t)g_win64_teb;
}

uint64_t gx_win32_filetime_utc_100ns(void) {
    struct timespec ts;
    memset(&ts, 0, sizeof(ts));
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || ts.tv_sec < 0) return 0;
    uint64_t sec = (uint64_t)ts.tv_sec + GX_WIN32_EPOCH_DIFF_SEC;
    uint64_t nsec = (uint64_t)(ts.tv_nsec >= 0 ? ts.tv_nsec : 0);
    return sec * GX_100NS_PER_SEC + (nsec / UINT64_C(100));
}

uint32_t gx_win32_current_thread_id(void) {
#if defined(__SWITCH__)
    return (uint32_t)threadGetCurHandle();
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
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0 || ts.tv_sec < 0) return 0;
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
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    uint64_t ft = gx_win32_filetime_utc_100ns();
    uint32_t parts[2] = { (uint32_t)(ft & 0xFFFFFFFFu), (uint32_t)(ft >> 32) };
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], parts, sizeof(parts));
}

void iat_KERNEL32_dll_GetCurrentThreadId(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (uint64_t)gx_win32_current_thread_id();
}

void iat_KERNEL32_dll_GetCurrentProcessId(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (uint64_t)gx_win32_current_process_id();
}

void iat_KERNEL32_dll_GetCurrentProcess(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = UINT64_C(0xFFFFFFFFFFFFFFFF);
}

void iat_KERNEL32_dll_QueryPerformanceCounter(gx_gate_cpu *cpu) {
    if (!cpu) return;
    if (!cpu->r[GX_REG_RCX]) { cpu->r[GX_REG_RAX] = 0; return; }
    int64_t counter = gx_win32_qpc_counter();
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], &counter, sizeof(counter));
    cpu->r[GX_REG_RAX] = 1;
}

void iat_KERNEL32_dll_QueryPerformanceFrequency(gx_gate_cpu *cpu) {
    if (!cpu) return;
    if (!cpu->r[GX_REG_RCX]) { cpu->r[GX_REG_RAX] = 0; return; }
    int64_t freq = gx_win32_qpc_frequency();
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], &freq, sizeof(freq));
    cpu->r[GX_REG_RAX] = 1;
}

void iat_KERNEL32_dll_Sleep(gx_gate_cpu *cpu) {
    if (!cpu) return;
    gx_win32_sleep_ms((uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu));
}

void iat_KERNEL32_dll_InitializeSRWLock(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    (void)srw_get_or_init(cpu->r[GX_REG_RCX], true);
}

void iat_KERNEL32_dll_AcquireSRWLockExclusive(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    gx_srw_slot *s = srw_get_or_init(cpu->r[GX_REG_RCX], true);
    if (!s) abort();
#if defined(__SWITCH__)
    mutexLock(&s->mtx);
#else
    pthread_mutex_lock(&s->mtx);
#endif
}

void iat_KERNEL32_dll_ReleaseSRWLockExclusive(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    gx_srw_slot *s = srw_get_or_init(cpu->r[GX_REG_RCX], false);
    if (!s) abort();
#if defined(__SWITCH__)
    mutexUnlock(&s->mtx);
#else
    pthread_mutex_unlock(&s->mtx);
#endif
}

void iat_KERNEL32_dll_SleepConditionVariableSRW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    gx_srw_slot *s = srw_get_or_init(cpu->r[GX_REG_RDX], false);
    uint32_t ms = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    if (!s) { cpu->r[GX_REG_RAX] = 0; return; }
#if defined(__SWITCH__)
    Result r = (ms == 0xFFFFFFFFu)
        ? condvarWait(&s->cv, &s->mtx)
        : condvarWaitTimeout(&s->cv, &s->mtx, (u64)ms * UINT64_C(1000000));
    cpu->r[GX_REG_RAX] = R_SUCCEEDED(r) ? 1u : 0u;
#else
    int rc;
    if (ms == 0xFFFFFFFFu) {
        rc = pthread_cond_wait(&s->cv, &s->mtx);
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += (time_t)(ms / 1000u);
        ts.tv_nsec += (long)((ms % 1000u) * 1000000u);
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        rc = pthread_cond_timedwait(&s->cv, &s->mtx, &ts);
    }
    cpu->r[GX_REG_RAX] = (rc == 0) ? 1u : 0u;
#endif
}

void iat_KERNEL32_dll_WakeAllConditionVariable(gx_gate_cpu *cpu) {
    (void)cpu;
    lock_srw_table();
    for (uint32_t i = 0; i < GX_SRW_CAP; i++) {
        if (g_srw[i].in_use) {
#if defined(__SWITCH__)
            condvarWakeAll(&g_srw[i].cv);
#else
            pthread_cond_broadcast(&g_srw[i].cv);
#endif
        }
    }
    unlock_srw_table();
}

void iat_KERNEL32_dll_InitializeCriticalSection(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    (void)srw_get_or_init(cpu->r[GX_REG_RCX], true);
}

void iat_KERNEL32_dll_EnterCriticalSection(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_AcquireSRWLockExclusive(cpu);
}

void iat_KERNEL32_dll_LeaveCriticalSection(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_ReleaseSRWLockExclusive(cpu);
}

void iat_KERNEL32_dll_SetCriticalSectionSpinCount(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

#define GX_TLS_SLOTS 128u
static _Thread_local uint64_t g_tls_slots[GX_TLS_SLOTS];
static uint32_t g_tls_next = 0;
static _Thread_local uint32_t g_last_error = 0;
static uint32_t g_timer_period_ms = 1u;
static uint64_t g_console_ctrl_handler = 0;
static uint16_t g_cwd_utf16[260] = { 's','d','m','c',':','/',0 };
static const uint16_t g_exe_path_utf16[] = { 's','d','m','c',':','/','s','w','i','t','c','h','/','g','a','t','e','-','n','x','.','n','r','o',0 };

void iat_KERNEL32_dll_TlsAlloc(gx_gate_cpu *cpu) {
    if (!cpu) return;
    lock_srw_table();
    if (g_tls_next >= GX_TLS_SLOTS) {
        unlock_srw_table();
        g_last_error = 8u; /* ERROR_NOT_ENOUGH_MEMORY */
        cpu->r[GX_REG_RAX] = 0xFFFFFFFFu;
        return;
    }
    uint32_t slot = g_tls_next++;
    unlock_srw_table();
    cpu->r[GX_REG_RAX] = slot;
}

void iat_KERNEL32_dll_TlsFree(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t idx = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    if (idx < GX_TLS_SLOTS) {
        g_tls_slots[idx] = 0u;
        cpu->r[GX_REG_RAX] = 1u;
    } else {
        g_last_error = 87u; /* ERROR_INVALID_PARAMETER */
        cpu->r[GX_REG_RAX] = 0u;
    }
}

void iat_KERNEL32_dll_CreateMutexW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    static uint64_t s_next_mutex_id = UINT64_C(0x50000);
    lock_srw_table();
    uint64_t key = s_next_mutex_id++;
    unlock_srw_table();
    gx_srw_slot *s = srw_get_or_init(key, true);
    if (!s) { cpu->r[GX_REG_RAX] = 0u; return; }
    if (cpu->r[GX_REG_RDX]) { /* bInitialOwner */
#if defined(__SWITCH__)
        mutexLock(&s->mtx);
#else
        pthread_mutex_lock(&s->mtx);
#endif
    }
    g_last_error = 0u;
    cpu->r[GX_REG_RAX] = key;
}

void iat_KERNEL32_dll_ReleaseMutex(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    gx_srw_slot *s = srw_get_or_init(cpu->r[GX_REG_RCX], false);
    if (!s) { cpu->r[GX_REG_RAX] = 0u; return; }
#if defined(__SWITCH__)
    mutexUnlock(&s->mtx);
#else
    pthread_mutex_unlock(&s->mtx);
#endif
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetCurrentThread(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = UINT64_C(0xFFFFFFFFFFFFFFFE);
}

void iat_KERNEL32_dll_GetLastError(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = g_last_error;
}

void iat_KERNEL32_dll_GetLocalTime(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    struct timespec ts;
    memset(&ts, 0, sizeof(ts));
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv;
    memset(&tmv, 0, sizeof(tmv));
    localtime_r(&ts.tv_sec, &tmv);
    uint16_t st[8];
    st[0] = (uint16_t)(tmv.tm_year + 1900);
    st[1] = (uint16_t)(tmv.tm_mon + 1);
    st[2] = (uint16_t)tmv.tm_wday;
    st[3] = (uint16_t)tmv.tm_mday;
    st[4] = (uint16_t)tmv.tm_hour;
    st[5] = (uint16_t)tmv.tm_min;
    st[6] = (uint16_t)tmv.tm_sec;
    st[7] = (uint16_t)(ts.tv_nsec / 1000000L);
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], st, sizeof(st));
}

void iat_KERNEL32_dll_GetCurrentDirectoryW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t cap = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t len = 0;
    while (g_cwd_utf16[len]) len++;
    if (!dst || cap <= len) { cpu->r[GX_REG_RAX] = (uint64_t)(len + 1u); return; }
    memcpy(dst, g_cwd_utf16, (len + 1u) * sizeof(uint16_t));
    cpu->r[GX_REG_RAX] = (uint64_t)len;
}

void iat_KERNEL32_dll_SetCurrentDirectoryW(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    const uint16_t *src = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    size_t len = 0;
    while (src[len] && len < 259u) { g_cwd_utf16[len] = src[len]; len++; }
    g_cwd_utf16[len] = 0;
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetModuleFileNameW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t cap = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    if (!dst || cap == 0u) { cpu->r[GX_REG_RAX] = 0u; return; }
    size_t n = 0;
    while (g_exe_path_utf16[n] && n + 1u < cap) { dst[n] = g_exe_path_utf16[n]; n++; }
    dst[n] = 0;
    cpu->r[GX_REG_RAX] = (uint64_t)n;
}

void iat_KERNEL32_dll_GetModuleHandleExW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t name = cpu->r[GX_REG_RDX];
    uint64_t *out_mod = (uint64_t *)(uintptr_t)cpu->r[GX_REG_R8];
    if (!out_mod) { cpu->r[GX_REG_RAX] = 0u; return; }
    if (name == 0u) { *out_mod = g_image_base; cpu->r[GX_REG_RAX] = 1u; return; }
    *out_mod = 0u;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_GetConsoleWindow(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_SetConsoleCtrlHandler(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_console_ctrl_handler = cpu->r[GX_REG_RCX];
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_SetThreadAffinityMask(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t req = cpu->r[GX_REG_RDX];
#if defined(__SWITCH__)
    /* Switch Horizon exposes cores 0..2 for user applications. */
    uint64_t mask = req & 0x7u;
    if (!mask) mask = 0x7u;
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, -1, (u32)mask);
    cpu->r[GX_REG_RAX] = 0x7u;
#else
    cpu->r[GX_REG_RAX] = req ? req : 1u;
#endif
}

void iat_WINMM_dll_timeBeginPeriod(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_timer_period_ms = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    cpu->r[GX_REG_RAX] = 0u; /* TIMERR_NOERROR */
}

void iat_api_ms_win_crt_heap_l1_1_0_dll_malloc(gx_gate_cpu *cpu) {
    if (!cpu) return;
    void *p = malloc((size_t)cpu->r[GX_REG_RCX]);
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)p;
}

void iat_api_ms_win_crt_heap_l1_1_0_dll_free(gx_gate_cpu *cpu) {
    if (!cpu) return;
    free((void *)(uintptr_t)cpu->r[GX_REG_RCX]);
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll___acrt_iob_func(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t idx = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    FILE *f = (idx == 0u) ? stdin : (idx == 1u) ? stdout : stderr;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)f;
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll__fileno(gx_gate_cpu *cpu) {
    if (!cpu) return;
    FILE *f = (FILE *)(uintptr_t)cpu->r[GX_REG_RCX];
    if (!f) { cpu->r[GX_REG_RAX] = UINT64_C(0xFFFFFFFFFFFFFFFF); return; }
#if defined(__SWITCH__)
    int fd = (f == stdin) ? 0 : (f == stdout) ? 1 : (f == stderr) ? 2 : -1;
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)fd;
#else
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)fileno(f);
#endif
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll__setmode(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0x4000u; /* _O_TEXT */
}

void iat_api_ms_win_crt_string_l1_1_0_dll_wcsncmp(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *a = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    const uint16_t *b = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (!a || !b) { cpu->r[GX_REG_RAX] = 0u; return; }
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || a[i] == 0u) {
            cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)((int)a[i] - (int)b[i]);
            return;
        }
    }
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_wcsncpy(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    const uint16_t *src = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (!dst || !src) { cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)dst; return; }
    size_t i = 0;
    for (; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = 0u;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)dst;
}

void iat_KERNEL32_dll_TlsGetValue(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t idx = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    cpu->r[GX_REG_RAX] = (idx < GX_TLS_SLOTS) ? g_tls_slots[idx] : 0u;
}

void iat_KERNEL32_dll_TlsSetValue(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t idx = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    if (idx < GX_TLS_SLOTS) {
        g_tls_slots[idx] = cpu->r[GX_REG_RDX];
        cpu->r[GX_REG_RAX] = 1u;
    } else {
        cpu->r[GX_REG_RAX] = 0u;
    }
}

void iat_KERNEL32_dll_DeleteCriticalSection(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    lock_srw_table();
    for (uint32_t i = 0; i < GX_SRW_CAP; i++) {
        if (g_srw[i].in_use && g_srw[i].guest_key == cpu->r[GX_REG_RCX]) {
#if !defined(__SWITCH__)
            pthread_mutex_destroy(&g_srw[i].mtx);
            pthread_cond_destroy(&g_srw[i].cv);
#endif
            g_srw[i].in_use = false;
            g_srw[i].guest_key = 0;
            break;
        }
    }
    unlock_srw_table();
}

void iat_KERNEL32_dll_GetCommandLineW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)g_cmdline;
}

void iat_KERNEL32_dll_GetModuleHandleW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (cpu->r[GX_REG_RCX] == 0) ? g_image_base : 0u;
}

void iat_KERNEL32_dll_GetStartupInfoW(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    uint8_t *dst = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    memset(dst, 0, 104u); /* sizeof(STARTUPINFOW) on Win64 */
    uint32_t cb = 104u;
    memcpy(dst, &cb, sizeof(cb));
}

void iat_KERNEL32_dll_IsDebuggerPresent(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_IsProcessorFeaturePresent(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t feat = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    /* Honest baseline capabilities: no AVX/AVX2/AVX-512 claims. */
    switch (feat) {
    case 2:  /* PF_COMPARE_EXCHANGE_DOUBLE */
    case 6:  /* PF_XMMI_INSTRUCTIONS_AVAILABLE */
    case 10: /* PF_XMMI64_INSTRUCTIONS_AVAILABLE */
        cpu->r[GX_REG_RAX] = 1u;
        break;
    default:
        cpu->r[GX_REG_RAX] = 0u;
        break;
    }
}

void iat_KERNEL32_dll_SetErrorMode(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t prev = g_error_mode;
    g_error_mode = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    cpu->r[GX_REG_RAX] = prev;
}

void iat_KERNEL32_dll_SetUnhandledExceptionFilter(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t prev = g_unhandled_filter;
    g_unhandled_filter = cpu->r[GX_REG_RCX];
    cpu->r[GX_REG_RAX] = prev;
}

void iat_KERNEL32_dll_UnhandledExceptionFilter(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 1u; /* EXCEPTION_EXECUTE_HANDLER */
}

void iat_KERNEL32_dll_TerminateProcess(gx_gate_cpu *cpu) {
    int code = cpu ? (int)(cpu->r[GX_REG_RDX] & 0xFFFFFFFFu) : 1;
#if defined(__SWITCH__)
    diagAbortWithResult(MAKERESULT(Module_Libnx, (u32)(code ? code : 1)));
#else
    _Exit(code);
#endif
}

void iat_KERNEL32_dll_RtlCaptureContext(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    memset((void *)(uintptr_t)cpu->r[GX_REG_RCX], 0, 1232u); /* sizeof(CONTEXT) on Win64 */
}

void iat_KERNEL32_dll_RtlLookupFunctionEntry(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_RtlVirtualUnwind(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_SHELL32_dll_CommandLineToArgvW(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX] || !cpu->r[GX_REG_RDX]) {
        if (cpu) cpu->r[GX_REG_RAX] = 0u;
        return;
    }
    const uint16_t *s = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    size_t len = 0;
    while (s[len]) len++;

    size_t max_args = (len / 2u) + 2u;
    size_t bytes = max_args * sizeof(uint16_t *) + (len + 1u) * sizeof(uint16_t);
    uint8_t *buf = (uint8_t *)calloc(1u, bytes);
    if (!buf) { cpu->r[GX_REG_RAX] = 0u; return; }

    uint16_t **argv = (uint16_t **)buf;
    uint16_t *out = (uint16_t *)(buf + max_args * sizeof(uint16_t *));
    int argc = 0;
    size_t i = 0, o = 0;
    while (i < len) {
        while (i < len && (s[i] == ' ' || s[i] == '\t')) i++;
        if (i >= len) break;
        argv[argc++] = &out[o];
        bool in_q = false;
        while (i < len && (in_q || (s[i] != ' ' && s[i] != '\t'))) {
            if (s[i] == '"') { in_q = !in_q; i++; continue; }
            out[o++] = s[i++];
        }
        out[o++] = 0;
    }
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RDX], &argc, sizeof(argc));
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)argv;
}

void iat_USER32_dll_PostQuitMessage(gx_gate_cpu *cpu) {
    g_quit_requested = true;
    g_quit_code = cpu ? (int)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu) : 0;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__set_invalid_parameter_handler(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t prev = g_invalid_param_handler;
    g_invalid_param_handler = cpu->r[GX_REG_RCX];
    cpu->r[GX_REG_RAX] = prev;
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll___stdio_common_vswprintf(gx_gate_cpu *cpu) {
    /* Bounded UTF-16LE formatter: copies literal format string (truncated cleanly)
     * when no va_list expansion is required; returns -1 on null/zero buffer. */
    if (!cpu) return;
    uint16_t *buf = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t cap = (size_t)cpu->r[GX_REG_R8];
    const uint16_t *fmt = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_R9];
    if (!buf || cap == 0 || !fmt) {
        cpu->r[GX_REG_RAX] = UINT64_C(0xFFFFFFFFFFFFFFFF);
        return;
    }
    size_t n = 0;
    while (fmt[n] && n + 1u < cap) {
        buf[n] = fmt[n];
        n++;
    }
    buf[n] = 0;
    cpu->r[GX_REG_RAX] = (uint64_t)n;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_iswspace(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t c = (uint16_t)(cpu->r[GX_REG_RCX] & 0xFFFFu);
    cpu->r[GX_REG_RAX] = (c == ' ' || (c >= '\t' && c <= '\r') || c == 0x00A0u) ? 1u : 0u;
}

void iat_api_ms_win_crt_utility_l1_1_0_dll_srand(gx_gate_cpu *cpu) {
    if (!cpu) return;
    srand((unsigned int)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu));
}

static const uint16_t g_computer_name_utf16[] = { 'G','A','T','E','-','N','X',0 };

void iat_KERNEL32_dll_FindResourceW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 1813u; /* ERROR_RESOURCE_TYPE_NOT_FOUND */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_LoadResource(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 1813u;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_LockResource(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_SizeofResource(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_GetComputerNameW(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RDX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint32_t *plen = (uint32_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t len = 7u; /* "GATE-NX" without null */
    if (!dst || *plen <= len) {
        *plen = len + 1u;
        g_last_error = 111u; /* ERROR_BUFFER_OVERFLOW */
        cpu->r[GX_REG_RAX] = 0u;
        return;
    }
    memcpy(dst, g_computer_name_utf16, (len + 1u) * sizeof(uint16_t));
    *plen = len;
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetStdHandle(gx_gate_cpu *cpu) {
    if (!cpu) return;
    int32_t which = (int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    FILE *f = (which == -10) ? stdin : (which == -11) ? stdout : (which == -12) ? stderr : NULL;
    cpu->r[GX_REG_RAX] = f ? (uint64_t)(uintptr_t)f : UINT64_C(0xFFFFFFFFFFFFFFFF);
}

void iat_KERNEL32_dll_GetFileType(gx_gate_cpu *cpu) {
    if (!cpu) return;
    FILE *f = (FILE *)(uintptr_t)cpu->r[GX_REG_RCX];
    if (f == stdin || f == stdout || f == stderr) {
        cpu->r[GX_REG_RAX] = 2u; /* FILE_TYPE_CHAR */
        return;
    }
    cpu->r[GX_REG_RAX] = 0u; /* FILE_TYPE_UNKNOWN */
}

static uint32_t gx_logical_cpu_count(void) {
#if defined(__SWITCH__)
    return 3u; /* Horizon exposes cores 0..2 to user apps. */
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return (n > 0) ? (uint32_t)n : 1u;
#endif
}

void iat_KERNEL32_dll_GetSystemInfo(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    uint8_t *out = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    memset(out, 0, 48u); /* sizeof(SYSTEM_INFO) on Win64 */
    uint32_t ncpu = gx_logical_cpu_count();
    uint64_t mask = (ncpu >= 64u) ? UINT64_MAX : ((UINT64_C(1) << ncpu) - 1u);
    uint16_t arch = 9u; /* PROCESSOR_ARCHITECTURE_AMD64 */
    uint32_t page = 4096u;
    uint64_t min_addr = UINT64_C(0x10000);
    uint64_t max_addr = UINT64_C(0x7FFFFFFEFFFF);
    uint32_t proc_type = 8664u;
    uint32_t alloc_gran = 65536u;
    memcpy(out + 0,  &arch, 2u);
    memcpy(out + 4,  &page, 4u);
    memcpy(out + 8,  &min_addr, 8u);
    memcpy(out + 16, &max_addr, 8u);
    memcpy(out + 24, &mask, 8u);
    memcpy(out + 32, &ncpu, 4u);
    memcpy(out + 36, &proc_type, 4u);
    memcpy(out + 40, &alloc_gran, 4u);
}

void iat_KERNEL32_dll_GetLogicalProcessorInformationEx(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 120u; /* ERROR_CALL_NOT_IMPLEMENTED; caller falls back to GetSystemInfo */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_GetNumaNodeProcessorMaskEx(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RDX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    uint16_t node = (uint16_t)(cpu->r[GX_REG_RCX] & 0xFFFFu);
    if (node != 0u) { g_last_error = 87u; cpu->r[GX_REG_RAX] = 0u; return; }
    uint8_t *ga = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    memset(ga, 0, 16u); /* sizeof(GROUP_AFFINITY) */
    uint32_t ncpu = gx_logical_cpu_count();
    uint64_t mask = (ncpu >= 64u) ? UINT64_MAX : ((UINT64_C(1) << ncpu) - 1u);
    memcpy(ga, &mask, 8u);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetNumaProcessorNodeEx(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RDX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    uint16_t zero = 0u;
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RDX], &zero, 2u);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetProcAddress(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 127u; /* ERROR_PROC_NOT_FOUND */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_GetThreadIdealProcessorEx(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RDX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    memset((void *)(uintptr_t)cpu->r[GX_REG_RDX], 0, 4u); /* PROCESSOR_NUMBER {0,0,0} */
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GlobalMemoryStatusEx(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    uint8_t *ms = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint32_t dw_len = 0u;
    memcpy(&dw_len, ms, 4u);
    if (dw_len < 64u) { g_last_error = 87u; cpu->r[GX_REG_RAX] = 0u; return; }
    uint64_t total_phys = 0u, used_phys = 0u;
#if defined(__SWITCH__)
    svcGetInfo(&total_phys, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used_phys,  InfoType_UsedMemorySize,  CUR_PROCESS_HANDLE, 0);
#elif defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
    long pages = sysconf(_SC_PHYS_PAGES);
    long psize = sysconf(_SC_PAGESIZE);
    if (pages > 0 && psize > 0) total_phys = (uint64_t)pages * (uint64_t)psize;
#endif
    uint64_t avail_phys = (total_phys > used_phys) ? (total_phys - used_phys) : 0u;
    uint32_t load = total_phys ? (uint32_t)((used_phys * 100u) / total_phys) : 0u;
    uint64_t total_virt = UINT64_C(0x7FFFFFFEFFFF);
    memset(ms, 0, 64u);
    memcpy(ms + 0,  &dw_len, 4u);
    memcpy(ms + 4,  &load, 4u);
    memcpy(ms + 8,  &total_phys, 8u);
    memcpy(ms + 16, &avail_phys, 8u);
    memcpy(ms + 24, &total_phys, 8u); /* TotalPageFile */
    memcpy(ms + 32, &avail_phys, 8u); /* AvailPageFile */
    memcpy(ms + 40, &total_virt, 8u);
    memcpy(ms + 48, &total_virt, 8u);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_IsProcessInJob(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_R8]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    int32_t no = 0;
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_R8], &no, 4u);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_QueryInformationJobObject(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 87u; /* ERROR_INVALID_PARAMETER */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_VerSetConditionMask(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t mask = cpu->r[GX_REG_RCX];
    uint32_t type_mask = (uint32_t)(cpu->r[GX_REG_RDX] & 0xFFFFFFFFu);
    uint8_t cond = (uint8_t)(cpu->r[GX_REG_R8] & 0x7u);
    for (uint32_t bit = 0; bit < 21u; bit++) {
        if (type_mask & (1u << bit)) {
            mask &= ~(UINT64_C(7) << (bit * 3u));
            mask |= ((uint64_t)cond) << (bit * 3u);
        }
    }
    cpu->r[GX_REG_RAX] = mask;
}

void iat_KERNEL32_dll_VerifyVersionInfoW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 1150u; /* ERROR_OLD_WIN_VERSION */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_OLEAUT32_dll__2(gx_gate_cpu *cpu) {
    /* Ordinal #2: SysAllocString(const OLECHAR *psz) -> BSTR. */
    if (!cpu) return;
    const uint16_t *src = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    if (!src) { cpu->r[GX_REG_RAX] = 0u; return; }
    size_t len = 0;
    while (src[len]) len++;
    uint32_t byte_len = (uint32_t)(len * sizeof(uint16_t));
    uint8_t *raw = (uint8_t *)malloc(4u + byte_len + 2u);
    if (!raw) { cpu->r[GX_REG_RAX] = 0u; return; }
    memcpy(raw, &byte_len, 4u);
    memcpy(raw + 4u, src, byte_len);
    raw[4u + byte_len] = 0u;
    raw[5u + byte_len] = 0u;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)(raw + 4u);
}

void iat_USER32_dll_GetSystemMetrics(gx_gate_cpu *cpu) {
    if (!cpu) return;
    int idx = (int)(int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    int val = 0;
    switch (idx) {
    case 0:  /* SM_CXSCREEN */
    case 78: /* SM_CXVIRTUALSCREEN */
        val = 1280; break;
    case 1:  /* SM_CYSCREEN */
    case 79: /* SM_CYVIRTUALSCREEN */
        val = 720; break;
    case 80: /* SM_CMONITORS */
        val = 1; break;
    default:
        val = 0; break;
    }
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)val;
}

static size_t gx_utf16_to_ascii(const uint16_t *src, char *dst, size_t cap) {
    size_t n = 0;
    if (!src || !dst || cap == 0u) return 0u;
    while (src[n] && src[n] < 128u && n + 1u < cap) {
        dst[n] = (char)src[n];
        n++;
    }
    dst[n] = '\0';
    return n;
}

void iat_api_ms_win_crt_convert_l1_1_0_dll__wtof(gx_gate_cpu *cpu) {
    if (!cpu) return;
    char buf[128];
    gx_utf16_to_ascii((const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX], buf, sizeof(buf));
    double v = strtod(buf, NULL);
    uint64_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    cpu->xmm[0][0] = bits;
}

void iat_api_ms_win_crt_convert_l1_1_0_dll__wtoi(gx_gate_cpu *cpu) {
    if (!cpu) return;
    char buf[128];
    gx_utf16_to_ascii((const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX], buf, sizeof(buf));
    int32_t v = (int32_t)strtol(buf, NULL, 10);
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)v;
}

void iat_ole32_dll_CoCreateInstance(gx_gate_cpu *cpu) {
    if (!cpu) return;
    if (cpu->r[GX_REG_R8]) *(uint64_t *)(uintptr_t)cpu->r[GX_REG_R8] = 0u;
    cpu->r[GX_REG_RAX] = UINT64_C(0x80004001); /* E_NOTIMPL */
}

void iat_ole32_dll_CoInitializeEx(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = UINT64_C(0x80004001); /* E_NOTIMPL */
}

void iat_ole32_dll_CoInitializeSecurity(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = UINT64_C(0x80004001); /* E_NOTIMPL */
}

void iat_ole32_dll_CoUninitialize(gx_gate_cpu *cpu) {
    (void)cpu;
}

void iat_ole32_dll_CoTaskMemFree(gx_gate_cpu *cpu) {
    if (!cpu) return;
    free((void *)(uintptr_t)cpu->r[GX_REG_RCX]);
}

void iat_ADVAPI32_dll_GetUserNameW(gx_gate_cpu *cpu) {
    static const uint16_t k_user[] = { 'G','A','T','E',0 };
    if (!cpu || !cpu->r[GX_REG_RDX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint32_t *plen = (uint32_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t need = 5u; /* "GATE\0" */
    if (!dst || *plen < need) {
        *plen = need;
        g_last_error = 122u; /* ERROR_INSUFFICIENT_BUFFER */
        cpu->r[GX_REG_RAX] = 0u;
        return;
    }
    memcpy(dst, k_user, need * sizeof(uint16_t));
    *plen = need;
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_AcquireSRWLockShared(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_AcquireSRWLockExclusive(cpu);
}

void iat_KERNEL32_dll_ReleaseSRWLockShared(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_ReleaseSRWLockExclusive(cpu);
}

void iat_KERNEL32_dll_GetEnvironmentVariableW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *wname = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t cap = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    if (!wname) { g_last_error = 203u; cpu->r[GX_REG_RAX] = 0u; return; }
    char name[256];
    gx_utf16_to_ascii(wname, name, sizeof(name));
    const char *val = getenv(name);
    if (!val) {
        g_last_error = 203u; /* ERROR_ENVVAR_NOT_FOUND */
        cpu->r[GX_REG_RAX] = 0u;
        return;
    }
    size_t len = strlen(val);
    if (!dst || cap <= len) {
        cpu->r[GX_REG_RAX] = (uint64_t)(len + 1u);
        return;
    }
    for (size_t i = 0; i < len; i++) dst[i] = (uint16_t)(unsigned char)val[i];
    dst[len] = 0u;
    cpu->r[GX_REG_RAX] = (uint64_t)len;
}

void iat_OLEAUT32_dll__6(gx_gate_cpu *cpu) {
    /* Ordinal #6: SysFreeString(BSTR bstr). */
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    uint8_t *bstr = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    free(bstr - 4u);
}

void iat_OLEAUT32_dll__200(gx_gate_cpu *cpu) {
    /* Ordinal #200: GetErrorInfo(ULONG dwReserved, IErrorInfo **pperrinfo). */
    if (!cpu) return;
    if (cpu->r[GX_REG_RDX]) *(uint64_t *)(uintptr_t)cpu->r[GX_REG_RDX] = 0u;
    cpu->r[GX_REG_RAX] = 1u; /* S_FALSE: no error info object set */
}

void iat_api_ms_win_crt_string_l1_1_0_dll_iswalpha(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t c = (uint16_t)(cpu->r[GX_REG_RCX] & 0xFFFFu);
    cpu->r[GX_REG_RAX] = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) ? 1u : 0u;
}

void iat_KERNEL32_dll_FormatMessageW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t flags = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    uint32_t msg_id = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    uint64_t buf_arg = *(const uint64_t *)(uintptr_t)(cpu->r[GX_REG_RSP] + 0x28u);
    uint32_t nsize = *(const uint32_t *)(uintptr_t)(cpu->r[GX_REG_RSP] + 0x30u);
    char ascii[64];
    int n = snprintf(ascii, sizeof(ascii), "Win32 error %u", msg_id);
    if (n <= 0 || !buf_arg) { cpu->r[GX_REG_RAX] = 0u; return; }
    size_t len = (size_t)n;
    if (flags & 0x100u) { /* FORMAT_MESSAGE_ALLOCATE_BUFFER */
        uint16_t *out = (uint16_t *)malloc((len + 1u) * sizeof(uint16_t));
        if (!out) { cpu->r[GX_REG_RAX] = 0u; return; }
        for (size_t i = 0; i < len; i++) out[i] = (uint16_t)(unsigned char)ascii[i];
        out[len] = 0u;
        *(uint64_t *)(uintptr_t)buf_arg = (uint64_t)(uintptr_t)out;
        cpu->r[GX_REG_RAX] = (uint64_t)len;
        return;
    }
    uint16_t *dst = (uint16_t *)(uintptr_t)buf_arg;
    if (nsize == 0u) { cpu->r[GX_REG_RAX] = 0u; return; }
    size_t copy = (len < (size_t)(nsize - 1u)) ? len : (size_t)(nsize - 1u);
    for (size_t i = 0; i < copy; i++) dst[i] = (uint16_t)(unsigned char)ascii[i];
    dst[copy] = 0u;
    cpu->r[GX_REG_RAX] = (uint64_t)copy;
}

void iat_USER32_dll_SystemParametersInfoW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t action = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    uint64_t pv = cpu->r[GX_REG_R8];
    if (action == 0x0030u && pv) { /* SPI_GETWORKAREA: 1280x720 */
        int32_t rect[4] = { 0, 0, 1280, 720 };
        memcpy((void *)(uintptr_t)pv, rect, sizeof(rect));
        cpu->r[GX_REG_RAX] = 1u;
        return;
    }
    g_last_error = 120u; /* ERROR_CALL_NOT_IMPLEMENTED */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_USER32_dll_EnumDisplayDevicesW(gx_gate_cpu *cpu) {
    static const uint16_t k_dev[] = { 'G','A','T','E','-','N','X',0 };
    static const uint16_t k_str[] = { 'S','w','i','t','c','h',' ','d','e','k','o','3','d',0 };
    if (!cpu) return;
    uint32_t idx = (uint32_t)(cpu->r[GX_REG_RDX] & 0xFFFFFFFFu);
    uint8_t *dd = (uint8_t *)(uintptr_t)cpu->r[GX_REG_R8];
    if (idx != 0u || !dd) { cpu->r[GX_REG_RAX] = 0u; return; }
    uint32_t cb = 0u;
    memcpy(&cb, dd, 4u);
    if (cb < 840u) { cpu->r[GX_REG_RAX] = 0u; return; }
    memset(dd + 4u, 0, cb - 4u);
    memcpy(dd + 4u,   k_dev, sizeof(k_dev));
    memcpy(dd + 68u,  k_str, sizeof(k_str));
    uint32_t flags = 0x00000005u; /* ATTACHED_TO_DESKTOP | PRIMARY_DEVICE */
    memcpy(dd + 324u, &flags, 4u);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_api_ms_win_crt_convert_l1_1_0_dll_wcstod(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *wsrc = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint64_t *endptr = (uint64_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    char buf[256] = {0};
    gx_utf16_to_ascii(wsrc, buf, sizeof(buf));
    char *end = NULL;
    double v = strtod(buf, &end);
    if (endptr && wsrc) {
        size_t consumed = end ? (size_t)(end - buf) : 0u;
        *endptr = (uint64_t)(uintptr_t)(wsrc + consumed);
    }
    uint64_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    cpu->xmm[0][0] = bits;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_iswdigit(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t c = (uint16_t)(cpu->r[GX_REG_RCX] & 0xFFFFu);
    cpu->r[GX_REG_RAX] = (c >= '0' && c <= '9') ? 1u : 0u;
}

static uint64_t g_purecall_handler = 0u;
static uint64_t g_tls_atexit_cb = 0u;
static uint64_t g_atexit_fns[256];
static uint32_t g_atexit_count = 0u;
static const char g_narrow_cmdline[] = "gate-nx";

void iat_KERNEL32_dll_OutputDebugStringW(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    const uint16_t *ws = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    char buf[512] = {0};
    gx_utf16_to_ascii(ws, buf, sizeof(buf));
    fprintf(stderr, "[ODS] %s", buf);
}

void iat_KERNEL32_dll_SwitchToThread(gx_gate_cpu *cpu) {
    if (!cpu) return;
#if defined(__SWITCH__)
    svcSleepThread(0);
#else
    struct timespec z = {0, 0};
    nanosleep(&z, NULL);
#endif
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_VirtualAlloc(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t addr = cpu->r[GX_REG_RCX];
    size_t sz = (size_t)cpu->r[GX_REG_RDX];
    if (addr != 0u && sz != 0u) {
        cpu->r[GX_REG_RAX] = addr;
        return;
    }
    if (sz == 0u) sz = 4096u;
    size_t aligned = (sz + 4095u) & ~(size_t)4095u;
    void *p = NULL;
#if defined(__SWITCH__)
    p = memalign(4096u, aligned);
    if (!p) {
#else
    if (posix_memalign(&p, 4096u, aligned) != 0 || !p) {
#endif
        cpu->r[GX_REG_RAX] = 0u;
        return;
    }
    memset(p, 0, aligned);
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)p;
}

void iat_SHELL32_dll_SHGetKnownFolderPath(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t *pp = (uint64_t *)(uintptr_t)cpu->r[GX_REG_R9];
    if (pp) *pp = 0u;
    cpu->r[GX_REG_RAX] = UINT64_C(0x80004001); /* E_NOTIMPL */
}

void iat_VCRUNTIME140_dll__set_purecall_handler(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t prev = g_purecall_handler;
    g_purecall_handler = cpu->r[GX_REG_RCX];
    cpu->r[GX_REG_RAX] = prev;
}

void iat_VCRUNTIME140_dll_memcpy(gx_gate_cpu *cpu) {
    if (!cpu) return;
    void *dst = (void *)(uintptr_t)cpu->r[GX_REG_RCX];
    const void *src = (const void *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (dst && src && n) memcpy(dst, src, n);
    cpu->r[GX_REG_RAX] = cpu->r[GX_REG_RCX];
}

void iat_VCRUNTIME140_dll_memmove(gx_gate_cpu *cpu) {
    if (!cpu) return;
    void *dst = (void *)(uintptr_t)cpu->r[GX_REG_RCX];
    const void *src = (const void *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (dst && src && n) memmove(dst, src, n);
    cpu->r[GX_REG_RAX] = cpu->r[GX_REG_RCX];
}

void iat_VCRUNTIME140_dll_memset(gx_gate_cpu *cpu) {
    if (!cpu) return;
    void *dst = (void *)(uintptr_t)cpu->r[GX_REG_RCX];
    int c = (int)(cpu->r[GX_REG_RDX] & 0xFFu);
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (dst && n) memset(dst, c, n);
    cpu->r[GX_REG_RAX] = cpu->r[GX_REG_RCX];
}

void iat_VCRUNTIME140_dll_wcschr(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *s = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint16_t ch = (uint16_t)(cpu->r[GX_REG_RDX] & 0xFFFFu);
    if (!s) { cpu->r[GX_REG_RAX] = 0u; return; }
    for (;; s++) {
        if (*s == ch) { cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)s; return; }
        if (*s == 0u) break;
    }
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_VCRUNTIME140_dll_wcsstr(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *hay = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    const uint16_t *ndl = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    if (!hay || !ndl) { cpu->r[GX_REG_RAX] = 0u; return; }
    if (ndl[0] == 0u) { cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)hay; return; }
    for (; *hay; hay++) {
        size_t i = 0u;
        while (ndl[i] && hay[i] == ndl[i]) i++;
        if (ndl[i] == 0u) { cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)hay; return; }
    }
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_core_synch_l1_2_0_dll_WaitOnAddress(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX] || !cpu->r[GX_REG_RDX]) {
        if (cpu) cpu->r[GX_REG_RAX] = 0u;
        return;
    }
    size_t sz = (size_t)cpu->r[GX_REG_R8];
    uint32_t ms = (uint32_t)(cpu->r[GX_REG_R9] & 0xFFFFFFFFu);
    if (memcmp((const void *)(uintptr_t)cpu->r[GX_REG_RCX],
               (const void *)(uintptr_t)cpu->r[GX_REG_RDX], sz) != 0) {
        cpu->r[GX_REG_RAX] = 1u;
        return;
    }
    gx_win32_sleep_ms(ms == 0xFFFFFFFFu ? 1u : ms);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_api_ms_win_crt_heap_l1_1_0_dll__aligned_malloc(gx_gate_cpu *cpu) {
    if (!cpu) return;
    size_t sz = (size_t)cpu->r[GX_REG_RCX];
    size_t al = (size_t)cpu->r[GX_REG_RDX];
    if (al < sizeof(void *)) al = sizeof(void *);
    void *p = NULL;
#if defined(__SWITCH__)
    p = memalign(al, sz ? sz : 1u);
    if (!p) { cpu->r[GX_REG_RAX] = 0u; return; }
#else
    if (posix_memalign(&p, al, sz ? sz : 1u) != 0) { cpu->r[GX_REG_RAX] = 0u; return; }
#endif
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)p;
}

void iat_api_ms_win_crt_heap_l1_1_0_dll__aligned_free(gx_gate_cpu *cpu) {
    if (!cpu) return;
    free((void *)(uintptr_t)cpu->r[GX_REG_RCX]);
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__register_onexit_function(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t fn = cpu->r[GX_REG_RDX];
    if (fn && g_atexit_count < 256u) {
        g_atexit_fns[g_atexit_count++] = fn;
        cpu->r[GX_REG_RAX] = 0u;
    } else {
        cpu->r[GX_REG_RAX] = UINT64_C(0xFFFFFFFFFFFFFFFF);
    }
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__crt_atexit(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint64_t fn = cpu->r[GX_REG_RCX];
    if (fn && g_atexit_count < 256u) {
        g_atexit_fns[g_atexit_count++] = fn;
        cpu->r[GX_REG_RAX] = 0u;
    } else {
        cpu->r[GX_REG_RAX] = UINT64_C(0xFFFFFFFFFFFFFFFF);
    }
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__cexit(gx_gate_cpu *cpu) {
    while (g_atexit_count > 0u) {
        uint64_t fn = g_atexit_fns[--g_atexit_count];
        if (fn && cpu) __gate_call_indirect(cpu, fn);
    }
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll_exit(gx_gate_cpu *cpu) {
    int code = cpu ? (int)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu) : 0;
    iat_api_ms_win_crt_runtime_l1_1_0_dll__cexit(cpu);
#if defined(__SWITCH__)
    diagAbortWithResult(MAKERESULT(Module_Libnx, (u32)(code ? code : 1)));
#else
    _Exit(code);
#endif
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__exit(gx_gate_cpu *cpu) {
    int code = cpu ? (int)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu) : 0;
#if defined(__SWITCH__)
    diagAbortWithResult(MAKERESULT(Module_Libnx, (u32)(code ? code : 1)));
#else
    _Exit(code);
#endif
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__get_narrow_winmain_command_line(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)g_narrow_cmdline;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__initterm(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint64_t *first = (const uint64_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    const uint64_t *last = (const uint64_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    if (!first || !last) return;
#ifdef GX_INITTERM_TRACE
    uint32_t idx = 0u;
#endif
    for (; first < last; first++) {
        if (*first) {
#ifdef GX_INITTERM_TRACE
            fprintf(stderr, "[INITTERM] #%u target=0x%lx\n", idx, (unsigned long)*first);
            fflush(stderr);
            idx++;
#endif
            __gate_call_indirect(cpu, *first);
        }
    }
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__initterm_e(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint64_t *first = (const uint64_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    const uint64_t *last = (const uint64_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    if (!first || !last) { cpu->r[GX_REG_RAX] = 0u; return; }
#ifdef GX_INITTERM_TRACE
    uint32_t idx = 0u;
#endif
    for (; first < last; first++) {
        if (*first) {
#ifdef GX_INITTERM_TRACE
            fprintf(stderr, "[INITTERM_E] #%u target=0x%lx\n", idx, (unsigned long)*first);
            fflush(stderr);
            idx++;
#endif
            __gate_call_indirect(cpu, *first);
            if ((int32_t)(cpu->r[GX_REG_RAX] & 0xFFFFFFFFu) != 0) return;
        }
    }
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__register_thread_local_exe_atexit_callback(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_tls_atexit_cb = cpu->r[GX_REG_RCX];
}

void iat_api_ms_win_crt_conio_l1_1_0_dll__cputs(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const char *s = (const char *)(uintptr_t)cpu->r[GX_REG_RCX];
    if (!s) { cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)-1; return; }
    fputs(s, stderr);
    fflush(stderr);
    cpu->r[GX_REG_RAX] = 0u;
}

static uint64_t g_next_module_handle = UINT64_C(0x70000);

void iat_KERNEL32_dll_LoadLibraryW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *name = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    if (!name) { g_last_error = 126u; cpu->r[GX_REG_RAX] = 0u; return; }
    char buf[128];
    size_t n = 0u;
    while (name[n] && n + 1u < sizeof(buf)) {
        buf[n] = (name[n] < 128u) ? (char)name[n] : '?';
        n++;
    }
    buf[n] = '\0';
    fprintf(stderr, "[LOADLIBRARYW] %s\n", buf);
    fflush(stderr);
    cpu->r[GX_REG_RAX] = g_next_module_handle++;
}

void iat_KERNEL32_dll_FreeLibrary(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_K32GetProcessMemoryInfo(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint8_t *out = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t cb = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    if (!out || cb < 64u) { g_last_error = 24u; cpu->r[GX_REG_RAX] = 0u; return; }
    uint32_t requested = 0u;
    memcpy(&requested, out, 4u);
    uint32_t copy_n = cb < 72u ? cb : 72u;
    uint8_t tmp[72];
    memset(tmp, 0, sizeof(tmp));
    uint32_t struct_cb = requested ? requested : cb;
    memcpy(tmp + 0, &struct_cb, 4u);
    uint32_t faults = 1024u;
    memcpy(tmp + 4, &faults, 4u);
    uint64_t peak_ws = 320u * 1024u * 1024u;
    uint64_t ws = 256u * 1024u * 1024u;
    uint64_t q_peak_paged = 8u * 1024u * 1024u;
    uint64_t q_paged = 4u * 1024u * 1024u;
    uint64_t q_peak_nonpaged = 2u * 1024u * 1024u;
    uint64_t q_nonpaged = 1u * 1024u * 1024u;
    uint64_t pagefile = 128u * 1024u * 1024u;
    uint64_t peak_pagefile = 160u * 1024u * 1024u;
    memcpy(tmp + 8, &peak_ws, 8u);
    memcpy(tmp + 16, &ws, 8u);
    memcpy(tmp + 24, &q_peak_paged, 8u);
    memcpy(tmp + 32, &q_paged, 8u);
    memcpy(tmp + 40, &q_peak_nonpaged, 8u);
    memcpy(tmp + 48, &q_nonpaged, 8u);
    memcpy(tmp + 56, &pagefile, 8u);
    memcpy(tmp + 64, &peak_pagefile, 8u);
    memcpy(out, tmp, copy_n);
    cpu->r[GX_REG_RAX] = 1u;
}

/* --- CRT startup, C++ runtime, and common static-init imports --- */

static int g_crt_app_type = 0;
static int g_crt_fmode = 0;
static int g_crt_commode = 0;
static int g_crt_thread_locale = 0;
static int g_crt_new_mode = 0;
static int g_crt_errno = 0;
static uint64_t g_crt_usermatherr = 0u;
static uint64_t g_next_event_handle = UINT64_C(0x60000);

void iat_api_ms_win_crt_runtime_l1_1_0_dll__set_app_type(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_crt_app_type = (int)(int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__configure_narrow_argv(gx_gate_cpu *cpu) {
    if (!cpu) return;
    (void)cpu->r[GX_REG_RCX];
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__initialize_narrow_environment(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__initialize_onexit_table(gx_gate_cpu *cpu) {
    if (!cpu) return;
    void *table = (void *)(uintptr_t)cpu->r[GX_REG_RCX];
    if (table) memset(table, 0, 24u); /* _onexit_table_t: first/last/end */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__c_exit(gx_gate_cpu *cpu) {
    (void)cpu;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__errno(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)&g_crt_errno;
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__invalid_parameter_noinfo_noreturn(gx_gate_cpu *cpu) {
    (void)cpu;
    abort();
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll__invoke_watson(gx_gate_cpu *cpu) {
    (void)cpu;
    abort();
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll_abort(gx_gate_cpu *cpu) {
    (void)cpu;
    abort();
}

void iat_api_ms_win_crt_runtime_l1_1_0_dll_strerror(gx_gate_cpu *cpu) {
    if (!cpu) return;
    int err = (int)(int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    static _Thread_local char buf[128];
    const char *s = strerror(err);
    if (!s) s = "unknown error";
    size_t n = strlen(s);
    if (n >= sizeof(buf)) n = sizeof(buf) - 1u;
    memcpy(buf, s, n);
    buf[n] = '\0';
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)buf;
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll__set_fmode(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_crt_fmode = (int)(int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll___p__commode(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)&g_crt_commode;
}

void iat_api_ms_win_crt_stdio_l1_1_0_dll_setvbuf(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_api_ms_win_crt_locale_l1_1_0_dll__configthreadlocale(gx_gate_cpu *cpu) {
    if (!cpu) return;
    int prev = g_crt_thread_locale;
    int32_t mode = (int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    if (mode != -1) g_crt_thread_locale = mode;
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)prev;
}

void iat_api_ms_win_crt_math_l1_1_0_dll___setusermatherr(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_crt_usermatherr = cpu->r[GX_REG_RCX];
}

void iat_api_ms_win_crt_heap_l1_1_0_dll__get_heap_handle(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_api_ms_win_crt_heap_l1_1_0_dll__set_new_mode(gx_gate_cpu *cpu) {
    if (!cpu) return;
    int prev = g_crt_new_mode;
    g_crt_new_mode = (int)(int32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)prev;
}

void iat_api_ms_win_crt_heap_l1_1_0_dll_realloc(gx_gate_cpu *cpu) {
    if (!cpu) return;
    void *p = realloc((void *)(uintptr_t)cpu->r[GX_REG_RCX], (size_t)cpu->r[GX_REG_RDX]);
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)p;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_strncat(gx_gate_cpu *cpu) {
    if (!cpu) return;
    char *dst = (char *)(uintptr_t)cpu->r[GX_REG_RCX];
    const char *src = (const char *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (dst && src) strncat(dst, src, n);
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)dst;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_strncpy(gx_gate_cpu *cpu) {
    if (!cpu) return;
    char *dst = (char *)(uintptr_t)cpu->r[GX_REG_RCX];
    const char *src = (const char *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    if (dst && src) strncpy(dst, src, n);
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)dst;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_toupper(gx_gate_cpu *cpu) {
    if (!cpu) return;
    int c = (int)(cpu->r[GX_REG_RCX] & 0xFFu);
    if (c >= 'a' && c <= 'z') c -= ('a' - 'A');
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)c;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_iswalnum(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t c = (uint16_t)(cpu->r[GX_REG_RCX] & 0xFFFFu);
    cpu->r[GX_REG_RAX] = ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                          (c >= 'a' && c <= 'z')) ? 1u : 0u;
}

void iat_api_ms_win_crt_string_l1_1_0_dll_iswxdigit(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint16_t c = (uint16_t)(cpu->r[GX_REG_RCX] & 0xFFFFu);
    cpu->r[GX_REG_RAX] = ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') ||
                          (c >= 'a' && c <= 'f')) ? 1u : 0u;
}

void iat_VCRUNTIME140_dll_memcmp(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const void *a = (const void *)(uintptr_t)cpu->r[GX_REG_RCX];
    const void *b = (const void *)(uintptr_t)cpu->r[GX_REG_RDX];
    size_t n = (size_t)cpu->r[GX_REG_R8];
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)((a && b) ? memcmp(a, b, n) : 0);
}

void iat_VCRUNTIME140_dll_strchr(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const char *s = (const char *)(uintptr_t)cpu->r[GX_REG_RCX];
    int c = (int)(cpu->r[GX_REG_RDX] & 0xFFu);
    cpu->r[GX_REG_RAX] = s ? (uint64_t)(uintptr_t)strchr(s, c) : 0u;
}

void iat_VCRUNTIME140_dll_strstr(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const char *h = (const char *)(uintptr_t)cpu->r[GX_REG_RCX];
    const char *n = (const char *)(uintptr_t)cpu->r[GX_REG_RDX];
    cpu->r[GX_REG_RAX] = (h && n) ? (uint64_t)(uintptr_t)strstr(h, n) : 0u;
}

void iat_VCRUNTIME140_dll_wcsrchr(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *s = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint16_t ch = (uint16_t)(cpu->r[GX_REG_RDX] & 0xFFFFu);
    if (!s) { cpu->r[GX_REG_RAX] = 0u; return; }
    const uint16_t *last = NULL;
    for (;; s++) {
        if (*s == ch) last = s;
        if (*s == 0u) break;
    }
    cpu->r[GX_REG_RAX] = (uint64_t)(uintptr_t)last;
}

void iat_MSVCP140_dll__Mtx_init_in_situ(gx_gate_cpu *cpu) {
    (void)cpu; /* single-threaded static-init host runner */
}

void iat_MSVCP140_dll__Mtx_lock(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 0u;
}

void iat_MSVCP140_dll__Mtx_unlock(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 0u;
}

void iat_MSVCP140_dll__Cnd_init_in_situ(gx_gate_cpu *cpu) {
    (void)cpu;
}

void iat_MSVCP140_dll__Cnd_wait(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 0u;
}

void iat_MSVCP140_dll__Cnd_broadcast(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 0u;
}

void iat_MSVCP140_dll___Throw_C_error_std__YAXH_Z(gx_gate_cpu *cpu) {
    (void)cpu;
    abort();
}

void iat_MSVCP140_dll___Xlength_error_std__YAXPEBD_Z(gx_gate_cpu *cpu) {
    (void)cpu;
    abort();
}

void iat_api_ms_win_crt_convert_l1_1_0_dll_strtol(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const char *s = (const char *)(uintptr_t)cpu->r[GX_REG_RCX];
    char **endp = (char **)(uintptr_t)cpu->r[GX_REG_RDX];
    int base = (int)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    char *end = NULL;
    long long v = s ? strtoll(s, &end, base) : 0;
    if (endp) *endp = end;
    if (v > INT32_MAX) v = INT32_MAX;
    if (v < INT32_MIN) v = INT32_MIN;
    cpu->r[GX_REG_RAX] = (uint64_t)(int64_t)(int32_t)v;
}

void iat_api_ms_win_crt_convert_l1_1_0_dll__wtoi64(gx_gate_cpu *cpu) {
    if (!cpu) return;
    char buf[256];
    gx_utf16_to_ascii((const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX], buf, sizeof(buf));
    int64_t v = (int64_t)strtoll(buf, NULL, 10);
    cpu->r[GX_REG_RAX] = (uint64_t)v;
}

void iat_api_ms_win_crt_convert_l1_1_0_dll__wcstoui64(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *src = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint16_t **endp = (uint16_t **)(uintptr_t)cpu->r[GX_REG_RDX];
    int base = (int)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    char buf[256];
    size_t n = gx_utf16_to_ascii(src, buf, sizeof(buf));
    char *end = NULL;
    unsigned long long v = 0u;
    if (n > 0u) v = strtoull(buf, &end, base);
    if (endp) *endp = (uint16_t *)(src ? src + (end ? (size_t)(end - buf) : 0u) : NULL);
    cpu->r[GX_REG_RAX] = (uint64_t)v;
}

void iat_api_ms_win_crt_convert_l1_1_0_dll_wcstoul(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *src = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint16_t **endp = (uint16_t **)(uintptr_t)cpu->r[GX_REG_RDX];
    int base = (int)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    char buf[256];
    size_t n = gx_utf16_to_ascii(src, buf, sizeof(buf));
    char *end = NULL;
    unsigned long long v = 0u;
    if (n > 0u) v = strtoull(buf, &end, base);
    if (endp) *endp = (uint16_t *)(src ? src + (end ? (size_t)(end - buf) : 0u) : NULL);
    cpu->r[GX_REG_RAX] = (uint64_t)(uint32_t)v;
}

void iat_api_ms_win_crt_math_l1_1_0_dll__finite(gx_gate_cpu *cpu) {
    if (!cpu) return;
    double x = 0.0;
    uint64_t bits = cpu->xmm[0][0];
    memcpy(&x, &bits, sizeof(x));
    cpu->r[GX_REG_RAX] = isfinite(x) ? 1u : 0u;
}

void iat_api_ms_win_crt_math_l1_1_0_dll__isnan(gx_gate_cpu *cpu) {
    if (!cpu) return;
    double x = 0.0;
    uint64_t bits = cpu->xmm[0][0];
    memcpy(&x, &bits, sizeof(x));
    cpu->r[GX_REG_RAX] = isnan(x) ? 1u : 0u;
}

void iat_api_ms_win_crt_math_l1_1_0_dll_ldexp(gx_gate_cpu *cpu) {
    if (!cpu) return;
    double x = 0.0;
    uint64_t bits = cpu->xmm[0][0];
    memcpy(&x, &bits, sizeof(x));
    int exp = (int)(int32_t)(cpu->r[GX_REG_RDX] & 0xFFFFFFFFu);
    double r = ldexp(x, exp);
    memcpy(&bits, &r, sizeof(bits));
    cpu->xmm[0][0] = bits;
}

void iat_api_ms_win_crt_math_l1_1_0_dll_logbf(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t bits = (uint32_t)cpu->xmm[0][0];
    float x = 0.0f;
    memcpy(&x, &bits, sizeof(x));
    float r = logbf(x);
    memcpy(&bits, &r, sizeof(bits));
    cpu->xmm[0][0] = (uint64_t)bits;
}

void iat_api_ms_win_crt_math_l1_1_0_dll_logf(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t bits = (uint32_t)cpu->xmm[0][0];
    float x = 0.0f;
    memcpy(&x, &bits, sizeof(x));
    float r = logf(x);
    memcpy(&bits, &r, sizeof(bits));
    cpu->xmm[0][0] = (uint64_t)bits;
}

void iat_bcrypt_dll_BCryptGenRandom(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint8_t *buf = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t cb = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    if (buf && cb) {
        for (uint32_t i = 0; i < cb; i++) buf[i] = (uint8_t)(rand() & 0xFF);
    }
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_CloseHandle(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_CreateEventW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = g_next_event_handle++;
}

void iat_KERNEL32_dll_CreateMemoryResourceNotification(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = g_next_event_handle++;
}

void iat_KERNEL32_dll_QueryMemoryResourceNotification(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t *out = (uint32_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    if (out) *out = 0u;
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_LocalFree(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_GetSystemTime(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    struct timespec ts;
    memset(&ts, 0, sizeof(ts));
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv;
    memset(&tmv, 0, sizeof(tmv));
    gmtime_r(&ts.tv_sec, &tmv);
    uint16_t st[8];
    st[0] = (uint16_t)(tmv.tm_year + 1900);
    st[1] = (uint16_t)(tmv.tm_mon + 1);
    st[2] = (uint16_t)tmv.tm_wday;
    st[3] = (uint16_t)tmv.tm_mday;
    st[4] = (uint16_t)tmv.tm_hour;
    st[5] = (uint16_t)tmv.tm_min;
    st[6] = (uint16_t)tmv.tm_sec;
    st[7] = (uint16_t)(ts.tv_nsec / 1000000L);
    memcpy((void *)(uintptr_t)cpu->r[GX_REG_RCX], st, sizeof(st));
}

void iat_KERNEL32_dll_GetVersion(gx_gate_cpu *cpu) {
    if (!cpu) return;
    cpu->r[GX_REG_RAX] = UINT64_C(0x4A61000A); /* Windows 10.0 build 19041 */
}

void iat_KERNEL32_dll_GetVersionExW(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) return;
    uint8_t *p = (uint8_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint32_t size = 0u;
    memcpy(&size, p, 4u);
    if (size > 284u) size = 284u;
    memset(p, 0, size);
    uint32_t vals[5] = { 10u, 0u, 19041u, 2u, 0u };
    size_t n = size >= 20u ? 20u : size;
    if (n > 4u) memcpy(p + 4u, vals, n - 4u);
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetNativeSystemInfo(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_GetSystemInfo(cpu);
}

void iat_KERNEL32_dll_HeapSetInformation(gx_gate_cpu *cpu) {
    if (cpu) cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_InitializeSListHead(gx_gate_cpu *cpu) {
    if (cpu && cpu->r[GX_REG_RCX]) memset((void *)(uintptr_t)cpu->r[GX_REG_RCX], 0, 16u);
}

void iat_KERNEL32_dll_TryEnterCriticalSection(gx_gate_cpu *cpu) {
    if (!cpu || !cpu->r[GX_REG_RCX]) { if (cpu) cpu->r[GX_REG_RAX] = 0u; return; }
    gx_srw_slot *s = srw_get_or_init(cpu->r[GX_REG_RCX], true);
    if (!s) { cpu->r[GX_REG_RAX] = 0u; return; }
#if defined(__SWITCH__)
    cpu->r[GX_REG_RAX] = 1u;
#else
    cpu->r[GX_REG_RAX] = (pthread_mutex_trylock(&s->mtx) == 0) ? 1u : 0u;
#endif
}

void iat_KERNEL32_dll_FlsAlloc(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_TlsAlloc(cpu);
}

void iat_KERNEL32_dll_FlsSetValue(gx_gate_cpu *cpu) {
    iat_KERNEL32_dll_TlsSetValue(cpu);
}

void iat_KERNEL32_dll_GetEnvironmentVariableA(gx_gate_cpu *cpu) {
    if (!cpu) return;
    g_last_error = 203u; /* ERROR_ENVVAR_NOT_FOUND */
    cpu->r[GX_REG_RAX] = 0u;
}

void iat_KERNEL32_dll_SetThreadErrorMode(gx_gate_cpu *cpu) {
    if (!cpu) return;
    uint32_t prev = g_error_mode;
    g_error_mode = (uint32_t)(cpu->r[GX_REG_RCX] & 0xFFFFFFFFu);
    if (cpu->r[GX_REG_RDX]) *(uint32_t *)(uintptr_t)cpu->r[GX_REG_RDX] = prev;
    cpu->r[GX_REG_RAX] = 1u;
}

void iat_KERNEL32_dll_GetLongPathNameW(gx_gate_cpu *cpu) {
    if (!cpu) return;
    const uint16_t *src = (const uint16_t *)(uintptr_t)cpu->r[GX_REG_RCX];
    uint16_t *dst = (uint16_t *)(uintptr_t)cpu->r[GX_REG_RDX];
    uint32_t cap = (uint32_t)(cpu->r[GX_REG_R8] & 0xFFFFFFFFu);
    size_t len = 0u;
    if (src) while (src[len]) len++;
    if (!dst || cap <= len) { cpu->r[GX_REG_RAX] = (uint64_t)(len + 1u); return; }
    if (src) memcpy(dst, src, (len + 1u) * sizeof(uint16_t));
    else dst[0] = 0;
    cpu->r[GX_REG_RAX] = (uint64_t)len;
}

void iat_KERNEL32_dll_MultiByteToWideChar(gx_gate_cpu *cpu) {
    if (!cpu) return;
    /* (CodePage=RCX, dwFlags=RDX, src=R8, cbSrc=R9, dst=[rsp+0x28], cchDst=[rsp+0x30]) */
    const char *src = (const char *)(uintptr_t)cpu->r[GX_REG_R8];
    int32_t srclen = (int32_t)(cpu->r[GX_REG_R9] & 0xFFFFFFFFu);
    uint64_t sp = cpu->r[GX_REG_RSP];
    uint16_t *dst = sp ? (uint16_t *)(uintptr_t)*(const uint64_t *)(uintptr_t)(sp + 0x28u) : NULL;
    int32_t dstlen = sp ? (int32_t)(*(const uint64_t *)(uintptr_t)(sp + 0x30u) & 0xFFFFFFFFu) : 0;
    if (!src) { cpu->r[GX_REG_RAX] = 0u; return; }
    size_t n = (srclen < 0) ? strlen(src) + 1u : (size_t)srclen;
    if (!dst || dstlen <= 0) { cpu->r[GX_REG_RAX] = (uint64_t)n; return; }
    if ((size_t)dstlen < n) n = (size_t)dstlen;
    for (size_t i = 0; i < n; i++) dst[i] = (uint16_t)(uint8_t)src[i];
    cpu->r[GX_REG_RAX] = (uint64_t)n;
}

