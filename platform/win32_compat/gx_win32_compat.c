#include "gx_win32_compat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__SWITCH__)
#include <switch.h>
#else
#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#endif

/* Seconds between Windows FILETIME epoch (1601-01-01) and Unix epoch (1970-01-01). */
#define GX_WIN32_EPOCH_DIFF_SEC UINT64_C(11644473600)
#define GX_100NS_PER_SEC        UINT64_C(10000000)
#define GX_DISPATCH_CAP         256u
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
