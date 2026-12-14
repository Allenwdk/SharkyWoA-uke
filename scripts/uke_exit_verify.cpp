// SPDX-License-Identifier: AGPL-3.0-or-later
// Compare system-wide GEM counters before and after an isolated D3D11 client
// exits with live resources. The test process owns no other work.
#include <windows.h>
#include <d3dkmthk.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <cwchar>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include "adreno740_escape.h"

using Microsoft::WRL::ComPtr;

#define CHECK(call) do { const HRESULT result = (call); if (FAILED(result)) { \
    std::printf("%s failed 0x%08lx\n", #call, static_cast<unsigned long>(result)); \
    return false; } } while (0)

static bool counters(IDXGIAdapter1 *adapter, const char *phase) {
    DXGI_ADAPTER_DESC1 desc{};
    CHECK(adapter->GetDesc1(&desc));
    D3DKMT_OPENADAPTERFROMLUID open{};
    open.AdapterLuid = desc.AdapterLuid;
    LONG status = D3DKMTOpenAdapterFromLuid(&open);
    if (status) {
        std::printf("open adapter failed %08lx\n", static_cast<unsigned long>(status));
        return false;
    }

    topazgpu_escape packet{};
    packet.magic = TOPAZGPU_ESC_MAGIC;
    packet.nr = TOPAZGPU_NR_GET_MEM_STATS;
    packet.size = sizeof(topazgpu_mem_stats);
    D3DKMT_ESCAPE escape{};
    escape.hAdapter = open.hAdapter;
    escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    escape.pPrivateDriverData = &packet;
    escape.PrivateDriverDataSize = sizeof(packet);
    status = D3DKMTEscape(&escape);
    D3DKMT_CLOSEADAPTER close{open.hAdapter};
    LONG closed = D3DKMTCloseAdapter(&close);
    if (status || packet.ret || closed) {
        std::printf("GET_MEM_STATS failed %08lx ret=%d close=%08lx\n",
                    static_cast<unsigned long>(status), packet.ret, static_cast<unsigned long>(closed));
        return false;
    }
    topazgpu_mem_stats ms{};
    std::memcpy(&ms, packet.data, sizeof(ms));
    std::printf("phase=%s count=%u bytes=%llu reclaimable=%llu\n", phase,
                ms.bo_count, ms.bo_bytes, ms.dontneed_bytes);
    return ms.max_bo_bytes != 0 && ms.reserved == 0;
}

static bool render(IDXGIAdapter1 *adapter, bool exitLive) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level{};
    CHECK(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                            D3D11_SDK_VERSION, &device, &level, &context));
    if (level < D3D_FEATURE_LEVEL_11_0) return false;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = 1024;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> images[8];
    ComPtr<ID3D11RenderTargetView> targets[8];
    for (unsigned i = 0; i < ARRAYSIZE(images); ++i) {
        CHECK(device->CreateTexture2D(&desc, nullptr, &images[i]));
        CHECK(device->CreateRenderTargetView(images[i].Get(), nullptr, &targets[i]));
        const FLOAT color[] = {FLOAT(i & 1u), FLOAT((i >> 1) & 1u), FLOAT((i >> 2) & 1u), 1.0f};
        context->ClearRenderTargetView(targets[i].Get(), color);
    }
    desc.Width = ARRAYSIZE(images);
    desc.Height = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> row;
    CHECK(device->CreateTexture2D(&desc, nullptr, &row));
    const D3D11_BOX pixel{511, 511, 0, 512, 512, 1};
    for (unsigned i = 0; i < ARRAYSIZE(images); ++i)
        context->CopySubresourceRegion(row.Get(), 0, i, 0, 0, images[i].Get(), 0, &pixel);
    D3D11_MAPPED_SUBRESOURCE read{};
    CHECK(context->Map(row.Get(), 0, D3D11_MAP_READ, 0, &read));
    unsigned errors = 0;
    const auto *rgba = static_cast<const BYTE *>(read.pData);
    for (unsigned i = 0; i < ARRAYSIZE(images); ++i) {
        for (unsigned j = 0; j < 3; ++j)
            errors += rgba[4 * i + j] != (((i >> j) & 1u) ? 255 : 0);
        errors += rgba[4 * i + 3] != 255;
    }
    context->Unmap(row.Get(), 0);
    std::printf("pid=%lu readback_errors=%u exit_live=%u\n", GetCurrentProcessId(), errors, unsigned(exitLive));
    if (errors || !counters(adapter, "live")) return false;
    // All GPU reads completed. Skip COM destructors only in the dedicated
    // exit test to exercise kernel cleanup of outstanding BO ownership.
    if (exitLive) ExitProcess(0);
    return true;
}

static bool run(const char *mode) {
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    for (UINT i = 0; ; ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        CHECK(factory->EnumAdapters1(i, &adapter));
        CHECK(adapter->GetDesc1(&desc));
        if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && std::wcsstr(desc.Description, L"732")) break;
        adapter.Reset();
    }
    if (!mode) return counters(adapter.Get(), "idle");
    return counters(adapter.Get(), "before") && render(adapter.Get(), std::strcmp(mode, "exit") == 0)
           && counters(adapter.Get(), "released");
}

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 2 || (argc == 2 && std::strcmp(argv[1], "release") && std::strcmp(argv[1], "exit"))) {
        std::fputs("Usage: exit-verify [release|exit]\n", stderr);
        return 2;
    }
    return run(argc == 2 ? argv[1] : nullptr) ? 0 : 1;
}
