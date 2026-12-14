/* ARM64 interactive test. No registry mode change. Escape or timeout restores
 * both the original display mode and the driver's live scaling setting. */
#include <windows.h>
#include <d3dkmthk.h>
#include <dwmapi.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "adreno740_escape.h"

static int scaling(unsigned op, unsigned *value)
{
    D3DKMT_OPENADAPTERFROMHDC adapter = {0};
    adapter.hDc = GetDC(NULL);
    if (!adapter.hDc) return 0;
    LONG status = D3DKMTOpenAdapterFromHdc(&adapter);
    ReleaseDC(NULL, adapter.hDc);
    if (status) {
        printf("open_adapter=%08lx\n", (unsigned long)status);
        return 0;
    }
    struct topazgpu_escape packet = {0};
    struct topazgpu_panel_scaling control = {op, *value, 0, 0};
    packet.magic = TOPAZGPU_ESC_MAGIC;
    packet.nr = TOPAZGPU_NR_PANEL_SCALING;
    packet.size = sizeof(control);
    memcpy(packet.data, &control, sizeof(control));
    D3DKMT_ESCAPE escape = {0};
    escape.hAdapter = adapter.hAdapter;
    escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    escape.pPrivateDriverData = &packet;
    escape.PrivateDriverDataSize = sizeof(packet);
    status = D3DKMTEscape(&escape);
    D3DKMT_CLOSEADAPTER close = {adapter.hAdapter};
    LONG closed = D3DKMTCloseAdapter(&close);
    memcpy(&control, packet.data, sizeof(control));
    printf("panel op=%u status=%08lx ret=%d fill=%u\n",
           op, (unsigned long)status, packet.ret, control.stretch_fill);
    if (status || closed || packet.ret || control.stretch_fill > 1 ||
        (op == TOPAZGPU_PANEL_SCALING_SET && *value != control.stretch_fill)) return 0;
    *value = control.stretch_fill;
    return 1;
}

static BOOL current(DEVMODEW *mode)
{
    memset(mode, 0, sizeof(*mode));
    mode->dmSize = sizeof(*mode);
    if (!EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, mode, 0)) return FALSE;
    printf("current=%lux%lu@%lu bpp=%lu rotation=%lu\n", mode->dmPelsWidth, mode->dmPelsHeight,
           mode->dmDisplayFrequency, mode->dmBitsPerPel, mode->dmDisplayOrientation);
    return TRUE;
}

static BOOL match(const DEVMODEW *mode, DWORD width, DWORD height, DWORD hz)
{
    return mode->dmPelsWidth == width && mode->dmPelsHeight == height &&
           mode->dmDisplayFrequency == hz && mode->dmBitsPerPel == 32;
}

static LONG set_mode(DEVMODEW *mode, DWORD flags)
{
    DEVMODEW request = *mode;
    request.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_BITSPERPEL;
    LONG result = ChangeDisplaySettingsExW(NULL, &request, NULL, flags, NULL);
    printf("mode=%lux%lu@%lu flags=%lu result=%ld\n", request.dmPelsWidth,
           request.dmPelsHeight, request.dmDisplayFrequency, flags, result);
    return result;
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_CLOSE || (msg == WM_KEYDOWN && w == VK_ESCAPE)) {
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        RECT r;
        GetClientRect(window, &r);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        SetDCPenColor(dc, RGB(48, 96, 124));
        for (int x = r.right / 2 % 48; x < r.right; x += 48) {
            MoveToEx(dc, x, 0, NULL); LineTo(dc, x, r.bottom);
        }
        for (int y = r.bottom / 2 % 48; y < r.bottom; y += 48) {
            MoveToEx(dc, 0, y, NULL); LineTo(dc, r.right, y);
        }
        int x = r.right / 2, y = r.bottom / 2;
        SetDCPenColor(dc, RGB(255, 212, 84));
        for (int k = 48; k < y; k += 48)
            Ellipse(dc, x-k, y-k, x+k, y+k);
        SetDCPenColor(dc, RGB(255, 255, 255));
        Rectangle(dc, 0, 0, r.right, r.bottom);
        MoveToEx(dc, 0, 0, NULL); LineTo(dc, r.right, r.bottom);
        MoveToEx(dc, 0, r.bottom - 1, NULL); LineTo(dc, r.right, 0);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}

static int pattern(DWORD width, DWORD height, DWORD hz)
{
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"UkeScalerVerification";
    if (!RegisterClassW(&wc)) return 0;
    HWND win = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"Uke", WS_POPUP | WS_VISIBLE,
                               0, 0, width, height, NULL, NULL, wc.hInstance, NULL);
    if (!win) return 0;
    LARGE_INTEGER start, now, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    unsigned frames = 0;
    int ok = 1;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { ok = 0; goto done; }
            DispatchMessageW(&msg);
        }
        /* A moving bar makes a stalled display distinguishable from a static pattern. */
        HDC dc = GetDC(win);
        int x = (int)((frames * 6) % (width - 20));
        RECT band = {1, 20, (LONG)width - 1, 27};
        FillRect(dc, &band, (HBRUSH)GetStockObject(BLACK_BRUSH));
        band.left = x + 1;
        band.right = x + 19;
        FillRect(dc, &band, (HBRUSH)GetStockObject(WHITE_BRUSH));
        ReleaseDC(win, dc);
        if (FAILED(DwmFlush())) { ok = 0; goto done; }
        frames++;
        QueryPerformanceCounter(&now);
        if ((now.QuadPart - start.QuadPart) >= freq.QuadPart * 12) break;
    }
    printf("requested=%lu frames=%u dwm_fps=%.2f\n", hz, frames,
           frames * (double)freq.QuadPart / (now.QuadPart - start.QuadPart));
done:
    DestroyWindow(win);
    return ok && frames > 0;
}

static BOOL decimal(const char *arg, DWORD *out)
{
    if (!*arg || arg[strspn(arg, "0123456789")]) return FALSE;
    errno = 0;
    *out = strtoul(arg, NULL, 10);
    return errno == 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    DWORD width = 0, height = 0, hz = 0, stretch = 0;
    if (argc != 1 && (argc != 5 || !decimal(argv[1], &width) || !decimal(argv[2], &height) ||
                      !decimal(argv[3], &hz) || !decimal(argv[4], &stretch) ||
                      width <= 20 || !height || !hz || stretch > 1)) {
        fprintf(stderr, "usage: panel.exe [width height hz stretch(0|1)]\n");
        return 3;
    }
    if (!SetProcessDPIAware()) return 1;
    DEVMODEW original, mode, selected = {0}, live;
    if (!current(&original)) return 1;
    unsigned prior = 0;
    if (!scaling(TOPAZGPU_PANEL_SCALING_GET, &prior)) return 2;
    unsigned fill = stretch;
    for (DWORD i = 0; ; ++i) {
        memset(&mode, 0, sizeof(mode));
        mode.dmSize = sizeof(mode);
        if (!EnumDisplaySettingsExW(NULL, i, &mode, 0)) break;
        if (mode.dmBitsPerPel != 32 || mode.dmDisplayOrientation != original.dmDisplayOrientation) continue;
        if (argc == 1)
            printf("available=%lux%lu@%lu\n", mode.dmPelsWidth, mode.dmPelsHeight, mode.dmDisplayFrequency);
        if (match(&mode, width, height, hz)) selected = mode;
    }
    if (argc == 1) return 0;
    if (!selected.dmSize || set_mode(&selected, CDS_TEST) != DISP_CHANGE_SUCCESSFUL) return 4;
    if (!scaling(TOPAZGPU_PANEL_SCALING_SET, &fill)) {
        if (!scaling(TOPAZGPU_PANEL_SCALING_SET, &prior))
            fprintf(stderr, "Could not restore the initial scaling setting\n");
        return 5;
    }
    unsigned actual = 0;
    int ok = scaling(TOPAZGPU_PANEL_SCALING_GET, &actual) && actual == fill &&
             set_mode(&selected, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL &&
             current(&live) && match(&live, width, height, hz) && pattern(width, height, hz);
    int restored = set_mode(&original, 0) == DISP_CHANGE_SUCCESSFUL;
    if (!restored) restored = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL;
    if (!scaling(TOPAZGPU_PANEL_SCALING_SET, &prior) || !scaling(TOPAZGPU_PANEL_SCALING_GET, &actual) ||
        actual != prior || !current(&live) || !match(&live, original.dmPelsWidth, original.dmPelsHeight,
                                                     original.dmDisplayFrequency)) restored = 0;
    printf("test=%d restored=%d\n", ok, restored);
    return ok && restored ? 0 : 6;
}
