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
__declspec(dllimport) void ExitProcess(uint32_t code);

static void agent_mark(const char *msg) {
    HANDLE hf = CreateFileW(L"C:\\Users\\Public\\winsheng_agent.log", 0x40000000U, 3U, 0, 4U, 0x80000080U, 0);
    if (hf && hf != (HANDLE)(uintptr_t)-1) {
        DWORD n = 0, w = 0;
        while (msg[n]) n++;
        WriteFile(hf, msg, n, &w, 0);
        CloseHandle(hf);
    }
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

static void ServiceMain(DWORD argc, LPWSTR *argv) {
    (void)argc; (void)argv;
    static WCHAR svc_name[] = L"WinShengAgent";
    g_Ssh = RegisterServiceCtrlHandlerW(svc_name, ServiceCtrlHandler);
    if (!g_Ssh) return;

    g_St.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_St.dwCurrentState = SERVICE_RUNNING;
    g_St.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    g_St.dwWin32ExitCode = 0;
    g_St.dwServiceSpecificExitCode = 0;
    g_St.dwCheckPoint = 0;
    g_St.dwWaitHint = 0;
    SetServiceStatus(g_Ssh, &g_St);
    agent_mark("ServiceMain: RUNNING -> launching WinShengAutoCycle.cmd\r\n");

    g_StopEvt = CreateEventW(0, 1, 0, 0);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    for (unsigned i = 0; i < sizeof(si); i++) ((uint8_t *)&si)[i] = 0;
    for (unsigned i = 0; i < sizeof(pi); i++) ((uint8_t *)&pi)[i] = 0;
    si.cb = sizeof(si);

    WCHAR cmdline[] = L"C:\\Windows\\System32\\cmd.exe /c C:\\WinSheng\\WinShengAutoCycle.cmd";
    if (CreateProcessW(0, cmdline, 0, 0, 0, CREATE_NO_WINDOW, 0, L"C:\\WinSheng", &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 150000U);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        agent_mark("ServiceMain: CreateProcessW FAILED\r\n");
    }

    if (g_StopEvt) {
        WaitForSingleObject(g_StopEvt, 5000U);
        CloseHandle(g_StopEvt);
    }
    g_St.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_Ssh, &g_St);
}

void mainCRTStartup(void) {
    static WCHAR svc_name[] = L"WinShengAgent";
    SERVICE_TABLE_ENTRYW table[2] = {
        { svc_name, ServiceMain },
        { 0, 0 }
    };
    StartServiceCtrlDispatcherW(table);
    ExitProcess(0);
}
