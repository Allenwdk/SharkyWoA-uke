// SPDX-License-Identifier: AGPL-3.0-or-later
// Exercise WDDM queue retirement and readback through the real D3D12 UMD.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

using Microsoft::WRL::ComPtr;

#define CHECK(call) do { const HRESULT result = (call); if (FAILED(result)) { \
    std::printf("%s failed 0x%08lx\n", #call, static_cast<unsigned long>(result)); \
    return 1; } } while (0)

static constexpr size_t size = 256 * 1024;
static constexpr unsigned rounds = 12;

static HRESULT make_buffer(ID3D12Device *device, D3D12_HEAP_TYPE heap_type,
                           D3D12_RESOURCE_STATES initial, ID3D12Resource **resource)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heap_type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                          initial, nullptr, IID_PPV_ARGS(resource));
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    for (UINT i = 0; ; ++i) {
        const HRESULT hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) {
            std::puts("Adreno 732 adapter missing");
            return 1;
        }
        CHECK(hr);
        CHECK(adapter->GetDesc1(&desc));
        if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && std::wcsstr(desc.Description, L"732")) break;
        adapter.Reset();
    }
    std::printf("adapter=%ls vendor=%04x device=%08x\n", desc.Description, desc.VendorId, desc.DeviceId);
    ComPtr<ID3D12Device> device;
    CHECK(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> upload, gpu, readback;
    ComPtr<ID3D12Fence> fence;
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    CHECK(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
    CHECK(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)));
    CHECK(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    CHECK(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    CHECK(make_buffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(make_buffer(device.Get(), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, &gpu));
    CHECK(make_buffer(device.Get(), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    struct Completion {
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ~Completion() { if (event) CloseHandle(event); }
    } completion;
    if (!completion.event) {
        std::printf("CreateEvent failed %lu\n", GetLastError());
        return 1;
    }
    std::vector<uint32_t> pattern(size / sizeof(uint32_t));
    D3D12_RANGE none{0, 0}, whole{0, size};
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = gpu.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    for (unsigned round = 1; round <= rounds; ++round) {
        if (round > 1) {
            CHECK(allocator->Reset());
            CHECK(list->Reset(allocator.Get(), nullptr));
        }
        for (unsigned i = 0; i < pattern.size(); ++i)
            pattern[i] = (i * 0x9e3779b9u) ^ (round * 0x7f4a7c15u);
        void *ptr = nullptr;
        CHECK(upload->Map(0, &none, &ptr));
        std::memcpy(ptr, pattern.data(), size);
        upload->Unmap(0, &whole);
        list->CopyBufferRegion(gpu.Get(), 0, upload.Get(), 0, size);
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &barrier);
        list->CopyBufferRegion(readback.Get(), 0, gpu.Get(), 0, size);
        CHECK(list->Close());
        ID3D12CommandList *execute[] = {list.Get()};
        queue->ExecuteCommandLists(1, execute);
        CHECK(queue->Signal(fence.Get(), round));
        CHECK(fence->SetEventOnCompletion(round, completion.event));
        DWORD wait = WaitForSingleObject(completion.event, 5000);
        UINT64 done = fence->GetCompletedValue();
        if (wait != WAIT_OBJECT_0 || done != round) {
            std::printf("round=%u wait=%lu fence=%llu reason=0x%08lx\n",
                        round, wait, done, static_cast<unsigned long>(device->GetDeviceRemovedReason()));
            return 1;
        }
        CHECK(readback->Map(0, &whole, &ptr));
        const bool match = std::memcmp(ptr, pattern.data(), size) == 0;
        readback->Unmap(0, &none);
        if (!match) {
            std::printf("readback mismatch at round %u\n", round);
            return 1;
        }
    }
    CHECK(device->GetDeviceRemovedReason());
    std::printf("D3D12_COPY=PASS bytes=%zu fence=%u\n", size * rounds, rounds);
    return 0;
}
