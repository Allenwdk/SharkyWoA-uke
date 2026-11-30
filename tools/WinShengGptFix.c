/*
 * WinShengGptFix.c - Native ARM64 PE tool for WinPE & Windows 11 26H2 on Xiaomi Pad 6S Pro (sheng).
 *
 * Root cause fixed:
 *   Xiaomi SM8550 UFS 4.0 LUN 0..5 use 4096-byte logical sectors with FirstUsableLBA = 6,
 *   Primary PartitionEntryLBA = 2, and NumberOfPartitionEntries = 32 (1 sector) or 96 (3 sectors).
 *   Windows 11 26H2 (build 26300+) partmgr.sys automatically rewrites the Backup GPT to
 *   TotalLBA - 1 - EntrySectors and updates Primary GPT Header (LBA 1) with
 *   PartitionEntryLBA = FirstUsableLBA - EntrySectors (5 on LUN 0/1/2/3/5, 3 on LUN 4)
 *   WITHOUT moving the partition entries out of LBA 2!
 *   Qualcomm XBL/PBL then fails Primary GPT CRC32 on reboot and drops straight to EDL (05c6:9008).
 *
 * Fix:
 *   Scans \\.\PhysicalDrive0 .. \\.\PhysicalDrive7 (all UFS LUNs). For every 4K-sector GPT disk
 *   where Primary Header (LBA 1) has PartitionEntryLBA != 2 while the valid partition array
 *   (matching PartitionEntryArrayCRC32) is sitting at LBA 2, restores PartitionEntryLBA = 2,
 *   recomputes HeaderCRC32, writes LBA 1 back with FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH,
 *   and flushes the device.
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
    if (v == 0) {
        tmp[n++] = '0';
    } else {
        while (v > 0) {
            tmp[n++] = (char)('0' + (v % 10));
            v /= 10;
        }
    }
    char out[32];
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = 0;
    print_str(out);
}

static void print_hex32(uint32_t v) {
    static const char hx[] = "0123456789abcdef";
    char out[11];
    out[0] = '0'; out[1] = 'x';
    for (int i = 0; i < 8; i++) out[2 + i] = hx[(v >> (28 - i * 4)) & 0xF];
    out[10] = 0;
    print_str(out);
}

static uint32_t crc32_ieee(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)(v & 0xFFFFFFFFU));
    wr32(p + 4, (uint32_t)(v >> 32));
}

/* 4096-byte aligned buffer for FILE_FLAG_NO_BUFFERING raw UFS sector I/O */
__declspec(align(4096)) static uint8_t g_buf[6 * 4096];

static int check_and_fix_drive(uint32_t idx) {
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
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }

    DWORD got = 0;
    if (!ReadFile(h, g_buf, sizeof(g_buf), &got, (void *)0) || got < sizeof(g_buf)) {
        CloseHandle(h);
        return 0;
    }

    /* Check 4096-byte LBA 1 for "EFI PART" signature */
    uint8_t *hdr = g_buf + 4096;
    if (hdr[0] != 'E' || hdr[1] != 'F' || hdr[2] != 'I' || hdr[3] != ' ' ||
        hdr[4] != 'P' || hdr[5] != 'A' || hdr[6] != 'R' || hdr[7] != 'T') {
        CloseHandle(h);
        return 0;
    }

    uint32_t hsz   = rd32(hdr + 12);
    uint64_t pelba = rd64(hdr + 72);
    uint32_t npe   = rd32(hdr + 80);
    uint32_t pesz  = rd32(hdr + 84);
    uint32_t pecrc = rd32(hdr + 88);

    if (hsz != 92 || pesz != 128 || npe == 0 || npe > 128) {
        CloseHandle(h);
        return 0;
    }

    uint32_t arr_bytes = npe * pesz;
    if (arr_bytes > 4 * 4096) {
        CloseHandle(h);
        return 0;
    }

    uint32_t crc_at_2 = crc32_ieee(g_buf + 2 * 4096, arr_bytes);

    print_str("[GPT] PhysicalDrive");
    print_u64(idx);
    print_str(": pelba=");
    print_u64(pelba);
    print_str(" npe=");
    print_u64(npe);
    print_str(" crc_at_2=");
    print_hex32(crc_at_2);
    print_str(" hdr_pecrc=");
    print_hex32(pecrc);

    if (pelba != 2 && crc_at_2 == pecrc) {
        wr64(hdr + 72, 2ULL);
        wr32(hdr + 16, 0U);
        uint32_t new_hcrc = crc32_ieee(hdr, 92);
        wr32(hdr + 16, new_hcrc);

        LARGE_INTEGER off = 4096;
        DWORD written = 0;
        if (SetFilePointerEx(h, off, (void *)0, FILE_BEGIN) &&
            WriteFile(h, hdr, 4096, &written, (void *)0) && written == 4096) {
            FlushFileBuffers(h);
            print_str(" -> FIXED (pelba->2, hcrc=");
            print_hex32(new_hcrc);
            print_str(")\r\n");
            CloseHandle(h);
            return 1;
        } else {
            print_str(" -> WRITE FAILED err=");
            print_u64(GetLastError());
            print_str("\r\n");
            CloseHandle(h);
            return -1;
        }
    }

    print_str(" -> OK\r\n");
    CloseHandle(h);
    return 0;
}

void mainCRTStartup(void) {
    g_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
    print_str("=== WinShengGptFix: Protecting SM8550 UFS 4K Primary GPT (LUN 0..7) ===\r\n");
    int fixed = 0, errs = 0;
    for (uint32_t i = 0; i < 8; i++) {
        int r = check_and_fix_drive(i);
        if (r > 0) fixed++;
        else if (r < 0) errs++;
    }
    print_str("=== WinShengGptFix done: fixed=");
    print_u64((uint64_t)fixed);
    print_str(" errors=");
    print_u64((uint64_t)errs);
    print_str(" ===\r\n");
    ExitProcess(errs ? 1U : 0U);
}
