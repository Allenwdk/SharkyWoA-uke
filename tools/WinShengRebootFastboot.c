/*
 * WinShengRebootFastboot.c - Native ARM64 PE tool for Windows 11 on Xiaomi Pad 6S Pro (sheng).
 *
 * Locates the GPT partition named "misc" across \\.\PhysicalDrive0..7 (4096-byte UFS sectors),
 * writes the standard Android/Qualcomm ABL one-shot BCB string "bootonce-bootloader" at LBA 0
 * of "misc" with FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, and flushes.
 *
 * Never touches PMIC SDAM. Qualcomm ABL reads and automatically clears "bootonce-bootloader"
 * on the next reboot, landing cleanly in Fastboot without bootloop risk.
 */
#include <stdint.h>

typedef void *HANDLE;
typedef uint32_t DWORD;
typedef int BOOL;
typedef uint16_t WCHAR;
typedef int64_t LARGE_INTEGER;

#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define GENERIC_READ  0x80000000U
#define GENERIC_WRITE 0x40000000U
#define FILE_SHARE_READ  0x00000001U
#define FILE_SHARE_WRITE 0x00000002U
#define OPEN_EXISTING 3U
#define FILE_FLAG_WRITE_THROUGH 0x80000000U
#define FILE_FLAG_NO_BUFFERING  0x20000000U
#define FILE_BEGIN 0U
#define STD_OUTPUT_HANDLE ((DWORD)-11)

__declspec(dllimport) HANDLE __stdcall CreateFileW(
    const WCHAR *lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
    void *lpSecurityAttributes, DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
__declspec(dllimport) BOOL __stdcall ReadFile(
    HANDLE hFile, void *lpBuffer, DWORD nNumberOfBytesToRead,
    DWORD *lpNumberOfBytesRead, void *lpOverlapped);
__declspec(dllimport) BOOL __stdcall WriteFile(
    HANDLE hFile, const void *lpBuffer, DWORD nNumberOfBytesToWrite,
    DWORD *lpNumberOfBytesWritten, void *lpOverlapped);
__declspec(dllimport) BOOL __stdcall SetFilePointerEx(
    HANDLE hFile, LARGE_INTEGER liDistanceToMove,
    LARGE_INTEGER *lpNewFilePointer, DWORD dwMoveMethod);
__declspec(dllimport) BOOL __stdcall FlushFileBuffers(HANDLE hFile);
__declspec(dllimport) BOOL __stdcall CloseHandle(HANDLE hObject);
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) DWORD __stdcall GetLastError(void);
__declspec(dllimport) void __stdcall ExitProcess(DWORD uExitCode);
__declspec(dllimport) const WCHAR * __stdcall GetCommandLineW(void);
__declspec(dllimport) HANDLE __stdcall GetModuleHandleW(const WCHAR *lpModuleName);
__declspec(dllimport) void * __stdcall GetProcAddress(HANDLE hModule, const char *lpProcName);
__declspec(dllimport) void __stdcall Sleep(DWORD dwMilliseconds);

typedef int32_t NTSTATUS;
typedef NTSTATUS (__stdcall *PFN_RtlAdjustPrivilege)(uint32_t Privilege, uint8_t Enable, uint8_t CurrentThread, uint8_t *Enabled);
typedef NTSTATUS (__stdcall *PFN_NtShutdownSystem)(uint32_t Action);

static HANDLE g_stdout = INVALID_HANDLE_VALUE;

static void print_str(const char *s) {
    DWORD len = 0;
    while (s[len]) len++;
    if (g_stdout != INVALID_HANDLE_VALUE && len) {
        DWORD w = 0;
        WriteFile(g_stdout, s, len, &w, (void *)0);
    }
}

static void print_u64(uint64_t v) {
    char tmp[32];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    else while (v > 0) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    char out[32];
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = 0;
    print_str(out);
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static int is_misc_name(const uint8_t *utf16_name) {
    static const uint16_t want[5] = { 'm', 'i', 's', 'c', 0 };
    for (int i = 0; i < 5; i++) {
        uint16_t c = (uint16_t)utf16_name[i * 2] | ((uint16_t)utf16_name[i * 2 + 1] << 8);
        if (c != want[i]) return 0;
    }
    return 1;
}

__declspec(align(4096)) static uint8_t g_gpt_buf[6 * 4096];
__declspec(align(4096)) static uint8_t g_bcb_sec[4096];

static int write_misc_bcb_on_drive(uint32_t idx) {
    WCHAR path[32];
    const char *prefix = "\\\\.\\PhysicalDrive";
    int pos = 0;
    while (prefix[pos]) { path[pos] = (WCHAR)prefix[pos]; pos++; }
    path[pos++] = (WCHAR)('0' + idx);
    path[pos] = 0;

    HANDLE h = CreateFileW(
        path, GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        (void *)0, OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH,
        (void *)0);
    if (h == INVALID_HANDLE_VALUE) return 0;

    DWORD got = 0;
    if (!ReadFile(h, g_gpt_buf, sizeof(g_gpt_buf), &got, (void *)0) || got < sizeof(g_gpt_buf)) {
        CloseHandle(h);
        return 0;
    }

    const uint8_t *hdr = g_gpt_buf + 4096;
    if (hdr[0] != 'E' || hdr[1] != 'F' || hdr[2] != 'I' || hdr[3] != ' ' ||
        hdr[4] != 'P' || hdr[5] != 'A' || hdr[6] != 'R' || hdr[7] != 'T') {
        CloseHandle(h);
        return 0;
    }

    uint32_t npe  = rd32(hdr + 80);
    uint32_t pesz = rd32(hdr + 84);
    if (pesz != 128 || npe == 0 || npe > 128) {
        CloseHandle(h);
        return 0;
    }

    const uint8_t *ents = g_gpt_buf + 2 * 4096;
    for (uint32_t i = 0; i < npe; i++) {
        const uint8_t *e = ents + (uint64_t)i * 128;
        uint64_t first_lba = rd64(e + 32);
        uint64_t last_lba  = rd64(e + 40);
        if (first_lba == 0 || last_lba < first_lba) continue;
        if (!is_misc_name(e + 56)) continue;

        /* Found "misc" partition! Write one-shot "bootonce-bootloader" BCB */
        for (uint32_t b = 0; b < sizeof(g_bcb_sec); b++) g_bcb_sec[b] = 0;
        const char *cmd = "bootonce-bootloader";
        for (uint32_t b = 0; cmd[b]; b++) g_bcb_sec[b] = (uint8_t)cmd[b];

        LARGE_INTEGER off = (LARGE_INTEGER)(first_lba * 4096ULL);
        DWORD written = 0;
        if (SetFilePointerEx(h, off, (void *)0, FILE_BEGIN) &&
            WriteFile(h, g_bcb_sec, 4096, &written, (void *)0) && written == 4096) {
            FlushFileBuffers(h);
            print_str("[OK] Wrote bootonce-bootloader to misc on PhysicalDrive");
            print_u64(idx);
            print_str(" LBA=");
            print_u64(first_lba);
            print_str("\r\n");
            CloseHandle(h);
            return 1;
        } else {
            print_str("[ERR] WriteFile failed on PhysicalDrive");
            print_u64(idx);
            print_str(" err=");
            print_u64(GetLastError());
            print_str("\r\n");
            CloseHandle(h);
            return -1;
        }
    }

    CloseHandle(h);
    return 0;
}

static int has_reboot_flag(const WCHAR *cmd) {
    if (!cmd) return 0;
    for (int i = 0; cmd[i]; i++) {
        if (cmd[i] == '-' && cmd[i + 1] == '-' && cmd[i + 2] == 'r' &&
            cmd[i + 3] == 'e' && cmd[i + 4] == 'b' && cmd[i + 5] == 'o' &&
            cmd[i + 6] == 'o' && cmd[i + 7] == 't') {
            return 1;
        }
        if ((i == 0 || cmd[i - 1] == ' ' || cmd[i - 1] == '\t') &&
            cmd[i] == '-' && cmd[i + 1] == 'r' &&
            (cmd[i + 2] == 0 || cmd[i + 2] == ' ' || cmd[i + 2] == '\t')) {
            return 1;
        }
    }
    return 0;
}

static void flush_c_volume(void) {
    static const WCHAR cvol[] = { '\\', '\\', '.', '\\', 'C', ':', 0 };
    HANDLE hc = CreateFileW(cvol, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            (void *)0, OPEN_EXISTING, 0U, (void *)0);
    if (hc != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(hc);
        CloseHandle(hc);
    }
}

static void trigger_kernel_reboot(void) {
    static const WCHAR ntdll_name[] = { 'n', 't', 'd', 'l', 'l', '.', 'd', 'l', 'l', 0 };
    flush_c_volume();
    HANDLE hNt = GetModuleHandleW(ntdll_name);
    if (!hNt) {
        print_str("[ERR] GetModuleHandleW(ntdll.dll) failed\r\n");
        ExitProcess(3U);
    }
    PFN_RtlAdjustPrivilege pAdj = (PFN_RtlAdjustPrivilege)GetProcAddress(hNt, "RtlAdjustPrivilege");
    PFN_NtShutdownSystem   pSht = (PFN_NtShutdownSystem)GetProcAddress(hNt, "NtShutdownSystem");
    if (!pAdj || !pSht) {
        print_str("[ERR] Missing RtlAdjustPrivilege/NtShutdownSystem\r\n");
        ExitProcess(3U);
    }
    uint8_t prev = 0;
    NTSTATUS st = pAdj(19U /* SE_SHUTDOWN_PRIVILEGE */, 1U, 0U, &prev);
    if (st < 0) {
        print_str("[ERR] RtlAdjustPrivilege(19) failed\r\n");
        ExitProcess(4U);
    }
    print_str("[OK] C: flushed; triggering NtShutdownSystem(ShutdownReboot)...\r\n");
    Sleep(250U);
    st = pSht(1U /* ShutdownReboot */);
    print_str("[ERR] NtShutdownSystem returned unexpectedly\r\n");
    ExitProcess(5U);
}

void mainCRTStartup(void) {
    g_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
    int do_reboot = has_reboot_flag(GetCommandLineW());
    for (uint32_t i = 0; i < 8; i++) {
        int r = write_misc_bcb_on_drive(i);
        if (r > 0) {
            if (do_reboot) trigger_kernel_reboot();
            ExitProcess(0U);
        }
        if (r < 0) ExitProcess(2U);
    }
    print_str("[ERR] GPT partition 'misc' not found on PhysicalDrive0..7\r\n");
    ExitProcess(1U);
}
