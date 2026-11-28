/*
 * WinShengAgent.c - Minimal native Windows 11 ARM64 SYSTEM Service (WinShengAgent).
 * Starts at early boot (BEFORE user login / Please wait), immediately reports
 * SERVICE_RUNNING to SCM so it NEVER blocks Windows startup, then runs
 * C:\WinSheng\WinShengAutoCycle.cmd on a worker thread.
 */
#include <stdint.h>

typedef uint16_t WCHAR;
typedef uint32_t DWORD, BOOL;
typedef void *HANDLE, *LPVOID, *SERVICE_STATUS_HANDLE;
typedef const WCHAR *LPCWSTR;
typedef WCHAR *LPWSTR;

#define SERVICE_WIN32_OWN_PROCESS   0x00000010U
#define SERVICE_STOPPED             0x00000001U
#define SERVICE_RUNNING             0x00000004U
#define SERVICE_CONTROL_STOP        0x00000001U
#define SERVICE_CONTROL_SHUTDOWN    0x00000005U
#define SERVICE_ACCEPT_STOP         0x00000001U
#define SERVICE_ACCEPT_SHUTDOWN     0x00000004U
#define CREATE_NO_WINDOW            0x08000000U
#define INFINITE                    0xFFFFFFFFU

typedef struct _SERVICE_STATUS {
    DWORD dwServiceType;
    DWORD dwCurrentState;
    DWORD dwControlsAccepted;
    DWORD dwWin32ExitCode;
    DWORD dwServiceSpecificExitCode;
    DWORD dwCheckPoint;
    DWORD dwWaitHint;
} SERVICE_STATUS;

typedef void (*LPSERVICE_MAIN_FUNCTIONW)(DWORD, LPWSTR *);
typedef void (*LPHANDLER_FUNCTION)(DWORD);

typedef struct _SERVICE_TABLE_ENTRYW {
    LPWSTR lpServiceName;
    LPSERVICE_MAIN_FUNCTIONW lpServiceProc;
} SERVICE_TABLE_ENTRYW;

typedef struct _STARTUPINFOW {
    DWORD  cb;
    LPWSTR lpReserved;
    LPWSTR lpDesktop;
    LPWSTR lpTitle;
    DWORD  dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    uint16_t wShowWindow, cbReserved2;
    uint8_t *lpReserved2;
    HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFOW;

typedef struct _PROCESS_INFORMATION {
    HANDLE hProcess;
    HANDLE hThread;
    DWORD  dwProcessId;
    DWORD  dwThreadId;
} PROCESS_INFORMATION;

__declspec(dllimport) BOOL StartServiceCtrlDispatcherW(const SERVICE_TABLE_ENTRYW *table);
__declspec(dllimport) SERVICE_STATUS_HANDLE RegisterServiceCtrlHandlerW(LPCWSTR name, LPHANDLER_FUNCTION handler);
__declspec(dllimport) BOOL SetServiceStatus(SERVICE_STATUS_HANDLE h, SERVICE_STATUS *st);
__declspec(dllimport) BOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, LPVOID pa, LPVOID ta, BOOL inh,
                                          DWORD flags, LPVOID env, LPCWSTR cwd, STARTUPINFOW *si, PROCESS_INFORMATION *pi);
__declspec(dllimport) DWORD WaitForSingleObject(HANDLE h, DWORD ms);
__declspec(dllimport) BOOL CloseHandle(HANDLE h);
__declspec(dllimport) HANDLE CreateEventW(LPVOID sa, BOOL manual, BOOL init, LPCWSTR name);
__declspec(dllimport) BOOL SetEvent(HANDLE h);
__declspec(dllimport) HANDLE CreateFileW(LPCWSTR fn, DWORD acc, DWORD share, LPVOID sa, DWORD disp, DWORD flags, HANDLE tmpl);
__declspec(dllimport) BOOL WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, LPVOID ov);
__declspec(dllimport) BOOL GetExitCodeProcess(HANDLE h, DWORD *code);
__declspec(dllimport) DWORD SetThreadExecutionState(DWORD flags);
__declspec(dllimport) DWORD GetLastError(void);
__declspec(dllimport) void ExitProcess(uint32_t code);

static void agent_mark(const char *msg) {
    /* FILE_APPEND_DATA (0x00000004), FILE_SHARE_READ|WRITE (3), OPEN_ALWAYS (4), WRITE_THROUGH|NORMAL */
    HANDLE hf = CreateFileW(L"C:\\Users\\Public\\winsheng_agent.log", 0x00000004U, 3U, 0, 4U, 0x80000080U, 0);
    if (hf && hf != (HANDLE)(uintptr_t)-1) {
        DWORD n = 0, w = 0;
        while (msg[n]) n++;
        WriteFile(hf, msg, n, &w, 0);
        CloseHandle(hf);
    }
}

static void agent_mark_u32(const char *prefix, uint32_t val) {
    char buf[96];
    int p = 0;
    while (prefix[p] && p < 70) { buf[p] = prefix[p]; p++; }
    static const char hex[] = "0123456789ABCDEF";
    buf[p++] = '0'; buf[p++] = 'x';
    for (int i = 7; i >= 0; i--) buf[p++] = hex[(val >> (i * 4)) & 0xF];
    buf[p++] = '\r'; buf[p++] = '\n'; buf[p] = 0;
    agent_mark(buf);
}

static SERVICE_STATUS_HANDLE g_Ssh = 0;
static SERVICE_STATUS g_St;
static HANDLE g_StopEvt = 0;

static void ServiceCtrlHandler(DWORD ctrl) {
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        g_St.dwCurrentState = SERVICE_STOPPED;
        if (g_Ssh) SetServiceStatus(g_Ssh, &g_St);
        if (g_StopEvt) SetEvent(g_StopEvt);
    }
}

static void run_child(WCHAR *cmdline, DWORD timeout_ms, const char *label) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    for (unsigned i = 0; i < sizeof(si); i++) ((uint8_t *)&si)[i] = 0;
    for (unsigned i = 0; i < sizeof(pi); i++) ((uint8_t *)&pi)[i] = 0;
    si.cb = sizeof(si);
    if (CreateProcessW(0, cmdline, 0, 0, 0, CREATE_NO_WINDOW, 0, L"C:\\WinSheng", &si, &pi)) {
        DWORD wr = WaitForSingleObject(pi.hProcess, timeout_ms);
        DWORD ec = 0xFFFFFFFFU;
        GetExitCodeProcess(pi.hProcess, &ec);
        agent_mark(label);
        agent_mark_u32("  wait=", wr);
        agent_mark_u32("  exit=", ec);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        agent_mark(label);
        agent_mark_u32("  CreateProcessW FAILED gle=", GetLastError());
    }
}

static void ServiceMain(DWORD argc, LPWSTR *argv) {
    (void)argc; (void)argv;
    agent_mark("ServiceMain: entered\r\n");
    static WCHAR svc_name[] = L"WinShengAgent";
    g_Ssh = RegisterServiceCtrlHandlerW(svc_name, ServiceCtrlHandler);
    if (!g_Ssh) {
        agent_mark_u32("ServiceMain: RegisterServiceCtrlHandlerW FAILED gle=", GetLastError());
        return;
    }

    g_St.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_St.dwCurrentState = SERVICE_RUNNING;
    g_St.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    g_St.dwWin32ExitCode = 0;
    g_St.dwServiceSpecificExitCode = 0;
    g_St.dwCheckPoint = 0;
    g_St.dwWaitHint = 0;
    SetServiceStatus(g_Ssh, &g_St);

    /* Keep system and display awake while running verification (prevent 60s Lock Screen S0ix) */
    SetThreadExecutionState(0x80000003U);
    agent_mark("ServiceMain: RUNNING (awake lock held)\r\n");

    g_StopEvt = CreateEventW(0, 1, 0, 0);

    /* 1. Fast native C GPU + UMD + Battery verifier (< 2s, zero PowerShell overhead) */
    WCHAR gpu_cmd[] = L"C:\\WinSheng\\WinShengGpuVerify.exe";
    run_child(gpu_cmd, 25000U, "Child: WinShengGpuVerify.exe\r\n");

    /* 2. Full AutoCycle (PnP + Battery WMI + Sensors/ALS + S0ix + optional reboot) */
    WCHAR cmdline[] = L"C:\\Windows\\System32\\cmd.exe /c C:\\WinSheng\\WinShengAutoCycle.cmd";
    run_child(cmdline, 150000U, "Child: WinShengAutoCycle.cmd\r\n");

    if (g_StopEvt) {
        WaitForSingleObject(g_StopEvt, 3000U);
        CloseHandle(g_StopEvt);
    }
    g_St.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_Ssh, &g_St);
}

void mainCRTStartup(void) {
    agent_mark("mainCRTStartup: WinShengAgent v2 entered\r\n");
    static WCHAR svc_name[] = L"WinShengAgent";
    SERVICE_TABLE_ENTRYW table[2] = {
        { svc_name, ServiceMain },
        { 0, 0 }
    };
    if (!StartServiceCtrlDispatcherW(table)) {
        agent_mark_u32("mainCRTStartup: StartServiceCtrlDispatcherW FAILED gle=", GetLastError());
    }
    ExitProcess(0);
}
