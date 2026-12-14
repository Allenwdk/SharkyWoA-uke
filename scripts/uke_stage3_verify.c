/*
 * uke_stage3_verify.c - Live ARM64 Stage 3 API smoke test for Adreno 732 (Vulkan 1.4, OpenGL 4.6 Zink, D3D11 DXVK, D3D12 vkd3d-proton).
 * Zero CRT dependencies (links only kernel32.Lib, loads user32/gdi32/opengl32/vulkan-1/d3d11/d3d12/dxgi dynamically).
 */
#include <stdint.h>

typedef uint16_t WCHAR;
typedef uint32_t DWORD, BOOL, HRESULT, UINT, ATOM;
typedef int32_t LONG;
typedef intptr_t LRESULT, INT_PTR;
typedef uintptr_t WPARAM, LPARAM;
typedef void *HANDLE, *HMODULE, *LPVOID, *HWND, *HDC, *HGLRC, *HINSTANCE;
typedef const WCHAR *LPCWSTR;
typedef const char *LPCSTR;

__declspec(dllimport) HMODULE LoadLibraryW(LPCWSTR name);
__declspec(dllimport) LPVOID  GetProcAddress(HMODULE mod, LPCSTR name);
__declspec(dllimport) HANDLE  CreateFileW(LPCWSTR fn, DWORD acc, DWORD share, LPVOID sa, DWORD disp, DWORD flags, HANDLE tmpl);
__declspec(dllimport) BOOL    WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *w, LPVOID ov);
__declspec(dllimport) BOOL    CloseHandle(HANDLE h);
__declspec(dllimport) HANDLE  GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) DWORD   GetLastError(void);
__declspec(dllimport) HANDLE  CreateEventW(LPVOID sa, BOOL manual, BOOL init, LPCWSTR name);
__declspec(dllimport) DWORD   WaitForSingleObject(HANDLE h, DWORD ms);
__declspec(dllimport) void    ExitProcess(uint32_t code);

__declspec(dllimport) HMODULE GetModuleHandleW(const uint16_t *name);

static HANDLE g_File = (HANDLE)(uintptr_t)-1;
static HANDLE g_Stdout = (HANDLE)(uintptr_t)-1;

static void puts_raw(const char *s) {
    DWORD n = 0, w = 0;
    while (s[n]) n++;
    if (g_File != (HANDLE)(uintptr_t)-1) WriteFile(g_File, s, n, &w, 0);
    if (g_Stdout != (HANDLE)(uintptr_t)-1) WriteFile(g_Stdout, s, n, &w, 0);
}

static void put_u32(uint32_t v) {
    char b[16], r[16]; int i = 0;
    if (v == 0) { puts_raw("0"); return; }
    while (v) { b[i++] = (char)('0' + (v % 10)); v /= 10; }
    for (int j = 0; j < i; j++) r[j] = b[i - 1 - j];
    r[i] = 0;
    puts_raw(r);
}

static void put_hex32(uint32_t v) {
    static const char h[] = "0123456789ABCDEF";
    char b[11] = "0x00000000";
    for (int i = 0; i < 8; i++) b[9 - i] = h[(v >> (i * 4)) & 0xF];
    puts_raw(b);
}

static void put_wstr_ascii(const uint16_t *ws, int max_chars) {
    char buf[128];
    int n = 0;
    while (n < max_chars && n < 127 && ws[n]) {
        uint16_t c = ws[n];
        buf[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    buf[n] = 0;
    puts_raw(buf);
}

static void zero_mem(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0; i < n; i++) b[i] = 0;
}

enum { VK_FAILED = 1, GL_FAILED = 2, DX11_FAILED = 4, DX12_FAILED = 8 };
static unsigned failures = VK_FAILED | GL_FAILED | DX11_FAILED | DX12_FAILED;

static void test_vulkan(void) {
    HMODULE hVk = LoadLibraryW(L"vulkan-1.dll");
    if (!hVk) hVk = LoadLibraryW(L"vulkan_freedreno.dll");
    puts_raw("[VK] dll="); puts_raw(hVk ? "LOADED" : "FAIL");
    if (!hVk) { puts_raw("\r\n"); return; }

    typedef LPVOID (*PFN_vkGIPA)(LPVOID inst, LPCSTR name);
    typedef int32_t (*PFN_vkCreateInstance)(const void *ci, const void *alloc, LPVOID *inst);
    typedef int32_t (*PFN_vkEnumPhys)(LPVOID inst, uint32_t *count, LPVOID *devs);
    typedef void (*PFN_vkGetPhysProps)(LPVOID dev, void *props);
    typedef int32_t (*PFN_vkCreateDevice)(LPVOID pdev, const void *ci, const void *alloc, LPVOID *dev);
    typedef void (*PFN_vkDestroyDevice)(LPVOID dev, const void *alloc);
    typedef void (*PFN_vkDestroyInst)(LPVOID inst, const void *alloc);

    PFN_vkGIPA gipa = (PFN_vkGIPA)GetProcAddress(hVk, "vkGetInstanceProcAddr");
    if (!gipa) gipa = (PFN_vkGIPA)GetProcAddress(hVk, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance fnCI = gipa ? (PFN_vkCreateInstance)gipa(0, "vkCreateInstance") : 0;
    if (!fnCI) { puts_raw(" vkCreateInstance=MISSING\r\n"); return; }

    uint8_t appInfo[48], ci[64];
    zero_mem(appInfo, sizeof(appInfo));
    zero_mem(ci, sizeof(ci));
    *(uint32_t *)(appInfo + 0) = 0U; /* VK_STRUCTURE_TYPE_APPLICATION_INFO */
    *(uint32_t *)(appInfo + 40) = (1U << 22) | (4U << 12); /* Vulkan 1.4 */
    *(uint32_t *)(ci + 0) = 1U; /* VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO */
    *(const void **)(ci + 24) = appInfo;

    LPVOID inst = 0;
    int32_t r = fnCI(ci, 0, &inst);
    puts_raw(" createInst="); put_hex32((uint32_t)r);
    if (r != 0 || !inst) { puts_raw("\r\n"); return; }

    PFN_vkEnumPhys fnEP = (PFN_vkEnumPhys)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysProps fnGP = (PFN_vkGetPhysProps)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkCreateDevice fnCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkDestroyDevice fnDD = (PFN_vkDestroyDevice)gipa(inst, "vkDestroyDevice");
    PFN_vkDestroyInst fnDI = (PFN_vkDestroyInst)gipa(inst, "vkDestroyInstance");

    uint32_t cnt = 8;
    LPVOID pdevs[8];
    zero_mem(pdevs, sizeof(pdevs));
    int32_t er = fnEP ? fnEP(inst, &cnt, pdevs) : -1;
    puts_raw(" enum="); put_hex32((uint32_t)er);
    puts_raw(" cnt="); put_u32(cnt);
    puts_raw("\r\n");

    for (uint32_t i = 0; er == 0 && i < cnt && i < 8; i++) {
        uint8_t props[1024];
        zero_mem(props, sizeof(props));
        if (fnGP) fnGP(pdevs[i], props);
        uint32_t apiVer = *(uint32_t *)(props + 0);
        uint32_t drvVer = *(uint32_t *)(props + 4);
        uint32_t venId  = *(uint32_t *)(props + 8);
        uint32_t devId  = *(uint32_t *)(props + 12);
        uint32_t devTyp = *(uint32_t *)(props + 16);
        const char *name = (const char *)(props + 20);
        puts_raw("  dev["); put_u32(i); puts_raw("] name="); puts_raw(name);
        puts_raw(" ven="); put_hex32(venId);
        puts_raw(" dev="); put_hex32(devId);
        puts_raw(" type="); put_u32(devTyp);
        puts_raw(" api="); put_u32(apiVer >> 22); puts_raw(".");
        put_u32((apiVer >> 12) & 0x3FF); puts_raw("."); put_u32(apiVer & 0xFFF);
        puts_raw(" drv="); put_hex32(drvVer);

        if (fnCD && devTyp != 4U) {
            uint8_t qci[48], dci[72];
            float prio = 1.0f;
            zero_mem(qci, sizeof(qci));
            zero_mem(dci, sizeof(dci));
            *(uint32_t *)(qci + 0) = 2U; /* VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO */
            *(uint32_t *)(qci + 24) = 1U;
            *(const float **)(qci + 32) = &prio;
            *(uint32_t *)(dci + 0) = 3U; /* VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO */
            *(uint32_t *)(dci + 24) = 1U;
            *(const void **)(dci + 32) = qci;
            LPVOID vkDev = 0;
            int32_t dr = fnCD(pdevs[i], dci, 0, &vkDev);
            puts_raw(" createDev="); put_hex32((uint32_t)dr);
            if (dr == 0 && vkDev && fnDD) {
                if (venId == 0x5143U && devId == 0x43030B00U) failures &= ~VK_FAILED;
                fnDD(vkDev, 0);
            }
        }
        puts_raw("\r\n");
    }
    if (fnDI) fnDI(inst, 0);
}

typedef struct _WNDCLASSW {
    UINT style;
    LPVOID lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HANDLE hIcon;
    HANDLE hCursor;
    HANDLE hbrBackground;
    LPCWSTR lpszMenuName;
    LPCWSTR lpszClassName;
} WNDCLASSW;

typedef struct _PFD {
    uint16_t nSize, nVersion;
    uint32_t dwFlags;
    uint8_t  iPixelType, cColorBits, cRedBits, cRedShift, cGreenBits, cGreenShift, cBlueBits, cBlueShift;
    uint8_t  cAlphaBits, cAlphaShift, cAccumBits, cAccumRedBits, cAccumGreenBits, cAccumBlueBits, cAccumAlphaBits;
    uint8_t  cDepthBits, cStencilBits, cAuxBuffers, iLayerType, bReserved;
    uint32_t dwLayerMask, dwVisibleMask, dwDamageMask;
} PFD;

static void test_opengl(void) {
    HMODULE hUser = LoadLibraryW(L"user32.dll");
    HMODULE hGdi  = LoadLibraryW(L"gdi32.dll");
    HMODULE hGl   = LoadLibraryW(L"opengl32.dll");
    puts_raw("[GL] user32="); puts_raw(hUser ? "OK" : "FAIL");
    puts_raw(" gdi32="); puts_raw(hGdi ? "OK" : "FAIL");
    puts_raw(" opengl32="); puts_raw(hGl ? "OK" : "FAIL");
    if (!hUser || !hGdi || !hGl) { puts_raw("\r\n"); return; }

    typedef LPVOID PFN;
    LPVOID fnDefProc = GetProcAddress(hUser, "DefWindowProcW");
    typedef ATOM (*PFN_RegClass)(const WNDCLASSW *);
    typedef HWND (*PFN_CreateWin)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HANDLE, HINSTANCE, LPVOID);
    typedef BOOL (*PFN_DestroyWin)(HWND);
    typedef HDC (*PFN_GetDC)(HWND);
    typedef int (*PFN_ReleaseDC)(HWND, HDC);
    typedef int (*PFN_ChoosePF)(HDC, const PFD *);
    typedef BOOL (*PFN_SetPF)(HDC, int, const PFD *);
    typedef HGLRC (*PFN_wglCreate)(HDC);
    typedef BOOL (*PFN_wglMakeCurrent)(HDC, HGLRC);
    typedef BOOL (*PFN_wglDelete)(HGLRC);
    typedef const char * (*PFN_glGetString)(uint32_t);
    typedef void (*PFN_glClearColor)(float, float, float, float);
    typedef void (*PFN_glClear)(uint32_t);
    typedef void (*PFN_glFinish)(void);
    typedef void (*PFN_glReadPixels)(int, int, int, int, uint32_t, uint32_t, void *);
    typedef uint32_t (*PFN_glGetError)(void);

    PFN_RegClass fnRC = (PFN_RegClass)GetProcAddress(hUser, "RegisterClassW");
    PFN_CreateWin fnCW = (PFN_CreateWin)GetProcAddress(hUser, "CreateWindowExW");
    PFN_DestroyWin fnDW = (PFN_DestroyWin)GetProcAddress(hUser, "DestroyWindow");
    PFN_GetDC fnGD = (PFN_GetDC)GetProcAddress(hUser, "GetDC");
    PFN_ReleaseDC fnRD = (PFN_ReleaseDC)GetProcAddress(hUser, "ReleaseDC");
    PFN_ChoosePF fnCPF = (PFN_ChoosePF)GetProcAddress(hGdi, "ChoosePixelFormat");
    PFN_SetPF fnSPF = (PFN_SetPF)GetProcAddress(hGdi, "SetPixelFormat");
    PFN_wglCreate fnWC = (PFN_wglCreate)GetProcAddress(hGl, "wglCreateContext");
    PFN_wglMakeCurrent fnWMC = (PFN_wglMakeCurrent)GetProcAddress(hGl, "wglMakeCurrent");
    PFN_wglDelete fnWD = (PFN_wglDelete)GetProcAddress(hGl, "wglDeleteContext");
    PFN_glGetString fnGS = (PFN_glGetString)GetProcAddress(hGl, "glGetString");
    PFN_glClearColor fnGCC = (PFN_glClearColor)GetProcAddress(hGl, "glClearColor");
    PFN_glClear fnGC = (PFN_glClear)GetProcAddress(hGl, "glClear");
    PFN_glFinish fnGF = (PFN_glFinish)GetProcAddress(hGl, "glFinish");
    PFN_glReadPixels readPixels = (PFN_glReadPixels)GetProcAddress(hGl, "glReadPixels");
    PFN_glGetError getError = (PFN_glGetError)GetProcAddress(hGl, "glGetError");

    WNDCLASSW wc;
    zero_mem(&wc, sizeof(wc));
    wc.style = 0x0020U; /* CS_OWNDC */
    wc.lpfnWndProc = fnDefProc;
    wc.lpszClassName = L"UkeGlTestCls";
    if (fnRC) fnRC(&wc);

    HWND hwnd = fnCW ? fnCW(0, L"UkeGlTestCls", L"UkeGl", 0x80000000U, 0, 0, 64, 64, 0, 0, 0, 0) : 0;
    HDC hdc = (hwnd && fnGD) ? fnGD(hwnd) : 0;
    PFD pfd;
    zero_mem(&pfd, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = 0x25U; /* DRAW_TO_WINDOW | SUPPORT_OPENGL | DOUBLEBUFFER */
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    int pf = (hdc && fnCPF) ? fnCPF(hdc, &pfd) : 0;
    BOOL spf = (pf > 0 && fnSPF) ? fnSPF(hdc, pf, &pfd) : 0;
    HGLRC rc = (spf && fnWC) ? fnWC(hdc) : 0;
    BOOL mc = (rc && fnWMC) ? fnWMC(hdc, rc) : 0;
    puts_raw(" pf="); put_u32((uint32_t)pf);
    puts_raw(" rc="); puts_raw(rc ? "OK" : "NULL");
    puts_raw(" mc="); put_u32((uint32_t)mc);
    if (mc && fnGS) {
        const char *ven = fnGS(0x1F00U);
        const char *ren = fnGS(0x1F01U);
        const char *ver = fnGS(0x1F02U);
        puts_raw("\r\n  GL_VENDOR="); puts_raw(ven ? ven : "(null)");
        puts_raw("\r\n  GL_RENDERER="); puts_raw(ren ? ren : "(null)");
        puts_raw("\r\n  GL_VERSION="); puts_raw(ver ? ver : "(null)");
        if (fnGCC && fnGC && fnGF && readPixels && getError) {
            uint8_t rgba[4] = {0};
            fnGCC(1.0f, 0.0f, 0.0f, 1.0f);
            fnGC(0x4000U);
            fnGF();
            readPixels(0, 0, 1, 1, 0x1908U, 0x1401U, rgba); /* GL_RGBA, GL_UNSIGNED_BYTE */
            BOOL ok = getError() == 0 && rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0;
            if (ok && ven && ren && ver && GetModuleHandleW(L"adreno740_ogl.dll") &&
                (GetModuleHandleW(L"adreno740_ogl_zink.dll") ||
                 GetModuleHandleW(L"adreno740_ogl_freedreno.dll"))) failures &= ~GL_FAILED;
            puts_raw(ok ? " clear+readback=OK" : " clear+readback=FAIL");
        }
    }
    puts_raw("\r\n");
    if (fnWMC) fnWMC(0, 0);
    if (rc && fnWD) fnWD(rc);
    if (hdc && fnRD) fnRD(hwnd, hdc);
    if (hwnd && fnDW) fnDW(hwnd);
}

typedef HRESULT (*PFN_Release)(void *self);
typedef struct _DXGI_ADAPTER_DESC {
    uint16_t Description[128];
    uint32_t VendorId, DeviceId, SubSysId, Revision;
    uintptr_t DedicatedVideoMemory, DedicatedSystemMemory, SharedSystemMemory;
    uint32_t LuidLow;
    int32_t LuidHigh;
} DXGI_ADAPTER_DESC;

static void test_dxgi_and_d3d(void) {
    HMODULE hDxgi = LoadLibraryW(L"dxgi.dll");
    puts_raw("[DXGI] dll="); puts_raw(hDxgi ? "LOADED" : "FAIL");
    if (hDxgi) {
        typedef HRESULT (*PFN_CreateDXGIFactory1)(const void *riid, void **ppFactory);
        static const uint8_t iid_factory1[16] = {
            0x63,0xae,0x0a,0x77, 0x34,0x4d, 0x43,0x4d, 0xb8,0x79, 0x56,0xff,0x22,0x54,0x59,0x04
        }; /* Wait: let's avoid hardcoding IID_IDXGIFactory1 if not needed; query adapter via IDXGIDevice instead! */
        puts_raw("\r\n");
    } else {
        puts_raw("\r\n");
    }

    HMODULE h11 = LoadLibraryW(L"d3d11.dll");
    puts_raw("[D3D11] dll="); puts_raw(h11 ? "LOADED" : "FAIL");
    if (h11) {
        typedef HRESULT (*PFN_D3D11CreateDevice)(
            LPVOID, uint32_t, HMODULE, uint32_t, const uint32_t *, uint32_t, uint32_t,
            void **, uint32_t *, void **);
        PFN_D3D11CreateDevice fn11 = (PFN_D3D11CreateDevice)GetProcAddress(h11, "D3D11CreateDevice");
        if (fn11) {
            void *dev = 0, *ctx = 0; uint32_t fl = 0;
            const uint32_t fls[4] = { 0xb100U, 0xb000U, 0xa100U, 0xa000U };
            HRESULT hr = fn11(0, 1U, 0, 0, fls, 4U, 7U, &dev, &fl, &ctx);
            puts_raw(" create="); put_hex32(hr);
            puts_raw(" fl="); put_hex32(fl);
            if (hr == 0 && dev && ctx) {
                /* ID3D11DeviceContext::Flush is vtable slot 111 */
                void **vtCtx = *(void ***)ctx;
                typedef void (*PFN_Flush)(void *);
                ((PFN_Flush)vtCtx[111])(ctx);
                if (GetModuleHandleW(L"adreno740_d3d11umd.dll")) failures &= ~DX11_FAILED;
                puts_raw(" flush=OK");
                ((PFN_Release)(*(void ***)ctx)[2])(ctx);
                ((PFN_Release)(*(void ***)dev)[2])(dev);
            }
        }
    }
    puts_raw("\r\n");

    HMODULE h12 = LoadLibraryW(L"d3d12.dll");
    puts_raw("[D3D12] dll="); puts_raw(h12 ? "LOADED" : "FAIL");
    if (h12) {
        typedef HRESULT (*PFN_D3D12CreateDevice)(LPVOID, uint32_t, const void *, void **);
        PFN_D3D12CreateDevice fn12 = (PFN_D3D12CreateDevice)GetProcAddress(h12, "D3D12CreateDevice");
        static const uint8_t iid_dev[16] = {
            0xf1,0x19,0x98,0x18, 0xb6,0x1d, 0x57,0x4b,
            0xbe,0x54, 0x18,0x21, 0x33,0x9b, 0x85,0xf7
        };
        static const uint8_t iid_cq[16] = {
            0xa6,0x70,0xc8,0x0e, 0x7e,0x5d, 0x22,0x4c,
            0x8c,0xfc, 0x5b,0xaa, 0xe0,0x76, 0x16,0xed
        };
        if (fn12) {
            void *d12 = 0;
            HRESULT hr = fn12(0, 0xc100U, iid_dev, &d12);
            if (hr != 0) hr = fn12(0, 0xc000U, iid_dev, &d12);
            puts_raw(" create="); put_hex32(hr);
            if (hr == 0 && d12) {
                /* ID3D12Device::CreateCommandQueue is vtable slot 8 */
                void **vt = *(void ***)d12;
                typedef HRESULT (*PFN_CreateCQ)(void *, const void *, const void *, void **);
                struct { uint32_t Type, Priority, Flags, NodeMask; } qd = { 0, 0, 0, 0 };
                void *cq = 0;
                HRESULT hrq = ((PFN_CreateCQ)vt[8])(d12, &qd, iid_cq, &cq);
                puts_raw(" createCQ="); put_hex32(hrq);
                if (hrq == 0 && cq && GetModuleHandleW(L"adreno740_d3d12umd.dll")) failures &= ~DX12_FAILED;
                if (cq) ((PFN_Release)(*(void ***)cq)[2])(cq);
                ((PFN_Release)vt[2])(d12);
            }
        }
    }
    puts_raw("\r\n");
}

void mainCRTStartup(void) {
    g_Stdout = GetStdHandle(0xFFFFFFF5U); /* STD_OUTPUT_HANDLE = -11 */
    g_File = CreateFileW(L"C:\\Users\\Public\\uke_stage3_verify.log", 0x40000000U, 3U, 0, 2U, 0x80000080U, 0);
    puts_raw("=== Uke Adreno 732 Stage 3 Verify ===\r\n");
    test_vulkan();
    test_opengl();
    test_dxgi_and_d3d();
    puts_raw("FAILURE_MASK="); put_hex32(failures); puts_raw("\r\n");
    puts_raw("STAGE3_DONE\r\n");
    if (g_File != (HANDLE)(uintptr_t)-1) CloseHandle(g_File);
    ExitProcess(failures);
}
