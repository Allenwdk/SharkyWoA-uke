// Exercise D3D11 cross-process GEM lifetime, S4 contents and the SM7675 decoder profile mask.
// Build with llvm-mingw clang++ -std=c++17 -O2 -static -ld3d11 -ldxguid.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

using Microsoft::WRL::ComPtr;

#define CHECK(call) do { const HRESULT result = (call); if (FAILED(result)) { \
    std::printf("%s failed 0x%08lx\n", #call, static_cast<unsigned long>(result)); \
    return false; } } while (0)

struct Device {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> image;

    bool start() {
        D3D_FEATURE_LEVEL level{};
        CHECK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                D3D11_SDK_VERSION, &device, &level, &context));
        std::printf("pid=%lu featureLevel=%x\n", GetCurrentProcessId(), level);
        return level >= D3D_FEATURE_LEVEL_11_0;
    }

    bool produce(HANDLE *shared) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = 352;
        desc.Height = 352;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        CHECK(device->CreateTexture2D(&desc, nullptr, &image));
        ComPtr<ID3D11RenderTargetView> target;
        CHECK(device->CreateRenderTargetView(image.Get(), nullptr, &target));
        const FLOAT color[] = {1.0f, 0.0f, 1.0f, 1.0f};
        context->ClearRenderTargetView(target.Get(), color);
        context->Flush();
        ComPtr<IDXGIResource> resource;
        CHECK(image.As(&resource));
        CHECK(resource->GetSharedHandle(shared));
        return read("producer");
    }

    bool read(const char *stage) {
        D3D11_TEXTURE2D_DESC desc{};
        image->GetDesc(&desc);
        if (desc.Width != 352 || desc.Height != 352 || desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
            return false;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> copy;
        CHECK(device->CreateTexture2D(&desc, nullptr, &copy));
        context->CopyResource(copy.Get(), image.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        CHECK(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        unsigned errors = 0;
        for (UINT y = 0; y < desc.Height; ++y) {
            auto *row = reinterpret_cast<const uint32_t *>(
                static_cast<const uint8_t *>(mapped.pData) + y * mapped.RowPitch);
            for (UINT x = 0; x < desc.Width; ++x)
                errors += row[x] != 0xffff00ffu;
        }
        context->Unmap(copy.Get(), 0);
        std::printf("%s pixels=%u errors=%u\n", stage, desc.Height * desc.Width, errors);
        CHECK(device->GetDeviceRemovedReason());
        return !errors;
    }

    bool consume(HANDLE shared, HANDLE ready, HANDLE released) {
        CHECK(device->OpenSharedResource(shared, IID_PPV_ARGS(&image)));
        if (!read("import") || !SetEvent(ready) ||
            WaitForSingleObject(released, 30000) != WAIT_OBJECT_0)
            return false;
        return read("after-producer-teardown");
    }

    bool video() {
        ComPtr<ID3D11VideoDevice> video;
        CHECK(device.As(&video));
        const GUID profiles[] = {
            D3D11_DECODER_PROFILE_H264_VLD_NOFGT, D3D11_DECODER_PROFILE_H264_VLD_FGT,
            D3D11_DECODER_PROFILE_HEVC_VLD_MAIN, D3D11_DECODER_PROFILE_HEVC_VLD_MAIN10,
            D3D11_DECODER_PROFILE_VP9_VLD_PROFILE0, D3D11_DECODER_PROFILE_VP9_VLD_10BIT_PROFILE2,
        };
        const GUID av1 = {0xb8be4ccb,0xcf53,0x46ba,{0x8d,0x59,0xd6,0xb8,0xa6,0xda,0x5d,0x2a}};
        UINT count = video->GetVideoDecoderProfileCount();
        std::printf("D3D11VA profiles=%u\n", count);
        unsigned mask = 0;
        for (UINT i = 0; i < count; ++i) {
            GUID profile{};
            CHECK(video->GetVideoDecoderProfile(i, &profile));
            for (unsigned j = 0; j < ARRAYSIZE(profiles); ++j) {
                if (profile != profiles[j]) continue;
                BOOL supported = FALSE;
                DXGI_FORMAT format = j == 3 || j == 5 ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12;
                CHECK(video->CheckVideoDecoderFormat(&profile, format, &supported));
                D3D11_VIDEO_DECODER_DESC desc{profile, 1280, 720, format};
                UINT configs = 0;
                CHECK(video->GetVideoDecoderConfigCount(&desc, &configs));
                std::printf("profile=%08lx format=%u supported=%d configs=%u\n",
                            profile.Data1, format, supported, configs);
                if (supported && configs) mask |= 1u << j;
            }
        }
        BOOL av1Supported = FALSE;
        HRESULT hr = video->CheckVideoDecoderFormat(&av1, DXGI_FORMAT_NV12, &av1Supported);
        std::printf("videoMask=%02x AV1 hr=%08lx supported=%d\n", mask,
                    static_cast<unsigned long>(hr), av1Supported);
        return count == ARRAYSIZE(profiles) && mask == 0x3f && !av1Supported &&
               (SUCCEEDED(hr) || hr == E_INVALIDARG);
    }
};

// Keep the original context, image and KMT handle alive through a real power
// transition. The caller checks Kernel-Boot event 27 to distinguish S4 from S0.
static LRESULT CALLBACK powerMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_POWERBROADCAST) {
        if (wParam == PBT_APMSUSPEND || wParam == PBT_APMRESUMEAUTOMATIC)
            PostMessageW(window, WM_APP, wParam, 0);
        return TRUE;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

static bool waitForResume(HWND window) {
    const UINT_PTR timer = SetTimer(window, 1, 15 * 60 * 1000, nullptr);
    if (!timer) return false;
    std::puts("RESUME_TEST=READY");
    bool suspended = false;
    bool resumed = false;
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == window && msg.message == WM_TIMER && msg.wParam == timer) break;
        if (msg.hwnd == window && msg.message == WM_APP) {
            if (msg.wParam == PBT_APMSUSPEND) {
                suspended = true;
                std::puts("RESUME_TEST=SUSPEND");
            } else if (msg.wParam == PBT_APMRESUMEAUTOMATIC && suspended) {
                resumed = true;
                break;
            }
        } else {
            DispatchMessageW(&msg);
        }
    }
    KillTimer(window, timer);
    return resumed;
}

static bool resumeTest() {
    Device producer;
    HANDLE shared = nullptr;
    if (!producer.start() || !producer.produce(&shared)) return false;
    WNDCLASSW cls{};
    cls.lpfnWndProc = powerMessage;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"UkeTexturePowerTest";
    if (!RegisterClassW(&cls)) return false;
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"", WS_POPUP,
                                  0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    bool resumed = false;
    if (window) {
        HPOWERNOTIFY subscription = RegisterSuspendResumeNotification(window, DEVICE_NOTIFY_WINDOW_HANDLE);
        if (subscription) {
            resumed = waitForResume(window);
            UnregisterSuspendResumeNotification(subscription);
        }
        DestroyWindow(window);
    }
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    if (!resumed || !producer.read("after-resume")) return false;
    Device consumer;
    if (!consumer.start()) return false;
    CHECK(consumer.device->OpenSharedResource(shared, IID_PPV_ARGS(&consumer.image)));
    return consumer.read("import-after-resume");
}

static bool sharedTest() {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE ready = CreateEventW(&sa, TRUE, FALSE, nullptr);
    HANDLE released = CreateEventW(&sa, TRUE, FALSE, nullptr);
    HANDLE texture = nullptr;
    PROCESS_INFORMATION child{};
    bool ok = false;
    {
        Device producer;
        if (ready && released && producer.start() && producer.produce(&texture)) {
            WCHAR path[MAX_PATH]{}, command[2 * MAX_PATH]{};
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            const DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
            if (n && n < ARRAYSIZE(path) &&
                std::swprintf(command, ARRAYSIZE(command), L"\"%ls\" %p %p %p",
                              path, texture, ready, released) > 0 &&
                CreateProcessW(path, command, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &child)) {
                HANDLE signals[] = {ready, child.hProcess};
                ok = WaitForMultipleObjects(2, signals, FALSE, 30000) == WAIT_OBJECT_0;
            }
        }
    }
    if (child.hProcess) {
        DWORD code = 1;
        SetEvent(released);
        if (WaitForSingleObject(child.hProcess, 30000) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(child.hProcess, &code) || code != 0)
            ok = false;
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    if (released) CloseHandle(released);
    if (ready) CloseHandle(ready);
    return ok;
}

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc == 2 && std::strcmp(argv[1], "--resume") == 0) {
        const bool ok = resumeTest();
        std::printf("RESUME_TEST=%s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }
    if (argc == 4) {
        HANDLE args[3]{};
        for (int i = 0; i < 3; ++i)
            args[i] = reinterpret_cast<HANDLE>(std::strtoull(argv[i + 1], nullptr, 16));
        Device consumer;
        return consumer.start() && consumer.consume(args[0], args[1], args[2]) ? 0 : 1;
    }
    if (argc != 1) return 2;
    bool shared = sharedTest();
    Device decoder;
    bool video = decoder.start() && decoder.video();
    std::printf("SHARED_TEXTURE=%s IRIS_PROFILES=%s\n", shared ? "PASS" : "FAIL", video ? "PASS" : "FAIL");
    return (shared ? 0 : 1) | (video ? 0 : 2);
}
