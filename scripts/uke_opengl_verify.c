// SPDX-License-Identifier: AGPL-3.0-or-later
// Check the selected WGL backend and back buffer before and after a swap.
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>
#include <string.h>

static int verify_pixels(const char *engine)
{
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    if (!renderer) return 1;
    printf("engine=%s renderer=%s\n", engine, renderer);
    if (!strcmp(engine, "zink")) {
        if (!strstr(renderer, "zink") || !strstr(renderer, "732")) return 1;
    } else if (strcmp(renderer, "FD732")) {
        return 1;
    }
    static const GLubyte colors[][4] = {
        {255, 0, 0, 255}, {0, 255, 0, 255}, {255, 0, 255, 255}, {0, 0, 255, 255},
    };
    GLint buffer = 0, depth = 0;
    glGetIntegerv(GL_READ_BUFFER, &buffer);
    glGetIntegerv(GL_ALPHA_BITS, &depth);
    if (glGetError() != GL_NO_ERROR || buffer != GL_BACK || depth < 8) return 1;
    for (unsigned i = 0; i < ARRAYSIZE(colors); ++i) {
        GLubyte actual[4] = {0};
        glClearColor(colors[i][0] / 255.f, colors[i][1] / 255.f, colors[i][2] / 255.f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, actual);
        GLenum error = glGetError();
        printf("frame=%u err=%x rgba=%02x%02x%02x%02x\n", i, error,
               actual[0], actual[1], actual[2], actual[3]);
        if (error != GL_NO_ERROR || memcmp(actual, colors[i], sizeof(actual))) return 1;
        if (i == 1 && !SwapBuffers(wglGetCurrentDC())) return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "zink") && strcmp(argv[1], "freedreno"))) {
        fprintf(stderr, "Usage: %s zink|freedreno\n", argv[0]);
        return 2;
    }
    if (!SetEnvironmentVariableA("A740_OGL_ENGINE", argv[1])) return 1;
    WNDCLASSW wc = {0};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"UkeWglVerify";
    if (!RegisterClassW(&wc)) return 1;
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Uke WGL", WS_POPUP,
                                  0, 0, 128, 128, NULL, NULL, wc.hInstance, NULL);
    HDC dc = window ? GetDC(window) : NULL;
    PIXELFORMATDESCRIPTOR format = {0};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.cColorBits = 32;
    format.cAlphaBits = 8;
    format.cDepthBits = 24;
    int index = dc ? ChoosePixelFormat(dc, &format) : 0;
    HGLRC rc = index && SetPixelFormat(dc, index, &format) ? wglCreateContext(dc) : NULL;
    int result = 1;
    if (rc && wglMakeCurrent(dc, rc)) {
        result = verify_pixels(argv[1]);
        if (!wglMakeCurrent(NULL, NULL)) result = 1;
    } else {
        fprintf(stderr, "WGL initialization failed, format=%d error=%lu\n", index, GetLastError());
    }
    if (rc && !wglDeleteContext(rc)) result = 1;
    if (dc) ReleaseDC(window, dc);
    if (window) DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    printf("OPENGL_READBACK=%s\n", result ? "FAIL" : "PASS");
    return result;
}
