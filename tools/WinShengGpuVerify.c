/*
 * WinShengGpuVerify.c - Native ARM64 User-Mode Hardware Verifier (write-through).
 * Verifies:
 *   1. Native Freedreno D3D10/11 UMD (d3d10umd.dll OpenAdapter10_2)
 *   2. Native Freedreno D3D12 UMD (fd740_d3d12umd.dll OpenAdapter12)
 *   3. Native Turnip Vulkan 1.3 ICD (vulkan_freedreno.dll vk_icdGetInstanceProcAddr)
 *   4. Real Windows Battery API (GetSystemPowerStatus)
 *   5. Live D3D11CreateDevice(HARDWARE) on Qualcomm Adreno 740 GPU
 */
#include <stdint.h>

typedef uint16_t WCHAR;
typedef uint32_t DWORD, BOOL, HRESULT;
typedef void *HANDLE, *HMODULE, *LPVOID;
typedef const WCHAR *LPCWSTR;
typedef const char *LPCSTR;

typedef struct _SYSTEM_POWER_STATUS {
    uint8_t  ACLineStatus;
    uint8_t  BatteryFlag;
    uint8_t  BatteryLifePercent;
    uint8_t  SystemStatusFlag;
    uint32_t BatteryLifeTime;
    uint32_t BatteryFullLifeTime;
} SYSTEM_POWER_STATUS;

__declspec(dllimport) HMODULE LoadLibraryW(LPCWSTR name);
__declspec(dllimport) LPVOID  GetProcAddress(HMODULE mod, LPCSTR name);
__declspec(dllimport) BOOL    GetSystemPowerStatus(SYSTEM_POWER_STATUS *sps);
__declspec(dllimport) HANDLE  CreateFileW(LPCWSTR fn, DWORD acc, DWORD share, LPVOID sa, DWORD disp, DWORD flags, HANDLE tmpl);
__declspec(dllimport) BOOL    WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *w, LPVOID ov);
__declspec(dllimport) BOOL    CloseHandle(HANDLE h);
__declspec(dllimport) DWORD   GetLastError(void);
__declspec(dllimport) void    ExitProcess(uint32_t code);

static HANDLE g_File = (HANDLE)(uintptr_t)-1;

static void puts_raw(const char *s) {
    if (g_File == (HANDLE)(uintptr_t)-1) return;
    DWORD n = 0, w = 0;
    while (s[n]) n++;
    WriteFile(g_File, s, n, &w, 0);
}

static void put_u32(uint32_t v) {
    char b[16]; int i = 0;
    if (v == 0) { puts_raw("0"); return; }
    while (v) { b[i++] = (char)('0' + (v % 10)); v /= 10; }
    char r[16]; for (int j = 0; j < i; j++) r[j] = b[i - 1 - j];
    r[i] = 0;
    puts_raw(r);
}

static void put_hex32(uint32_t v) {
    static const char h[] = "0123456789ABCDEF";
    char b[11] = "0x00000000";
    for (int i = 0; i < 8; i++) b[9 - i] = h[(v >> (i * 4)) & 0xF];
    puts_raw(b);
}

typedef HRESULT (*PFN_D3D11CreateDevice)(
    LPVOID pAdapter, uint32_t DriverType, HMODULE Software, uint32_t Flags,
    const uint32_t *pFeatureLevels, uint32_t FeatureLevels, uint32_t SDKVersion,
    LPVOID *ppDevice, uint32_t *pFeatureLevel, LPVOID *ppImmediateContext);

void mainCRTStartup(void);
const void *volatile g_reloc_anchor = (const void *)&mainCRTStartup;
void mainCRTStartup(void) {
    if (!g_reloc_anchor) ExitProcess(1);
    g_File = CreateFileW(L"C:\\Users\\Public\\gpu_verify.log", 0x40000000U, 3U, 0, 2U /* CREATE_ALWAYS */, 0x80000080U /* WRITE_THROUGH */, 0);
    puts_raw("=== WinShengGpuVerify (ARM64 Native) ===\r\n");

    HMODULE hUmd11 = LoadLibraryW(L"d3d10umd.dll");
    DWORD e11 = hUmd11 ? 0 : GetLastError();
    LPVOID fn10 = hUmd11 ? GetProcAddress(hUmd11, "OpenAdapter10_2") : 0;
    puts_raw("d3d10umd.dll="); puts_raw(hUmd11 ? "LOADED" : "FAIL");
    if (!hUmd11) { puts_raw(" gle="); put_u32(e11); }
    puts_raw(" OpenAdapter10_2="); puts_raw(fn10 ? "OK" : "MISSING");
    puts_raw("\r\n");

    HMODULE hUmd12 = LoadLibraryW(L"fd740_d3d12umd.dll");
    DWORD e12 = hUmd12 ? 0 : GetLastError();
    LPVOID fn12 = hUmd12 ? GetProcAddress(hUmd12, "OpenAdapter12") : 0;
    puts_raw("fd740_d3d12umd.dll="); puts_raw(hUmd12 ? "LOADED" : "FAIL");
    if (!hUmd12) { puts_raw(" gle="); put_u32(e12); }
    puts_raw(" OpenAdapter12="); puts_raw(fn12 ? "OK" : "MISSING");
    puts_raw("\r\n");

    HMODULE hVk = LoadLibraryW(L"vulkan_freedreno.dll");
    DWORD evk = hVk ? 0 : GetLastError();
    LPVOID fnVk = hVk ? GetProcAddress(hVk, "vk_icdGetInstanceProcAddr") : 0;
    LPVOID fnVkNeg = hVk ? GetProcAddress(hVk, "vk_icdNegotiateLoaderICDInterfaceVersion") : 0;
    puts_raw("vulkan_freedreno.dll="); puts_raw(hVk ? "LOADED" : "FAIL");
    if (!hVk) { puts_raw(" gle="); put_u32(evk); }
    puts_raw(" vk_icdGetInstanceProcAddr="); puts_raw(fnVk ? "OK" : "MISSING");
    puts_raw(" vk_icdNegotiate="); puts_raw(fnVkNeg ? "OK" : "MISSING");
    puts_raw("\r\n");

    SYSTEM_POWER_STATUS sps;
    for (unsigned i = 0; i < sizeof(sps); i++) ((uint8_t *)&sps)[i] = 0;
    BOOL ok = GetSystemPowerStatus(&sps);
    puts_raw("GetSystemPowerStatus="); puts_raw(ok ? "OK" : "FAIL");
    puts_raw(" ac="); put_u32(sps.ACLineStatus);
    puts_raw(" flag="); put_u32(sps.BatteryFlag);
    puts_raw(" pct="); put_u32(sps.BatteryLifePercent);
    puts_raw("\r\n");

    HMODULE hD3d11 = LoadLibraryW(L"d3d11.dll");
    puts_raw("d3d11.dll="); puts_raw(hD3d11 ? "LOADED" : "FAIL");
    if (hD3d11) {
        PFN_D3D11CreateDevice fn = (PFN_D3D11CreateDevice)GetProcAddress(hD3d11, "D3D11CreateDevice");
        if (fn) {
            LPVOID dev = 0, ctx = 0;
            uint32_t fl = 0;
            HRESULT hr = fn(0, 1U, 0, 0, 0, 0, 7U, &dev, &fl, &ctx);
            puts_raw(" D3D11CreateDevice(HW) hr="); put_hex32(hr);
            puts_raw(" feature_level="); put_hex32(fl);
            puts_raw(" dev="); puts_raw(dev ? "OK" : "NULL");
        }
    }
    puts_raw("\r\nDONE\r\n");
    if (g_File != (HANDLE)(uintptr_t)-1) CloseHandle(g_File);
    ExitProcess(0);
}
