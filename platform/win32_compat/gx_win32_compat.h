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

typedef void (*gx_gate_fn)(gx_gate_cpu *cpu);

/* Runtime configuration & dispatch registration. */
void     gx_win32_set_image_base(uint64_t base);
void     gx_win32_set_cmdline_utf16(const uint16_t *cmdline);
bool     gx_win32_register_dispatch(uint64_t guest_addr, gx_gate_fn fn);
void     gx_win32_reset_dispatch(void);
bool     gx_win32_quit_requested(int *out_code);

/* Lifter runtime helpers. */
void     __gate_call_indirect(gx_gate_cpu *cpu, uint64_t target);
void     __gate_cpuid(gx_gate_cpu *cpu);
void     __gate_xgetbv(gx_gate_cpu *cpu);
uint64_t __gate_teb_base(void);
void     gx_win32_set_tls_template(const void *raw, uint32_t raw_size, uint32_t total_size);

/* Real platform primitives (libnx on Switch, POSIX on host). */
uint64_t gx_win32_filetime_utc_100ns(void);
uint32_t gx_win32_current_thread_id(void);
uint32_t gx_win32_current_process_id(void);
int64_t  gx_win32_qpc_counter(void);
int64_t  gx_win32_qpc_frequency(void);
void     gx_win32_sleep_ms(uint32_t ms);

/* Win64 IAT thunks operating on gx_gate_cpu (Microsoft x64 ABI). */
void iat_KERNEL32_dll_GetSystemTimeAsFileTime(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentThreadId(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentProcessId(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentProcess(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_QueryPerformanceCounter(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_QueryPerformanceFrequency(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_Sleep(gx_gate_cpu *cpu);

void iat_KERNEL32_dll_InitializeSRWLock(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_AcquireSRWLockExclusive(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_ReleaseSRWLockExclusive(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SleepConditionVariableSRW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_WakeAllConditionVariable(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_InitializeCriticalSection(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_EnterCriticalSection(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_LeaveCriticalSection(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SetCriticalSectionSpinCount(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_DeleteCriticalSection(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_TlsGetValue(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_TlsSetValue(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_TlsAlloc(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_TlsFree(gx_gate_cpu *cpu);

void iat_KERNEL32_dll_CreateMutexW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_ReleaseMutex(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentThread(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetLastError(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetLocalTime(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetCurrentDirectoryW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SetCurrentDirectoryW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetModuleFileNameW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetModuleHandleExW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetConsoleWindow(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SetConsoleCtrlHandler(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SetThreadAffinityMask(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_FindResourceW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_LoadResource(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_LockResource(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SizeofResource(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetComputerNameW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetFileType(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetStdHandle(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetLogicalProcessorInformationEx(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetNumaNodeProcessorMaskEx(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetNumaProcessorNodeEx(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetProcAddress(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetSystemInfo(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetThreadIdealProcessorEx(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GlobalMemoryStatusEx(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_IsProcessInJob(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_QueryInformationJobObject(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_VerSetConditionMask(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_VerifyVersionInfoW(gx_gate_cpu *cpu);

void iat_KERNEL32_dll_GetCommandLineW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetModuleHandleW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetStartupInfoW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_IsDebuggerPresent(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_IsProcessorFeaturePresent(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SetErrorMode(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SetUnhandledExceptionFilter(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_UnhandledExceptionFilter(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_TerminateProcess(gx_gate_cpu *cpu);

void iat_KERNEL32_dll_RtlCaptureContext(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_RtlLookupFunctionEntry(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_RtlVirtualUnwind(gx_gate_cpu *cpu);

void iat_ADVAPI32_dll_GetUserNameW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_AcquireSRWLockShared(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_FormatMessageW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_OutputDebugStringW(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_ReleaseSRWLockShared(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_SwitchToThread(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_VirtualAlloc(gx_gate_cpu *cpu);
void iat_KERNEL32_dll_GetEnvironmentVariableW(gx_gate_cpu *cpu);
void iat_OLEAUT32_dll__2(gx_gate_cpu *cpu);
void iat_OLEAUT32_dll__6(gx_gate_cpu *cpu);
void iat_OLEAUT32_dll__200(gx_gate_cpu *cpu);
void iat_SHELL32_dll_CommandLineToArgvW(gx_gate_cpu *cpu);
void iat_SHELL32_dll_SHGetKnownFolderPath(gx_gate_cpu *cpu);
void iat_USER32_dll_EnumDisplayDevicesW(gx_gate_cpu *cpu);
void iat_USER32_dll_GetSystemMetrics(gx_gate_cpu *cpu);
void iat_USER32_dll_PostQuitMessage(gx_gate_cpu *cpu);
void iat_USER32_dll_SystemParametersInfoW(gx_gate_cpu *cpu);
void iat_VCRUNTIME140_dll__set_purecall_handler(gx_gate_cpu *cpu);
void iat_VCRUNTIME140_dll_memcpy(gx_gate_cpu *cpu);
void iat_VCRUNTIME140_dll_memmove(gx_gate_cpu *cpu);
void iat_VCRUNTIME140_dll_memset(gx_gate_cpu *cpu);
void iat_VCRUNTIME140_dll_wcschr(gx_gate_cpu *cpu);
void iat_VCRUNTIME140_dll_wcsstr(gx_gate_cpu *cpu);
void iat_WINMM_dll_timeBeginPeriod(gx_gate_cpu *cpu);
void iat_api_ms_win_core_synch_l1_2_0_dll_WaitOnAddress(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_convert_l1_1_0_dll__wtof(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_convert_l1_1_0_dll__wtoi(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_convert_l1_1_0_dll_wcstod(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_heap_l1_1_0_dll__aligned_free(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_heap_l1_1_0_dll__aligned_malloc(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_heap_l1_1_0_dll_malloc(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_heap_l1_1_0_dll_free(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__cexit(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__crt_atexit(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__exit(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__get_narrow_winmain_command_line(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__initterm(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__initterm_e(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__register_onexit_function(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__register_thread_local_exe_atexit_callback(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll__set_invalid_parameter_handler(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_runtime_l1_1_0_dll_exit(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_stdio_l1_1_0_dll___acrt_iob_func(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_stdio_l1_1_0_dll___stdio_common_vswprintf(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_stdio_l1_1_0_dll__fileno(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_stdio_l1_1_0_dll__setmode(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_string_l1_1_0_dll_iswalpha(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_string_l1_1_0_dll_iswdigit(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_string_l1_1_0_dll_iswspace(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_string_l1_1_0_dll_wcsncmp(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_string_l1_1_0_dll_wcsncpy(gx_gate_cpu *cpu);
void iat_api_ms_win_crt_utility_l1_1_0_dll_srand(gx_gate_cpu *cpu);
void iat_ole32_dll_CoCreateInstance(gx_gate_cpu *cpu);
void iat_ole32_dll_CoInitializeEx(gx_gate_cpu *cpu);
void iat_ole32_dll_CoInitializeSecurity(gx_gate_cpu *cpu);
void iat_ole32_dll_CoTaskMemFree(gx_gate_cpu *cpu);
void iat_ole32_dll_CoUninitialize(gx_gate_cpu *cpu);

#ifdef __cplusplus
}
#endif

#endif /* GX_WIN32_COMPAT_H */
