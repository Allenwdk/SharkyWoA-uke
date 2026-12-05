/*
 * test_d3d12_umd_mock.cpp - Deterministic WDDM D3D12 UMD Behavioral State-Machine Test Harness
 *
 * Compiled & linked directly against ../umd/d3d12/adreno740_d3d12umd.cpp with ZERO GPU required.
 * Provides complete extern "C" mocks for every ABI function in ../umd/d3d12/a740_d12_vkd3d.h
 * plus mock WDDM runtime callbacks (D3D12DDI_CORELAYER_DEVICECALLBACKS_0022,
 * D3DDDI_DEVICECALLBACKS, D3DDDI_ADAPTERCALLBACKS) to verify the D3D12 UMD DDI state machine
 * natively on Windows CI.
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define D3D12DDI_MINOR_HEADER_VERSION 2
#define NTDDI_VERSION               0x0A00000C
#define _WIN32_WINNT                0x0A00
#define WINVER                      0x0A00
#define __in
#define __out
#define __inout
#define __in_opt
#define __out_opt
#define __inout_opt

#include <windows.h>
typedef LONG NTSTATUS;
#ifndef _Return_type_success_
#define _Return_type_success_(x)
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <d3d10umddi.h>
#include <d3d12umddi.h>

#include "../kmd/src/adreno740_escape.h"
#include "../umd/d3d12/a740_d12_vkd3d.h"

#ifndef TOPAZGPU_ALLOC_F_D3D12
#define TOPAZGPU_ALLOC_F_D3D12 0x2
#endif

#ifndef E_PENDING
#define E_PENDING ((HRESULT)0x8000000AL)
#endif

#ifndef D3D12_ERROR_ADAPTER_NOT_FOUND
#define D3D12_ERROR_ADAPTER_NOT_FOUND       ((HRESULT)0x887E0001L)
#endif

#ifndef D3D12_ERROR_DRIVER_VERSION_MISMATCH
#define D3D12_ERROR_DRIVER_VERSION_MISMATCH ((HRESULT)0x887E0002L)
#endif

/* Direct link into ../umd/d3d12/adreno740_d3d12umd.cpp */
extern "C" HRESULT APIENTRY OpenAdapter12(D3D12DDIARG_OPENADAPTER *pOpen);

/* ============================================================================
 * Minimal Deterministic Test Assertion Framework
 * ============================================================================ */

static int g_TestsRun = 0;
static int g_ChecksPassed = 0;

static void TestFail(const char *file, int line, const char *expr,
                     unsigned long long lhs, unsigned long long rhs, bool hasVals)
{
    if (hasVals) {
        fprintf(stderr, "FAIL [%s:%d]: %s (lhs=0x%llx (%llu), rhs=0x%llx (%llu))\n",
                file, line, expr, lhs, lhs, rhs, rhs);
    } else {
        fprintf(stderr, "FAIL [%s:%d]: %s\n", file, line, expr);
    }
    fflush(stderr);
    exit(1);
}

#define TEST_ASSERT(cond) \
    do { \
        if (!(cond)) { \
            TestFail(__FILE__, __LINE__, #cond, 0ULL, 0ULL, false); \
        } \
        g_ChecksPassed++; \
    } while (0)

#define TEST_ASSERT_EQ(lhs, rhs) \
    do { \
        unsigned long long _l = (unsigned long long)(lhs); \
        unsigned long long _r = (unsigned long long)(rhs); \
        if (_l != _r) { \
            TestFail(__FILE__, __LINE__, #lhs " == " #rhs, _l, _r, true); \
        } \
        g_ChecksPassed++; \
    } while (0)

#define TEST_ASSERT_NE(lhs, rhs) \
    do { \
        unsigned long long _l = (unsigned long long)(lhs); \
        unsigned long long _r = (unsigned long long)(rhs); \
        if (_l == _r) { \
            TestFail(__FILE__, __LINE__, #lhs " != " #rhs, _l, _r, true); \
        } \
        g_ChecksPassed++; \
    } while (0)

/* ============================================================================
 * Mirror of vkd3d Format Support Bits Used by adreno740_d3d12umd.cpp
 * ============================================================================ */

static const uint32_t MOCK_FS1_BUFFER                   = 0x00000001u;
static const uint32_t MOCK_FS1_IA_VERTEX_BUFFER         = 0x00000002u;
static const uint32_t MOCK_FS1_SHADER_SAMPLE            = 0x00000200u;
static const uint32_t MOCK_FS1_RENDER_TARGET            = 0x00004000u;
static const uint32_t MOCK_FS1_BLENDABLE                = 0x00008000u;
static const uint32_t MOCK_FS1_DEPTH_STENCIL            = 0x00010000u;
static const uint32_t MOCK_FS1_DISPLAY                  = 0x00080000u;
static const uint32_t MOCK_FS1_MULTISAMPLE_RENDERTARGET = 0x00200000u;
static const uint32_t MOCK_FS1_MULTISAMPLE_LOAD         = 0x00400000u;
static const uint32_t MOCK_FS1_SHADER_GATHER            = 0x00800000u;
static const uint32_t MOCK_FS1_TYPED_UAV                = 0x02000000u;

static const uint32_t MOCK_FS2_UAV_TYPED_LOAD           = 0x00000040u;
static const uint32_t MOCK_FS2_OUTPUT_MERGER_LOGIC_OP   = 0x00000100u;
static const uint32_t MOCK_FS2_TILED                    = 0x00000200u;

/* ============================================================================
 * Concrete Mock Opaque Types for a740_d12_vkd3d.h
 * ============================================================================ */

struct A740Vkd3dDevice {
    uint32_t magic;
};

struct A740Vkd3dQueue {
    uint32_t clType;
    uint32_t executeCount;
};

struct A740Vkd3dAllocator {
    uint32_t clType;
    uint32_t resetCount;
};

struct A740Vkd3dCmdList {
    uint32_t clType;
    bool     closed;
};

struct A740Vkd3dHeap {
    A740D12HeapDesc desc;
    void           *cpuPtr;
};

struct A740Vkd3dResource {
    A740D12ResourceDesc desc;
    A740D12HeapDesc     heapDesc;
    A740Vkd3dHeap      *placedHeap;
    uint64_t            heapOffset;
    bool                isCommitted;
    bool                isPlaced;
    bool                isReserved;
    bool                isLinearExternal;
    uint32_t            gemName;
    uint32_t            rowPitch;
    uint64_t            totalSize;
    uint64_t            gpuVa;
    bool                cpuVisible;
    void               *cpuPtr;
    uint32_t            mapCount;
    uint32_t            unmapCount;
    uint32_t            flushCount;
};

struct A740Vkd3dDescHeap {
    uint32_t type;
    uint32_t numDescs;
    uint32_t shaderVisible;
    uint64_t cpuStart;
    uint64_t gpuStart;
};

struct A740Vkd3dRootSig {
    uint32_t numParameters;
};

struct A740Vkd3dPso {
    bool isCompute;
};

struct A740Vkd3dFence {
    CRITICAL_SECTION cs;
    uint64_t         completedValue;
    uint64_t         armedTarget;
    HANDLE           armedEvent;
};

struct A740Vkd3dQueryHeap {
    uint32_t type;
    uint32_t count;
};

struct A740Vkd3dCmdSig {
    uint32_t byteStride;
};

struct A740Vkd3dPipeLib {
    uint32_t storeCount;
};

/* ============================================================================
 * Recorded Mock State & Call Counters
 * ============================================================================ */

struct RecordedSoEntry {
    uint32_t stream;
    bool     hasSemanticName;
    char     semanticName[64];
    uint32_t semanticIndex;
    uint8_t  startComponent;
    uint8_t  componentCount;
    uint8_t  outputSlot;
};

struct MockState {
    CRITICAL_SECTION lock;
    bool             lockInit;

    /* Next synthetic handles */
    uint32_t         nextGemName;
    D3DKMT_HANDLE    nextKmtAlloc;
    D3DKMT_HANDLE    nextSyncObj;
    uint32_t         nextContextId;
    uint64_t         nextGpuVa;

    /* WDDM callback call counts & last captured args */
    uint32_t         createPagingQueueCalls;
    uint32_t         destroyPagingQueueCalls;
    D3DKMT_HANDLE    pagingQueueHandle;
    D3DKMT_HANDLE    pagingSyncObjHandle;
    D3DKMT_HANDLE    lastDestroyedPagingQueue;

    uint32_t         makeResidentCalls;
    D3DKMT_HANDLE    lastMakeResidentAlloc;
    bool             makeResidentReturnPendingOnce;
    UINT64           makeResidentPendingFenceVal;

    uint32_t         createSyncObj2Calls;
    uint32_t         destroySyncObjCalls;
    uint32_t         signalFromGpu2Calls;
    uint32_t         waitFromGpuCalls;
    uint32_t         signalFromCpuCalls;
    D3DKMT_HANDLE    lastSignalFromCpuObj;
    UINT64           lastSignalFromCpuVal;
    uint32_t         waitFromCpuCalls;
    D3DKMT_HANDLE    lastWaitFromCpuObj;
    UINT64           lastWaitFromCpuVal;

    uint32_t         createContextCalls;
    uint32_t         destroyContextCalls;
    uint32_t         escapeCalls;
    uint32_t         ktAllocateCalls;

    uint32_t         umAllocateCalls;
    HANDLE           lastUmAllocHResource;
    D3D12DDI_ALLOCATION_INFO_FLAGS_0022 lastUmAllocFlags;
    UINT             lastUmAllocPrivSize;
    struct topazgpu_alloc lastTopazAlloc;
    D3DKMT_HANDLE    lastUmAllocHandle;

    uint32_t         umDeallocateCalls;
    HANDLE           lastUmDeallocHResource;
    D3DKMT_HANDLE    lastUmDeallocHandle;

    uint32_t         setErrorCalls;
    HRESULT          lastDeviceError;
    uint32_t         setCmdListErrorCalls;
    HRESULT          lastCmdListError;
    D3D12DDI_HRTCOMMANDLIST lastCmdListErrorHandle;
    uint32_t         setCmdListDdiTableCalls;

    /* vkd3d mock call counts & captured arguments */
    uint32_t         deviceCreateCalls;
    uint32_t         deviceDestroyCalls;
    uint32_t         deviceQueryCapsCalls;
    uint32_t         deviceWaitIdleCalls;
    uint32_t         getResAllocInfoCalls;

    uint32_t         heapCreateCalls;
    uint32_t         heapDestroyCalls;
    A740D12HeapDesc  lastHeapDesc;
    A740Vkd3dHeap   *lastCreatedHeap;

    uint32_t         resCreateCommittedCalls;
    uint32_t         resCreatePlacedCalls;
    uint32_t         resCreateReservedCalls;
    uint32_t         resCreateLinearExternalCalls;
    uint32_t         resDestroyCalls;
    bool             failNextResCreatePlaced;
    A740Vkd3dHeap   *lastPlacedHeap;
    uint64_t         lastPlacedOffset;
    A740D12ResourceDesc lastPlacedDesc;
    uint32_t         lastLinearExtImportGem;
    A740D12ResourceDesc lastLinearExtDesc;
    A740Vkd3dResource *lastCreatedRes;

    uint32_t         resFlushCpuWritesCalls;
    A740Vkd3dResource *lastFlushedRes;
    uint32_t         resGetSubresourceLayoutCalls;
    uint32_t         lastSubresourceQueried;

    uint32_t         graphicsPsoCreateCalls;
    uint32_t         computePsoCreateCalls;
    A740D12GraphicsPsoDesc lastGfxPsoDesc;
    RecordedSoEntry  lastSoEntries[8];
    uint32_t         lastSoNumEntries;
    uint32_t         lastSoStrides[4];
    uint32_t         lastSoNumStrides;

    HRESULT          nextPipeLibCreateHr;
    HRESULT          nextPipeLibLoadHr;
    uint32_t         pipeLibCreateCalls;
    uint32_t         pipeLibLoadGfxCalls;
    uint32_t         pipeLibLoadCmpCalls;
    uint32_t         pipeLibStoreCalls;
    uint32_t         pipeLibSerializeCalls;
    uint16_t         lastPipeLibLoadName[16];

    uint32_t         queueCreateCalls;
    uint32_t         queueDestroyCalls;
    uint32_t         queueExecuteCalls;
    uint32_t         queueSignalSyncCalls;
    uint32_t         queueSignalAsyncCalls;
    uint32_t         queueWaitAsyncCalls;
    uint32_t         fenceSignalCpuCalls;
    uint32_t         fenceSetEventCalls;
    bool             holdAsyncSignal;
    A740Vkd3dFence  *heldFence;
    uint64_t         heldVal;

    uint32_t         cmdSetPsoCalls;
    A740Vkd3dPso    *lastCmdSetPsoArg;
    uint32_t         cmdClearRootArgumentsCalls;
    uint32_t         cmdDrawCalls;
    uint32_t         cmdDispatchCalls;
    uint32_t         cmdCopyResourceCalls;
    A740Vkd3dResource *lastCopyResDst;
    A740Vkd3dResource *lastCopyResSrc;
    uint32_t         cmdCopyTexRegionCalls;
    uint32_t         cmdResourceBarrierCalls;
};

static MockState g_Mock;

static void MockInit(void)
{
    memset(&g_Mock, 0, sizeof(g_Mock));
    InitializeCriticalSection(&g_Mock.lock);
    g_Mock.lockInit       = true;
    g_Mock.nextGemName    = 0x100u;
    g_Mock.nextKmtAlloc   = 0xA000u;
    g_Mock.nextSyncObj    = 0xB000u;
    g_Mock.nextContextId  = 0xC000u;
    g_Mock.nextGpuVa      = 0x0000002000000000ULL;
    g_Mock.nextPipeLibCreateHr = S_OK;
    g_Mock.nextPipeLibLoadHr   = S_OK;
    g_Mock.lastDeviceError     = S_OK;
    g_Mock.lastCmdListError    = S_OK;
}

static void MockShutdown(void)
{
    if (g_Mock.lockInit) {
        DeleteCriticalSection(&g_Mock.lock);
        g_Mock.lockInit = false;
    }
}

/* ============================================================================
 * Mock WDDM Runtime Callbacks (UM + KT)
 * ============================================================================ */

static VOID APIENTRY MockSetErrorCb(D3D10DDI_HRTDEVICE hRTDev, HRESULT hr)
{
    (void)hRTDev;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.setErrorCalls++;
    g_Mock.lastDeviceError = hr;
    LeaveCriticalSection(&g_Mock.lock);
}

static VOID APIENTRY MockSetCommandListErrorCb(D3D12DDI_HRTCOMMANDLIST hRTCl, HRESULT hr)
{
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.setCmdListErrorCalls++;
    g_Mock.lastCmdListError       = hr;
    g_Mock.lastCmdListErrorHandle = hRTCl;
    LeaveCriticalSection(&g_Mock.lock);
}

static VOID APIENTRY MockSetCommandListDDITableCb(D3D12DDI_HRTCOMMANDLIST hRTCl, D3D12DDI_HRTTABLE hRTTable)
{
    (void)hRTCl;
    (void)hRTTable;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.setCmdListDdiTableCalls++;
    LeaveCriticalSection(&g_Mock.lock);
}

static HRESULT APIENTRY MockCreateContextCb(D3D12DDI_HRTCOMMANDQUEUE hRTQueue, D3DDDICB_CREATECONTEXT *pData)
{
    (void)hRTQueue;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.createContextCalls++;
    uint32_t id = g_Mock.nextContextId++;
    LeaveCriticalSection(&g_Mock.lock);
    pData->hContext = (HANDLE)(uintptr_t)id;
    return S_OK;
}

static HRESULT APIENTRY MockDestroyContextCb(D3D12DDI_HRTCOMMANDQUEUE hRTQueue, const D3DDDICB_DESTROYCONTEXT *pData)
{
    (void)hRTQueue;
    (void)pData;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.destroyContextCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockUmAllocateCb(D3D12DDI_HRTDEVICE hRTDev, D3D12DDICB_ALLOCATE_0022 *pData)
{
    (void)hRTDev;
    if (!pData || pData->NumAllocations == 0 || !pData->pAllocationInfo)
        return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.umAllocateCalls++;
    g_Mock.lastUmAllocHResource = pData->hResource;
    for (UINT i = 0; i < pData->NumAllocations; i++) {
        D3DKMT_HANDLE h = g_Mock.nextKmtAlloc++;
        pData->pAllocationInfo[i].hAllocation = h;
        g_Mock.lastUmAllocHandle   = h;
        g_Mock.lastUmAllocFlags    = pData->pAllocationInfo[i].Flags;
        g_Mock.lastUmAllocPrivSize = pData->pAllocationInfo[i].PrivateDriverDataSize;
        if (pData->pAllocationInfo[i].pPrivateDriverData &&
            pData->pAllocationInfo[i].PrivateDriverDataSize >= sizeof(struct topazgpu_alloc)) {
            memcpy(&g_Mock.lastTopazAlloc,
                   pData->pAllocationInfo[i].pPrivateDriverData,
                   sizeof(struct topazgpu_alloc));
        } else {
            memset(&g_Mock.lastTopazAlloc, 0, sizeof(g_Mock.lastTopazAlloc));
        }
    }
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockUmDeallocateCb(D3D12DDI_HRTDEVICE hRTDev, CONST D3D12DDICB_DEALLOCATE_0022 *pData)
{
    (void)hRTDev;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.umDeallocateCalls++;
    g_Mock.lastUmDeallocHResource = pData->hResource;
    g_Mock.lastUmDeallocHandle    = (pData->NumAllocations > 0 && pData->HandleList) ? pData->HandleList[0] : 0u;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockCreatePagingQueueCb(HANDLE hDevice, D3DDDICB_CREATEPAGINGQUEUE *pData)
{
    (void)hDevice;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.createPagingQueueCalls++;
    g_Mock.pagingQueueHandle   = 0x5001u;
    g_Mock.pagingSyncObjHandle = 0x5002u;
    pData->hPagingQueue = g_Mock.pagingQueueHandle;
    pData->hSyncObject  = g_Mock.pagingSyncObjHandle;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockDestroyPagingQueueCb(HANDLE hDevice, const D3DDDI_DESTROYPAGINGQUEUE *pData)
{
    (void)hDevice;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.destroyPagingQueueCalls++;
    g_Mock.lastDestroyedPagingQueue = pData->hPagingQueue;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockMakeResidentCb(HANDLE hDevice, D3DDDI_MAKERESIDENT *pData)
{
    (void)hDevice;
    if (!pData || pData->NumAllocations == 0 || !pData->AllocationList)
        return E_INVALIDARG;
    HRESULT hr = S_OK;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.makeResidentCalls++;
    g_Mock.lastMakeResidentAlloc = pData->AllocationList[0];
    if (g_Mock.makeResidentReturnPendingOnce) {
        g_Mock.makeResidentReturnPendingOnce = false;
        pData->PagingFenceValue = g_Mock.makeResidentPendingFenceVal
            ? g_Mock.makeResidentPendingFenceVal
            : 0x42ULL;
        hr = E_PENDING;
    }
    LeaveCriticalSection(&g_Mock.lock);
    return hr;
}

static HRESULT APIENTRY MockCreateSyncObj2Cb(HANDLE hDevice, D3DDDICB_CREATESYNCHRONIZATIONOBJECT2 *pData)
{
    (void)hDevice;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.createSyncObj2Calls++;
    pData->hSyncObject = g_Mock.nextSyncObj++;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockDestroySyncObjCb(HANDLE hDevice, CONST D3DDDICB_DESTROYSYNCHRONIZATIONOBJECT *pData)
{
    (void)hDevice;
    (void)pData;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.destroySyncObjCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockSignalSyncFromGpu2Cb(HANDLE hDevice, CONST D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 *pData)
{
    (void)hDevice;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.signalFromGpu2Calls++;
    LeaveCriticalSection(&g_Mock.lock);
    if (pData->Flags.EnqueueCpuEvent && pData->CpuEventHandle) {
        SetEvent(pData->CpuEventHandle);
    }
    return S_OK;
}

static HRESULT APIENTRY MockWaitSyncFromGpuCb(HANDLE hDevice, CONST D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMGPU *pData)
{
    (void)hDevice;
    (void)pData;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.waitFromGpuCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockSignalSyncFromCpuCb(HANDLE hDevice, CONST D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMCPU *pData)
{
    (void)hDevice;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.signalFromCpuCalls++;
    if (pData->ObjectCount > 0 && pData->ObjectHandleArray && pData->FenceValueArray) {
        g_Mock.lastSignalFromCpuObj = pData->ObjectHandleArray[0];
        g_Mock.lastSignalFromCpuVal = pData->FenceValueArray[0];
    }
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockWaitSyncFromCpuCb(HANDLE hDevice, CONST D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *pData)
{
    (void)hDevice;
    if (!pData) return E_INVALIDARG;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.waitFromCpuCalls++;
    if (pData->ObjectCount > 0 && pData->ObjectHandleArray && pData->FenceValueArray) {
        g_Mock.lastWaitFromCpuObj = pData->ObjectHandleArray[0];
        g_Mock.lastWaitFromCpuVal = pData->FenceValueArray[0];
    }
    LeaveCriticalSection(&g_Mock.lock);
    return S_OK;
}

static HRESULT APIENTRY MockEscapeCb(HANDLE hAdapter, CONST D3DDDICB_ESCAPE *pData)
{
    (void)hAdapter;
    (void)pData;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.escapeCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    return E_NOTIMPL;
}

static HRESULT APIENTRY MockKtAllocateCb(HANDLE hDevice, D3DDDICB_ALLOCATE *pData)
{
    (void)hDevice;
    (void)pData;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.ktAllocateCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    return E_NOTIMPL;
}

/* ============================================================================
 * Complete extern "C" Mock Implementations of ../umd/d3d12/a740_d12_vkd3d.h
 * ============================================================================ */

extern "C" {

/* --- Device lifecycle & capabilities --- */

A740Vkd3dDevice *A740Vkd3dDeviceCreate(void)
{
    g_Mock.deviceCreateCalls++;
    A740Vkd3dDevice *d = (A740Vkd3dDevice *)calloc(1, sizeof(*d));
    if (d) d->magic = 0xD3127400u;
    return d;
}

void A740Vkd3dDeviceDestroy(A740Vkd3dDevice *dev)
{
    g_Mock.deviceDestroyCalls++;
    free(dev);
}

void A740Vkd3dDeviceQueryCaps(A740Vkd3dDevice *dev, A740D12CapsInfo *out)
{
    (void)dev;
    g_Mock.deviceQueryCapsCalls++;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->maxFeatureLevel          = 0xc100u;
    out->highestShaderModel       = 0x65u;
    out->resourceBindingTier      = 3u;
    out->resourceHeapTier         = 2u;
    out->tiledResourcesTier       = 2u;
    out->conservativeRasterTier   = 2u;
    out->programmableSamplePosTier = 1u;
    out->viewInstancingTier       = 3u;
    out->outputMergerLogicOp      = 1u;
    out->typedUavLoadAdditional   = 1u;
    out->depthBoundsTest          = 1u;
    out->waveOps                  = 1u;
    out->waveLaneMin              = 64u;
    out->waveLaneMax              = 128u;
    out->totalLaneCount           = 1536u;
}

/* Mimic upstream vkd3d-proton format support quirks intentionally so UMD fixups are proven:
 * - NO RENDER_TARGET / DEPTH_STENCIL / MULTISAMPLE_RENDERTARGET on *_TYPELESS formats
 * - NO DISPLAY on B8G8R8X8_UNORM / B8G8R8X8_UNORM_SRGB
 * - 0 / 0 on R10G10B10_XR_BIAS_A2_UNORM */
int A740Vkd3dCheckFormatSupport(A740Vkd3dDevice *dev, uint32_t dxgiFormat,
                                uint32_t *outSupport1, uint32_t *outSupport2)
{
    (void)dev;
    if (!outSupport1 || !outSupport2) return -1;
    uint32_t s1 = 0u, s2 = 0u;

    switch ((DXGI_FORMAT)dxgiFormat) {
    /* Typeless formats: upstream vkd3d-proton omits RT/DS/MULTISAMPLE_RENDERTARGET */
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R16G16_TYPELESS:
    case DXGI_FORMAT_R8G8_TYPELESS:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R8_TYPELESS:
        s1 = MOCK_FS1_BUFFER | MOCK_FS1_SHADER_SAMPLE;
        s2 = 0u;
        break;

    /* Depth/stencil plane SRV formats */
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
    case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
    case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        s1 = MOCK_FS1_SHADER_SAMPLE | MOCK_FS1_MULTISAMPLE_LOAD |
             MOCK_FS1_SHADER_GATHER | MOCK_FS1_MULTISAMPLE_RENDERTARGET;
        s2 = 0u;
        break;

    /* Typed color formats with full RT + MSAA + DISPLAY */
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        s1 = MOCK_FS1_BUFFER | MOCK_FS1_IA_VERTEX_BUFFER | MOCK_FS1_SHADER_SAMPLE |
             MOCK_FS1_RENDER_TARGET | MOCK_FS1_BLENDABLE | MOCK_FS1_DISPLAY |
             MOCK_FS1_MULTISAMPLE_RENDERTARGET | MOCK_FS1_MULTISAMPLE_LOAD |
             MOCK_FS1_SHADER_GATHER | MOCK_FS1_TYPED_UAV;
        s2 = MOCK_FS2_UAV_TYPED_LOAD | MOCK_FS2_OUTPUT_MERGER_LOGIC_OP | MOCK_FS2_TILED;
        break;

    /* B8G8R8X8_UNORM / SRGB: upstream vkd3d-proton omits DISPLAY */
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        s1 = MOCK_FS1_SHADER_SAMPLE | MOCK_FS1_RENDER_TARGET | MOCK_FS1_BLENDABLE |
             MOCK_FS1_MULTISAMPLE_RENDERTARGET | MOCK_FS1_MULTISAMPLE_LOAD | MOCK_FS1_SHADER_GATHER;
        s2 = MOCK_FS2_TILED;
        break;

    /* Depth/stencil typed formats */
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_D16_UNORM:
        s1 = MOCK_FS1_DEPTH_STENCIL | MOCK_FS1_MULTISAMPLE_RENDERTARGET;
        s2 = MOCK_FS2_TILED;
        break;

    /* Unsupported XR_BIAS format */
    case DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM:
        s1 = 0u;
        s2 = 0u;
        break;

    default:
        s1 = MOCK_FS1_BUFFER | MOCK_FS1_SHADER_SAMPLE;
        s2 = 0u;
        break;
    }

    *outSupport1 = s1;
    *outSupport2 = s2;
    return 0;
}

int A740Vkd3dCheckMsaaQualityLevels(A740Vkd3dDevice *dev, uint32_t dxgiFormat,
                                    uint32_t sampleCount, uint32_t flags,
                                    uint32_t *outNumQualityLevels)
{
    (void)dev;
    (void)flags;
    if (!outNumQualityLevels) return -1;
    *outNumQualityLevels = 0u;

    /* Upstream vkd3d-proton returns 0 for typeless formats; UMD must map via A740CanonicalTypedFormat */
    uint32_t s1 = 0u, s2 = 0u;
    if (A740Vkd3dCheckFormatSupport(dev, dxgiFormat, &s1, &s2) != 0)
        return -1;
    if (sampleCount == 1u && (s1 != 0u || s2 != 0u)) {
        *outNumQualityLevels = 1u;
        return 0;
    }
    if ((sampleCount == 2u || sampleCount == 4u) && (s1 & MOCK_FS1_MULTISAMPLE_RENDERTARGET)) {
        *outNumQualityLevels = 1u;
        return 0;
    }
    return 0;
}

void A740Vkd3dDeviceGetResAllocInfo(A740Vkd3dDevice *dev, const A740D12ResourceDesc *desc,
                                    uint64_t *outSize, uint64_t *outAlign)
{
    (void)dev;
    g_Mock.getResAllocInfoCalls++;
    uint64_t sz = 65536ULL;
    uint64_t align = 65536ULL;
    if (desc) {
        if (desc->dimension == 1u) {
            sz = desc->width ? ((desc->width + 255ULL) & ~255ULL) : 4096ULL;
            align = 65536ULL;
        } else {
            uint64_t pitch = ((desc->width * 4ULL) + 255ULL) & ~255ULL;
            uint64_t h = desc->height ? desc->height : 1ULL;
            uint64_t d = desc->depthOrArray ? desc->depthOrArray : 1ULL;
            sz = ((pitch * h * d) + 4095ULL) & ~4095ULL;
            align = (desc->alignment == 4096ULL && sz <= 65536ULL) ? 4096ULL : 65536ULL;
        }
    }
    if (outSize)  *outSize  = sz;
    if (outAlign) *outAlign = align;
}

void A740Vkd3dResGetAllocInfo(A740Vkd3dDevice *dev, A740Vkd3dResource *res,
                              uint64_t *outSize, uint64_t *outAlign)
{
    (void)dev;
    if (outSize)  *outSize  = (res && res->totalSize) ? res->totalSize : 65536ULL;
    if (outAlign) *outAlign = 65536ULL;
}

/* --- Queues, allocators, command lists, fences --- */

A740Vkd3dQueue *A740Vkd3dQueueCreate(A740Vkd3dDevice *dev, uint32_t clType)
{
    (void)dev;
    g_Mock.queueCreateCalls++;
    A740Vkd3dQueue *q = (A740Vkd3dQueue *)calloc(1, sizeof(*q));
    if (q) q->clType = clType;
    return q;
}

void A740Vkd3dQueueDestroy(A740Vkd3dQueue *q)
{
    g_Mock.queueDestroyCalls++;
    free(q);
}

void A740Vkd3dQueueExecute(A740Vkd3dQueue *q, uint32_t count, A740Vkd3dCmdList **lists)
{
    (void)count;
    (void)lists;
    g_Mock.queueExecuteCalls++;
    if (q) q->executeCount++;
}

void A740Vkd3dQueueSignal(A740Vkd3dQueue *q, A740Vkd3dFence *f, uint64_t val, int hasReadbackHeaps)
{
    (void)q;
    (void)hasReadbackHeaps;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.queueSignalSyncCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    (void)A740Vkd3dFenceSignalCpu(f, val);
}

void A740Vkd3dQueueWait(A740Vkd3dQueue *q, A740Vkd3dFence *f, uint64_t val)
{
    (void)q;
    (void)f;
    (void)val;
}

int A740Vkd3dQueueSignalAsync(A740Vkd3dQueue *q, A740Vkd3dFence *f, uint64_t val)
{
    (void)q;
    bool hold = false;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.queueSignalAsyncCalls++;
    hold = g_Mock.holdAsyncSignal;
    if (hold) {
        g_Mock.heldFence = f;
        g_Mock.heldVal   = val;
    }
    LeaveCriticalSection(&g_Mock.lock);
    if (f && !hold) {
        EnterCriticalSection(&f->cs);
        if (val > f->completedValue)
            f->completedValue = val;
        if (f->armedEvent && f->completedValue >= f->armedTarget) {
            HANDLE ev = f->armedEvent;
            f->armedEvent = NULL;
            SetEvent(ev);
        }
        LeaveCriticalSection(&f->cs);
    }
    return 0;
}

int A740Vkd3dQueueWaitAsync(A740Vkd3dQueue *q, A740Vkd3dFence *f, uint64_t val)
{
    (void)q;
    (void)f;
    (void)val;
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.queueWaitAsyncCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    return 0;
}

void A740Vkd3dQueueUpdateTileMappings(A740Vkd3dQueue *q, A740Vkd3dResource *res,
                                      uint32_t numRegions, const A740D12TileCoord *coords,
                                      const A740D12TileRegionSize *sizes, A740Vkd3dHeap *heap,
                                      uint32_t numRanges, const uint32_t *rangeFlags,
                                      const uint32_t *heapOffsets, const uint32_t *tileCounts,
                                      uint32_t flags)
{
    (void)q; (void)res; (void)numRegions; (void)coords; (void)sizes;
    (void)heap; (void)numRanges; (void)rangeFlags; (void)heapOffsets;
    (void)tileCounts; (void)flags;
}

void A740Vkd3dQueueCopyTileMappings(A740Vkd3dQueue *q, A740Vkd3dResource *dst,
                                    const A740D12TileCoord *dstCoord, A740Vkd3dResource *src,
                                    const A740D12TileCoord *srcCoord, const A740D12TileRegionSize *size,
                                    uint32_t flags)
{
    (void)q; (void)dst; (void)dstCoord; (void)src; (void)srcCoord; (void)size; (void)flags;
}

A740Vkd3dAllocator *A740Vkd3dAllocatorCreate(A740Vkd3dDevice *dev, uint32_t clType)
{
    (void)dev;
    A740Vkd3dAllocator *a = (A740Vkd3dAllocator *)calloc(1, sizeof(*a));
    if (a) a->clType = clType;
    return a;
}

void A740Vkd3dAllocatorDestroy(A740Vkd3dAllocator *a)
{
    free(a);
}

void A740Vkd3dAllocatorReset(A740Vkd3dDevice *dev, A740Vkd3dAllocator *a)
{
    (void)dev;
    if (a) a->resetCount++;
}

A740Vkd3dCmdList *A740Vkd3dCmdListCreate(A740Vkd3dDevice *dev, uint32_t clType)
{
    (void)dev;
    A740Vkd3dCmdList *cl = (A740Vkd3dCmdList *)calloc(1, sizeof(*cl));
    if (cl) {
        cl->clType = clType;
        cl->closed = true;
    }
    return cl;
}

void A740Vkd3dCmdListDestroy(A740Vkd3dCmdList *cl)
{
    free(cl);
}

int A740Vkd3dCmdListReset(A740Vkd3dCmdList *cl, A740Vkd3dAllocator *alloc, A740Vkd3dPso *pso)
{
    (void)alloc;
    (void)pso;
    if (!cl) return -1;
    cl->closed = false;
    return 0;
}

int A740Vkd3dCmdListClose(A740Vkd3dCmdList *cl)
{
    if (!cl) return -1;
    cl->closed = true;
    return 0;
}

A740Vkd3dFence *A740Vkd3dFenceCreate(A740Vkd3dDevice *dev, uint64_t initialVal)
{
    (void)dev;
    A740Vkd3dFence *f = (A740Vkd3dFence *)calloc(1, sizeof(*f));
    if (f) {
        InitializeCriticalSection(&f->cs);
        f->completedValue = initialVal;
    }
    return f;
}

void A740Vkd3dFenceDestroy(A740Vkd3dFence *f)
{
    if (!f) return;
    DeleteCriticalSection(&f->cs);
    free(f);
}

void A740Vkd3dFenceWaitCpu(A740Vkd3dFence *f, uint64_t val)
{
    (void)f;
    (void)val;
}

uint64_t A740Vkd3dFenceGetCompletedValue(A740Vkd3dFence *f)
{
    if (!f) return 0ULL;
    EnterCriticalSection(&f->cs);
    uint64_t v = f->completedValue;
    LeaveCriticalSection(&f->cs);
    return v;
}

int A740Vkd3dFenceSignalCpu(A740Vkd3dFence *f, uint64_t val)
{
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.fenceSignalCpuCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    if (!f) return -1;
    EnterCriticalSection(&f->cs);
    if (val > f->completedValue)
        f->completedValue = val;
    if (f->armedEvent && f->completedValue >= f->armedTarget) {
        HANDLE ev = f->armedEvent;
        f->armedEvent = NULL;
        SetEvent(ev);
    }
    LeaveCriticalSection(&f->cs);
    return 0;
}

int A740Vkd3dFenceSetEvent(A740Vkd3dFence *f, uint64_t val, void *win32Event)
{
    EnterCriticalSection(&g_Mock.lock);
    g_Mock.fenceSetEventCalls++;
    LeaveCriticalSection(&g_Mock.lock);
    if (!f || !win32Event) return -1;
    EnterCriticalSection(&f->cs);
    if (f->completedValue >= val) {
        SetEvent((HANDLE)win32Event);
    } else {
        f->armedTarget = val;
        f->armedEvent  = (HANDLE)win32Event;
    }
    LeaveCriticalSection(&f->cs);
    return 0;
}

void A740Vkd3dDeviceWaitIdle(A740Vkd3dDevice *dev)
{
    (void)dev;
    g_Mock.deviceWaitIdleCalls++;
}

/* --- Heaps, resources, primary zero-copy scanout buffer --- */

A740Vkd3dHeap *A740Vkd3dHeapCreate(A740Vkd3dDevice *dev, const A740D12HeapDesc *desc)
{
    (void)dev;
    g_Mock.heapCreateCalls++;
    if (desc) g_Mock.lastHeapDesc = *desc;
    A740Vkd3dHeap *hp = (A740Vkd3dHeap *)calloc(1, sizeof(*hp));
    if (!hp) return NULL;
    if (desc) hp->desc = *desc;
    if (desc && desc->ddiCpuPageProperty >= 2u) {
        hp->cpuPtr = calloc(1, 4096);
    }
    g_Mock.lastCreatedHeap = hp;
    return hp;
}

void A740Vkd3dHeapDestroy(A740Vkd3dHeap *hp)
{
    g_Mock.heapDestroyCalls++;
    if (!hp) return;
    free(hp->cpuPtr);
    free(hp);
}

void *A740Vkd3dHeapGetCpuPtr(A740Vkd3dHeap *hp)
{
    return hp ? hp->cpuPtr : NULL;
}

static A740Vkd3dResource *MockAllocResource(const A740D12ResourceDesc *resDesc, bool cpuVisible)
{
    A740Vkd3dResource *r = (A740Vkd3dResource *)calloc(1, sizeof(*r));
    if (!r) return NULL;
    if (resDesc) r->desc = *resDesc;
    r->gpuVa = g_Mock.nextGpuVa;
    g_Mock.nextGpuVa += 0x10000ULL;
    if (resDesc && resDesc->dimension == 1u) {
        r->rowPitch  = (uint32_t)resDesc->width;
        r->totalSize = (resDesc->width + 4095ULL) & ~4095ULL;
    } else if (resDesc) {
        uint32_t pitch = (uint32_t)(((resDesc->width * 4ULL) + 255ULL) & ~255ULL);
        uint32_t h = resDesc->height ? resDesc->height : 1u;
        uint32_t d = resDesc->depthOrArray ? resDesc->depthOrArray : 1u;
        r->rowPitch  = pitch;
        r->totalSize = (((uint64_t)pitch * h * d) + 4095ULL) & ~4095ULL;
    }
    r->cpuVisible = cpuVisible;
    if (cpuVisible) {
        r->cpuPtr = calloc(1, 4096);
    }
    g_Mock.lastCreatedRes = r;
    return r;
}

A740Vkd3dResource *A740Vkd3dResCreateCommitted(A740Vkd3dDevice *dev, const A740D12HeapDesc *hpDesc,
                                              const A740D12ResourceDesc *resDesc,
                                              const A740D12ClearValue *clearVal)
{
    (void)dev;
    (void)clearVal;
    g_Mock.resCreateCommittedCalls++;
    bool cpuVis = (hpDesc && hpDesc->ddiCpuPageProperty >= 2u);
    A740Vkd3dResource *r = MockAllocResource(resDesc, cpuVis);
    if (r) {
        r->isCommitted = true;
        if (hpDesc) r->heapDesc = *hpDesc;
    }
    return r;
}

A740Vkd3dResource *A740Vkd3dResCreatePlaced(A740Vkd3dDevice *dev, A740Vkd3dHeap *hp, uint64_t heapOffset,
                                           const A740D12ResourceDesc *resDesc,
                                           const A740D12ClearValue *clearVal)
{
    (void)dev;
    (void)clearVal;
    g_Mock.resCreatePlacedCalls++;
    g_Mock.lastPlacedHeap   = hp;
    g_Mock.lastPlacedOffset = heapOffset;
    if (resDesc) g_Mock.lastPlacedDesc = *resDesc;
    if (g_Mock.failNextResCreatePlaced) {
        g_Mock.failNextResCreatePlaced = false;
        return NULL;
    }
    bool cpuVis = (hp && hp->desc.ddiCpuPageProperty >= 2u);
    A740Vkd3dResource *r = MockAllocResource(resDesc, cpuVis);
    if (r) {
        r->isPlaced   = true;
        r->placedHeap = hp;
        r->heapOffset = heapOffset;
    }
    return r;
}

A740Vkd3dResource *A740Vkd3dResCreateReserved(A740Vkd3dDevice *dev, const A740D12ResourceDesc *resDesc,
                                             const A740D12ClearValue *clearVal)
{
    (void)dev;
    (void)clearVal;
    g_Mock.resCreateReservedCalls++;
    A740Vkd3dResource *r = MockAllocResource(resDesc, false);
    if (r) r->isReserved = true;
    return r;
}

A740Vkd3dResource *A740Vkd3dResCreateLinearExternal(A740Vkd3dDevice *dev, const A740D12ResourceDesc *resDesc,
                                                    uint32_t importGemName, uint32_t *outGemName,
                                                    uint32_t *outRowPitch, uint64_t *outTotalSize,
                                                    uint32_t *outBoOffset)
{
    (void)dev;
    g_Mock.resCreateLinearExternalCalls++;
    g_Mock.lastLinearExtImportGem = importGemName;
    if (resDesc) g_Mock.lastLinearExtDesc = *resDesc;
    else         memset(&g_Mock.lastLinearExtDesc, 0, sizeof(g_Mock.lastLinearExtDesc));

    A740Vkd3dResource *r = MockAllocResource(resDesc, false);
    if (!r) return NULL;
    r->isLinearExternal = true;
    r->gemName = importGemName ? importGemName : g_Mock.nextGemName++;

    if (outGemName)   *outGemName   = r->gemName;
    if (outRowPitch)  *outRowPitch  = r->rowPitch ? r->rowPitch : 256u;
    if (outTotalSize) *outTotalSize = r->totalSize ? r->totalSize : 4096ULL;
    if (outBoOffset)  *outBoOffset  = 0u;
    return r;
}

void A740Vkd3dResDestroy(A740Vkd3dResource *res)
{
    g_Mock.resDestroyCalls++;
    if (!res) return;
    free(res->cpuPtr);
    free(res);
}

uint64_t A740Vkd3dResGetGpuVa(A740Vkd3dResource *res)
{
    return res ? res->gpuVa : 0ULL;
}

void *A740Vkd3dResGetCpuPtr(A740Vkd3dResource *res)
{
    return res ? res->cpuPtr : NULL;
}

int A740Vkd3dResMap(A740Vkd3dResource *res, uint32_t subresource, void **outPtr)
{
    (void)subresource;
    if (!res || !res->cpuVisible || !res->cpuPtr) return -1;
    res->mapCount++;
    if (outPtr) *outPtr = res->cpuPtr;
    return 0;
}

void A740Vkd3dResUnmap(A740Vkd3dResource *res, uint32_t subresource)
{
    (void)subresource;
    if (res) res->unmapCount++;
}

void *A740Vkd3dResAcquireCpuPtr(A740Vkd3dResource *res)
{
    return (res && res->cpuVisible) ? res->cpuPtr : NULL;
}

int A740Vkd3dResGetSubresourceLayout(A740Vkd3dResource *res, uint32_t subresource,
                                     uint64_t *outOffset, uint32_t *outRowPitch,
                                     uint32_t *outDepthPitch)
{
    g_Mock.resGetSubresourceLayoutCalls++;
    g_Mock.lastSubresourceQueried = subresource;
    if (!res) return -1;
    if (outOffset)     *outOffset     = 4096ULL * (uint64_t)subresource;
    if (outRowPitch)   *outRowPitch   = 1024u;
    if (outDepthPitch) *outDepthPitch = 1024u * 64u;
    return 0;
}

int A740Vkd3dResFlushCpuWrites(A740Vkd3dResource *res)
{
    g_Mock.resFlushCpuWritesCalls++;
    g_Mock.lastFlushedRes = res;
    if (res) res->flushCount++;
    return 0;
}

void A740Vkd3dResGetMipPacking(A740Vkd3dDevice *dev, A740Vkd3dResource *res,
                               uint32_t *outNumPackedMips,
                               uint32_t *outNumTilesForPackedMips)
{
    (void)dev;
    (void)res;
    if (outNumPackedMips)        *outNumPackedMips = 0u;
    if (outNumTilesForPackedMips) *outNumTilesForPackedMips = 0u;
}

int A740Vkd3dResAttachPrimaryScanout(A740Vkd3dDevice *dev, A740Vkd3dResource *res,
                                     uint32_t width, uint32_t height, uint32_t pitch,
                                     uint64_t totalBytes, uint64_t *outGpuIova, void **outCpuPtr)
{
    (void)dev; (void)res; (void)width; (void)height; (void)pitch; (void)totalBytes;
    if (outGpuIova) *outGpuIova = 0ULL;
    if (outCpuPtr)  *outCpuPtr  = NULL;
    return -1;
}

int A740Vkd3dPresentZeroCopy(A740Vkd3dDevice *dev, A740Vkd3dQueue *q, A740Vkd3dResource *src,
                             A740D12PresentDiag *outDiag)
{
    (void)dev; (void)q; (void)src;
    if (outDiag) memset(outDiag, 0, sizeof(*outDiag));
    return 0;
}

/* --- Descriptor heaps --- */

uint32_t A740Vkd3dGetDescIncrement(A740Vkd3dDevice *dev, uint32_t type)
{
    (void)dev;
    (void)type;
    return 32u;
}

A740Vkd3dDescHeap *A740Vkd3dDescHeapCreate(A740Vkd3dDevice *dev, uint32_t type, uint32_t numDescs,
                                          uint32_t shaderVisible, uint64_t *outCpuStart, uint64_t *outGpuStart)
{
    (void)dev;
    A740Vkd3dDescHeap *dh = (A740Vkd3dDescHeap *)calloc(1, sizeof(*dh));
    if (!dh) return NULL;
    dh->type          = type;
    dh->numDescs      = numDescs;
    dh->shaderVisible = shaderVisible;
    dh->cpuStart      = 0x00001000ULL + ((uint64_t)type << 16);
    dh->gpuStart      = shaderVisible ? (0x00010000ULL + ((uint64_t)type << 16)) : 0ULL;
    if (outCpuStart) *outCpuStart = dh->cpuStart;
    if (outGpuStart) *outGpuStart = dh->gpuStart;
    return dh;
}

void A740Vkd3dDescHeapDestroy(A740Vkd3dDescHeap *dh) { free(dh); }
void A740Vkd3dCreateCbv(A740Vkd3dDevice *dev, uint64_t gpuVa, uint32_t sizeBytes, uint64_t dstCpu) { (void)dev; (void)gpuVa; (void)sizeBytes; (void)dstCpu; }
void A740Vkd3dCreateSrv(A740Vkd3dDevice *dev, A740Vkd3dResource *res, const A740D12SrvDesc *desc, uint64_t dstCpu) { (void)dev; (void)res; (void)desc; (void)dstCpu; }
void A740Vkd3dCreateUav(A740Vkd3dDevice *dev, A740Vkd3dResource *res, const A740D12UavDesc *desc, uint64_t dstCpu) { (void)dev; (void)res; (void)desc; (void)dstCpu; }
void A740Vkd3dCreateRtv(A740Vkd3dDevice *dev, A740Vkd3dResource *res, const A740D12RtvDesc *desc, uint64_t dstCpu) { (void)dev; (void)res; (void)desc; (void)dstCpu; }
void A740Vkd3dCreateDsv(A740Vkd3dDevice *dev, A740Vkd3dResource *res, const A740D12DsvDesc *desc, uint64_t dstCpu) { (void)dev; (void)res; (void)desc; (void)dstCpu; }
void A740Vkd3dCreateSampler(A740Vkd3dDevice *dev, const A740D12SamplerDesc *desc, uint64_t dstCpu) { (void)dev; (void)desc; (void)dstCpu; }
void A740Vkd3dCreateSampler2(A740Vkd3dDevice *dev, const A740D12SamplerDesc2 *desc, uint64_t dstCpu) { (void)dev; (void)desc; (void)dstCpu; }
void A740Vkd3dCopyDescriptors(A740Vkd3dDevice *dev,
                              uint32_t numDst, const uint64_t *dstStarts, const uint32_t *dstSizes,
                              uint32_t numSrc, const uint64_t *srcStarts, const uint32_t *srcSizes,
                              uint32_t heapType)
{
    (void)dev; (void)numDst; (void)dstStarts; (void)dstSizes;
    (void)numSrc; (void)srcStarts; (void)srcSizes; (void)heapType;
}
void A740Vkd3dCopyDescriptorsSimple(A740Vkd3dDevice *dev, uint32_t count,
                                    uint64_t dstStart, uint64_t srcStart, uint32_t heapType)
{
    (void)dev; (void)count; (void)dstStart; (void)srcStart; (void)heapType;
}

/* --- Root signatures, PSOs, pipeline libraries, query heaps, command signatures --- */

A740Vkd3dRootSig *A740Vkd3dRootSigCreate(A740Vkd3dDevice *dev, const A740D12RootSigDesc *desc)
{
    (void)dev;
    A740Vkd3dRootSig *rs = (A740Vkd3dRootSig *)calloc(1, sizeof(*rs));
    if (rs && desc) rs->numParameters = desc->numParameters;
    return rs;
}

void A740Vkd3dRootSigDestroy(A740Vkd3dRootSig *rs) { free(rs); }

static void CaptureGfxPsoDesc(const A740D12GraphicsPsoDesc *desc)
{
    memset(&g_Mock.lastGfxPsoDesc, 0, sizeof(g_Mock.lastGfxPsoDesc));
    memset(g_Mock.lastSoEntries, 0, sizeof(g_Mock.lastSoEntries));
    memset(g_Mock.lastSoStrides, 0, sizeof(g_Mock.lastSoStrides));
    g_Mock.lastSoNumEntries = 0u;
    g_Mock.lastSoNumStrides = 0u;

    if (!desc) return;
    g_Mock.lastGfxPsoDesc = *desc;
    if (desc->so.entries && desc->so.numEntries > 0u) {
        uint32_t n = desc->so.numEntries;
        if (n > 8u) n = 8u;
        g_Mock.lastSoNumEntries = desc->so.numEntries;
        for (uint32_t i = 0; i < n; i++) {
            g_Mock.lastSoEntries[i].stream         = desc->so.entries[i].stream;
            g_Mock.lastSoEntries[i].semanticIndex  = desc->so.entries[i].semanticIndex;
            g_Mock.lastSoEntries[i].startComponent = desc->so.entries[i].startComponent;
            g_Mock.lastSoEntries[i].componentCount = desc->so.entries[i].componentCount;
            g_Mock.lastSoEntries[i].outputSlot     = desc->so.entries[i].outputSlot;
            if (desc->so.entries[i].semanticName) {
                g_Mock.lastSoEntries[i].hasSemanticName = true;
                size_t len = strlen(desc->so.entries[i].semanticName);
                if (len >= sizeof(g_Mock.lastSoEntries[i].semanticName))
                    len = sizeof(g_Mock.lastSoEntries[i].semanticName) - 1u;
                memcpy(g_Mock.lastSoEntries[i].semanticName, desc->so.entries[i].semanticName, len);
                g_Mock.lastSoEntries[i].semanticName[len] = '\0';
            } else {
                g_Mock.lastSoEntries[i].hasSemanticName = false;
            }
        }
    }
    if (desc->so.bufferStrides && desc->so.numStrides > 0u) {
        uint32_t ns = desc->so.numStrides;
        if (ns > 4u) ns = 4u;
        g_Mock.lastSoNumStrides = desc->so.numStrides;
        for (uint32_t i = 0; i < ns; i++)
            g_Mock.lastSoStrides[i] = desc->so.bufferStrides[i];
    }
}

A740Vkd3dPso *A740Vkd3dGraphicsPsoCreate(A740Vkd3dDevice *dev, const A740D12GraphicsPsoDesc *desc)
{
    (void)dev;
    g_Mock.graphicsPsoCreateCalls++;
    CaptureGfxPsoDesc(desc);
    A740Vkd3dPso *p = (A740Vkd3dPso *)calloc(1, sizeof(*p));
    if (p) p->isCompute = false;
    return p;
}

A740Vkd3dPso *A740Vkd3dComputePsoCreate(A740Vkd3dDevice *dev, A740Vkd3dRootSig *rs, A740D12ShaderBytecode cs)
{
    (void)dev;
    (void)rs;
    (void)cs;
    g_Mock.computePsoCreateCalls++;
    A740Vkd3dPso *p = (A740Vkd3dPso *)calloc(1, sizeof(*p));
    if (p) p->isCompute = true;
    return p;
}

void A740Vkd3dPsoDestroy(A740Vkd3dPso *pso) { free(pso); }

A740Vkd3dPipeLib *A740Vkd3dPipeLibCreate(A740Vkd3dDevice *dev, const void *blob, size_t blobSize, int32_t *outHr)
{
    (void)dev;
    (void)blob;
    (void)blobSize;
    g_Mock.pipeLibCreateCalls++;
    if (FAILED(g_Mock.nextPipeLibCreateHr)) {
        if (outHr) *outHr = (int32_t)g_Mock.nextPipeLibCreateHr;
        return NULL;
    }
    if (outHr) *outHr = (int32_t)S_OK;
    return (A740Vkd3dPipeLib *)calloc(1, sizeof(A740Vkd3dPipeLib));
}

void A740Vkd3dPipeLibDestroy(A740Vkd3dPipeLib *lib) { free(lib); }

int32_t A740Vkd3dGetLastError(char *outBuf, size_t bufCap) {
    if (outBuf && bufCap > 0) outBuf[0] = '\0';
    return 0;
}
int32_t A740Vkd3dGetDeviceRemovedReason(A740Vkd3dDevice *dev) {
    (void)dev;
    return 0;
}

int32_t A740Vkd3dPipeLibStore(A740Vkd3dPipeLib *lib, const uint16_t *nameUtf16, A740Vkd3dPso *pso)
{
    (void)nameUtf16;
    (void)pso;
    g_Mock.pipeLibStoreCalls++;
    if (!lib) return (int32_t)E_INVALIDARG;
    lib->storeCount++;
    return (int32_t)S_OK;
}

size_t A740Vkd3dPipeLibGetSerializedSize(A740Vkd3dPipeLib *lib)
{
    return lib ? 64u : 0u;
}

int32_t A740Vkd3dPipeLibSerialize(A740Vkd3dPipeLib *lib, void *outBuf, size_t bufSize)
{
    g_Mock.pipeLibSerializeCalls++;
    if (!lib || !outBuf || bufSize < 64u) return (int32_t)E_INVALIDARG;
    memset(outBuf, 0x5A, 64u);
    return (int32_t)S_OK;
}

static void CopyUtf16Name(const uint16_t *nameUtf16)
{
    memset(g_Mock.lastPipeLibLoadName, 0, sizeof(g_Mock.lastPipeLibLoadName));
    if (!nameUtf16) return;
    for (size_t i = 0; i < 15u && nameUtf16[i] != 0u; i++)
        g_Mock.lastPipeLibLoadName[i] = nameUtf16[i];
}

A740Vkd3dPso *A740Vkd3dPipeLibLoadGraphicsPso(A740Vkd3dDevice *dev, A740Vkd3dPipeLib *lib,
                                             const uint16_t *nameUtf16, const A740D12GraphicsPsoDesc *desc,
                                             int32_t *outHr)
{
    (void)dev;
    (void)lib;
    g_Mock.pipeLibLoadGfxCalls++;
    CopyUtf16Name(nameUtf16);
    CaptureGfxPsoDesc(desc);
    if (FAILED(g_Mock.nextPipeLibLoadHr)) {
        if (outHr) *outHr = (int32_t)g_Mock.nextPipeLibLoadHr;
        return NULL;
    }
    if (outHr) *outHr = (int32_t)S_OK;
    A740Vkd3dPso *p = (A740Vkd3dPso *)calloc(1, sizeof(*p));
    if (p) p->isCompute = false;
    return p;
}

A740Vkd3dPso *A740Vkd3dPipeLibLoadComputePso(A740Vkd3dDevice *dev, A740Vkd3dPipeLib *lib,
                                            const uint16_t *nameUtf16, A740Vkd3dRootSig *rs,
                                            A740D12ShaderBytecode cs, int32_t *outHr)
{
    (void)dev;
    (void)lib;
    (void)rs;
    (void)cs;
    g_Mock.pipeLibLoadCmpCalls++;
    CopyUtf16Name(nameUtf16);
    if (FAILED(g_Mock.nextPipeLibLoadHr)) {
        if (outHr) *outHr = (int32_t)g_Mock.nextPipeLibLoadHr;
        return NULL;
    }
    if (outHr) *outHr = (int32_t)S_OK;
    A740Vkd3dPso *p = (A740Vkd3dPso *)calloc(1, sizeof(*p));
    if (p) p->isCompute = true;
    return p;
}

A740Vkd3dQueryHeap *A740Vkd3dQueryHeapCreate(A740Vkd3dDevice *dev, uint32_t type, uint32_t count)
{
    (void)dev;
    A740Vkd3dQueryHeap *qh = (A740Vkd3dQueryHeap *)calloc(1, sizeof(*qh));
    if (qh) { qh->type = type; qh->count = count; }
    return qh;
}

void A740Vkd3dQueryHeapDestroy(A740Vkd3dQueryHeap *qh) { free(qh); }

A740Vkd3dCmdSig *A740Vkd3dCmdSigCreate(A740Vkd3dDevice *dev, uint32_t byteStride, uint32_t numArgs,
                                       const A740D12IndirectArgDesc *args, A740Vkd3dRootSig *rs)
{
    (void)dev; (void)numArgs; (void)args; (void)rs;
    A740Vkd3dCmdSig *cs = (A740Vkd3dCmdSig *)calloc(1, sizeof(*cs));
    if (cs) cs->byteStride = byteStride;
    return cs;
}

void A740Vkd3dCmdSigDestroy(A740Vkd3dCmdSig *cs) { free(cs); }

/* --- Command list recording --- */

void A740Vkd3dCmdDraw(A740Vkd3dCmdList *cl, uint32_t vtxCnt, uint32_t instCnt, uint32_t startVtx, uint32_t startInst)
{
    (void)cl; (void)vtxCnt; (void)instCnt; (void)startVtx; (void)startInst;
    g_Mock.cmdDrawCalls++;
}

void A740Vkd3dCmdDrawIndexed(A740Vkd3dCmdList *cl, uint32_t idxCnt, uint32_t instCnt, uint32_t startIdx, int32_t baseVtx, uint32_t startInst)
{
    (void)cl; (void)idxCnt; (void)instCnt; (void)startIdx; (void)baseVtx; (void)startInst;
    g_Mock.cmdDrawCalls++;
}

void A740Vkd3dCmdDispatch(A740Vkd3dCmdList *cl, uint32_t gx, uint32_t gy, uint32_t gz)
{
    (void)cl; (void)gx; (void)gy; (void)gz;
    g_Mock.cmdDispatchCalls++;
}

void A740Vkd3dCmdCopyBufferRegion(A740Vkd3dCmdList *cl, A740Vkd3dResource *dst, uint64_t dstOff,
                                  A740Vkd3dResource *src, uint64_t srcOff, uint64_t numBytes)
{
    (void)cl; (void)dst; (void)dstOff; (void)src; (void)srcOff; (void)numBytes;
}

void A740Vkd3dCmdCopyTextureRegion(A740Vkd3dCmdList *cl, const A740D12TexCopyLoc *dst, uint32_t dx, uint32_t dy, uint32_t dz,
                                   const A740D12TexCopyLoc *src, const A740D12Box *srcBox)
{
    (void)cl; (void)dst; (void)dx; (void)dy; (void)dz; (void)src; (void)srcBox;
    g_Mock.cmdCopyTexRegionCalls++;
}

void A740Vkd3dCmdCopyResource(A740Vkd3dCmdList *cl, A740Vkd3dResource *dst, A740Vkd3dResource *src)
{
    (void)cl;
    g_Mock.cmdCopyResourceCalls++;
    g_Mock.lastCopyResDst = dst;
    g_Mock.lastCopyResSrc = src;
}

void A740Vkd3dCmdCopyTiles(A740Vkd3dCmdList *cl, A740Vkd3dResource *tiledRes, const A740D12TileCoord *coord,
                           const A740D12TileRegionSize *size, A740Vkd3dResource *buf, uint64_t bufOff, uint32_t flags)
{
    (void)cl; (void)tiledRes; (void)coord; (void)size; (void)buf; (void)bufOff; (void)flags;
}

void A740Vkd3dCmdResolveSubresource(A740Vkd3dCmdList *cl, A740Vkd3dResource *dst, uint32_t dstSub,
                                    A740Vkd3dResource *src, uint32_t srcSub, uint32_t format)
{
    (void)cl; (void)dst; (void)dstSub; (void)src; (void)srcSub; (void)format;
}

void A740Vkd3dCmdResolveSubresourceRegion(A740Vkd3dCmdList *cl, A740Vkd3dResource *dst, uint32_t dstSub,
                                          uint32_t dstX, uint32_t dstY, A740Vkd3dResource *src, uint32_t srcSub,
                                          const A740D12Rect *srcRect, uint32_t format, uint32_t mode)
{
    (void)cl; (void)dst; (void)dstSub; (void)dstX; (void)dstY;
    (void)src; (void)srcSub; (void)srcRect; (void)format; (void)mode;
}

void A740Vkd3dCmdClearRtv(A740Vkd3dCmdList *cl, uint64_t rtvCpu, const float color[4], uint32_t numRects, const A740D12Rect *rects)
{
    (void)cl; (void)rtvCpu; (void)color; (void)numRects; (void)rects;
}

void A740Vkd3dCmdClearDsv(A740Vkd3dCmdList *cl, uint64_t dsvCpu, uint32_t clearFlags, float depth, uint8_t stencil,
                          uint32_t numRects, const A740D12Rect *rects)
{
    (void)cl; (void)dsvCpu; (void)clearFlags; (void)depth; (void)stencil; (void)numRects; (void)rects;
}

void A740Vkd3dCmdClearUavUint(A740Vkd3dCmdList *cl, uint64_t gpuH, uint64_t cpuH, A740Vkd3dResource *res,
                              const uint32_t vals[4], uint32_t numRects, const A740D12Rect *rects)
{
    (void)cl; (void)gpuH; (void)cpuH; (void)res; (void)vals; (void)numRects; (void)rects;
}

void A740Vkd3dCmdClearUavFloat(A740Vkd3dCmdList *cl, uint64_t gpuH, uint64_t cpuH, A740Vkd3dResource *res,
                               const float vals[4], uint32_t numRects, const A740D12Rect *rects)
{
    (void)cl; (void)gpuH; (void)cpuH; (void)res; (void)vals; (void)numRects; (void)rects;
}

void A740Vkd3dCmdDiscardResource(A740Vkd3dCmdList *cl, A740Vkd3dResource *res, uint32_t numRects, const A740D12Rect *rects,
                                 uint32_t firstSub, uint32_t numSubs, int hasRegion)
{
    (void)cl; (void)res; (void)numRects; (void)rects; (void)firstSub; (void)numSubs; (void)hasRegion;
}

void A740Vkd3dCmdResourceBarrier(A740Vkd3dCmdList *cl, uint32_t count, const A740D12Barrier *barriers)
{
    (void)cl; (void)count; (void)barriers;
    g_Mock.cmdResourceBarrierCalls++;
}

void A740Vkd3dCmdExecuteBundle(A740Vkd3dCmdList *cl, A740Vkd3dCmdList *bundle) { (void)cl; (void)bundle; }

void A740Vkd3dCmdExecuteIndirect(A740Vkd3dCmdList *cl, A740Vkd3dCmdSig *sig, uint32_t maxCount,
                                 A740Vkd3dResource *argBuf, uint64_t argOff,
                                 A740Vkd3dResource *cntBuf, uint64_t cntOff)
{
    (void)cl; (void)sig; (void)maxCount; (void)argBuf; (void)argOff; (void)cntBuf; (void)cntOff;
}

void A740Vkd3dCmdBeginQuery(A740Vkd3dCmdList *cl, A740Vkd3dQueryHeap *qh, uint32_t type, uint32_t idx) { (void)cl; (void)qh; (void)type; (void)idx; }
void A740Vkd3dCmdEndQuery(A740Vkd3dCmdList *cl, A740Vkd3dQueryHeap *qh, uint32_t type, uint32_t idx) { (void)cl; (void)qh; (void)type; (void)idx; }
void A740Vkd3dCmdResolveQueryData(A740Vkd3dCmdList *cl, A740Vkd3dQueryHeap *qh, uint32_t type,
                                  uint32_t startIdx, uint32_t numQueries, A740Vkd3dResource *dst, uint64_t dstOff)
{
    (void)cl; (void)qh; (void)type; (void)startIdx; (void)numQueries; (void)dst; (void)dstOff;
}

void A740Vkd3dCmdSetPredication(A740Vkd3dCmdList *cl, A740Vkd3dResource *buf, uint64_t offset, uint32_t op) { (void)cl; (void)buf; (void)offset; (void)op; }
void A740Vkd3dCmdSetTopology(A740Vkd3dCmdList *cl, uint32_t topo) { (void)cl; (void)topo; }
void A740Vkd3dCmdSetViewports(A740Vkd3dCmdList *cl, uint32_t count, const A740D12Viewport *vps) { (void)cl; (void)count; (void)vps; }
void A740Vkd3dCmdSetScissors(A740Vkd3dCmdList *cl, uint32_t count, const A740D12Rect *rects) { (void)cl; (void)count; (void)rects; }
void A740Vkd3dCmdSetBlendFactor(A740Vkd3dCmdList *cl, const float factor[4]) { (void)cl; (void)factor; }
void A740Vkd3dCmdSetStencilRef(A740Vkd3dCmdList *cl, uint32_t ref) { (void)cl; (void)ref; }
void A740Vkd3dCmdSetFrontAndBackStencilRef(A740Vkd3dCmdList *cl, uint32_t frontRef, uint32_t backRef) { (void)cl; (void)frontRef; (void)backRef; }
void A740Vkd3dCmdSetDepthBounds(A740Vkd3dCmdList *cl, float minD, float maxD) { (void)cl; (void)minD; (void)maxD; }
void A740Vkd3dCmdSetSamplePositions(A740Vkd3dCmdList *cl, uint32_t numSamples, uint32_t numPixels, const int8_t *xyPairs) { (void)cl; (void)numSamples; (void)numPixels; (void)xyPairs; }
void A740Vkd3dCmdSetViewInstanceMask(A740Vkd3dCmdList *cl, uint32_t mask) { (void)cl; (void)mask; }
void A740Vkd3dCmdWriteBufferImmediate(A740Vkd3dCmdList *cl, uint32_t count, const uint64_t *dests, const uint32_t *vals, const uint32_t *modes)
{
    (void)cl; (void)count; (void)dests; (void)vals; (void)modes;
}

void A740Vkd3dCmdSetPso(A740Vkd3dCmdList *cl, A740Vkd3dPso *pso)
{
    (void)cl;
    g_Mock.cmdSetPsoCalls++;
    g_Mock.lastCmdSetPsoArg = pso;
}

void A740Vkd3dCmdSetDescriptorHeaps(A740Vkd3dCmdList *cl, uint32_t count, A740Vkd3dDescHeap **heaps) { (void)cl; (void)count; (void)heaps; }
void A740Vkd3dCmdSetRootSig(A740Vkd3dCmdList *cl, int isCompute, A740Vkd3dRootSig *rs) { (void)cl; (void)isCompute; (void)rs; }
void A740Vkd3dCmdSetRootDescTable(A740Vkd3dCmdList *cl, int isCompute, uint32_t idx, uint64_t gpuHandle) { (void)cl; (void)isCompute; (void)idx; (void)gpuHandle; }
void A740Vkd3dCmdSetRoot32BitConst(A740Vkd3dCmdList *cl, int isCompute, uint32_t idx, uint32_t val, uint32_t off) { (void)cl; (void)isCompute; (void)idx; (void)val; (void)off; }
void A740Vkd3dCmdSetRoot32BitConsts(A740Vkd3dCmdList *cl, int isCompute, uint32_t idx, uint32_t num, const void *data, uint32_t off) { (void)cl; (void)isCompute; (void)idx; (void)num; (void)data; (void)off; }
void A740Vkd3dCmdSetRootCbv(A740Vkd3dCmdList *cl, int isCompute, uint32_t idx, uint64_t va) { (void)cl; (void)isCompute; (void)idx; (void)va; }
void A740Vkd3dCmdSetRootSrv(A740Vkd3dCmdList *cl, int isCompute, uint32_t idx, uint64_t va) { (void)cl; (void)isCompute; (void)idx; (void)va; }
void A740Vkd3dCmdSetRootUav(A740Vkd3dCmdList *cl, int isCompute, uint32_t idx, uint64_t va) { (void)cl; (void)isCompute; (void)idx; (void)va; }
void A740Vkd3dCmdSetIndexBuffer(A740Vkd3dCmdList *cl, uint64_t va, uint32_t sizeBytes, uint32_t format, int valid) { (void)cl; (void)va; (void)sizeBytes; (void)format; (void)valid; }
void A740Vkd3dCmdSetVertexBuffers(A740Vkd3dCmdList *cl, uint32_t startSlot, uint32_t numViews, const A740D12VertexBufferView *views) { (void)cl; (void)startSlot; (void)numViews; (void)views; }
void A740Vkd3dCmdSetSoTargets(A740Vkd3dCmdList *cl, uint32_t startSlot, uint32_t numViews, const A740D12StreamOutputView *views) { (void)cl; (void)startSlot; (void)numViews; (void)views; }
void A740Vkd3dCmdSetRenderTargets(A740Vkd3dCmdList *cl, uint32_t numRtv, const uint64_t *rtvCpu, int singleHandle, uint64_t dsvCpu, int hasDsv)
{
    (void)cl; (void)numRtv; (void)rtvCpu; (void)singleHandle; (void)dsvCpu; (void)hasDsv;
}

void A740Vkd3dCmdClearRootArguments(A740Vkd3dCmdList *cl)
{
    (void)cl;
    g_Mock.cmdClearRootArgumentsCalls++;
}

} /* extern "C" */

/* ============================================================================
 * Shared Test Harness Context
 * ============================================================================ */

struct HarnessCtx {
    D3DDDI_ADAPTERCALLBACKS                adapterCallbacks;
    D3D12DDI_ADAPTERFUNCS                  adapterFuncs;
    D3D12DDI_HADAPTER                      hAdapter;

    D3DDDI_DEVICECALLBACKS                 ktCallbacks;
    D3D12DDI_CORELAYER_DEVICECALLBACKS_0022 umCallbacks;
    void                                  *devStorage;
    D3D12DDI_HDEVICE                       hDev;

    D3D12DDI_DEVICE_FUNCS_CORE_0096        core0096;
    D3D12DDI_DEVICE_FUNCS_CORE_0040        core0040;
    D3D12DDI_COMMAND_LIST_FUNCS_3D_0095    cl0095;
    D3D12DDI_COMMAND_LIST_FUNCS_3D_0040    cl0040;
    D3D12DDI_EXTENDED_FEATURES_FUNCS_0096  ext0096;
    D3D12DDI_EXTENDED_FEATURES_FUNCS_0021  ext0021;
    D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001 queue0001;

    D3D12DDI_HHEAP                         primaryHeap;
    D3D12DDI_HRESOURCE                     primaryRes;
    D3DKMT_HANDLE                          primaryKmtAlloc;
};

static D3D12DDI_HHEAP AllocHeapHandle(SIZE_T sz)
{
    D3D12DDI_HHEAP h;
    h.pDrvPrivate = sz ? calloc(1, sz) : NULL;
    return h;
}

static D3D12DDI_HRESOURCE AllocResHandle(SIZE_T sz)
{
    D3D12DDI_HRESOURCE h;
    h.pDrvPrivate = sz ? calloc(1, sz) : NULL;
    return h;
}

/* ============================================================================
 * Suite 1: Adapter & Dual DDI Table Verification (0098 R8 & 0041 R4)
 * ============================================================================ */

static void VerifyCore0040Slots(const D3D12DDI_DEVICE_FUNCS_CORE_0040 *f)
{
    TEST_ASSERT(f->pfnCheckFormatSupport != NULL);
    TEST_ASSERT(f->pfnCheckMultisampleQualityLevels != NULL);
    TEST_ASSERT(f->pfnGetMipPacking != NULL);
    TEST_ASSERT(f->pfnCalcPrivateElementLayoutSize != NULL);
    TEST_ASSERT(f->pfnCreateElementLayout != NULL);
    TEST_ASSERT(f->pfnDestroyElementLayout != NULL);
    TEST_ASSERT(f->pfnCalcPrivateBlendStateSize != NULL);
    TEST_ASSERT(f->pfnCreateBlendState != NULL);
    TEST_ASSERT(f->pfnDestroyBlendState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateDepthStencilStateSize != NULL);
    TEST_ASSERT(f->pfnCreateDepthStencilState != NULL);
    TEST_ASSERT(f->pfnDestroyDepthStencilState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateRasterizerStateSize != NULL);
    TEST_ASSERT(f->pfnCreateRasterizerState != NULL);
    TEST_ASSERT(f->pfnDestroyRasterizerState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateShaderSize != NULL);
    TEST_ASSERT(f->pfnCreateVertexShader != NULL);
    TEST_ASSERT(f->pfnCreatePixelShader != NULL);
    TEST_ASSERT(f->pfnCreateGeometryShader != NULL);
    TEST_ASSERT(f->pfnCreateComputeShader != NULL);
    TEST_ASSERT(f->pfnCalcPrivateGeometryShaderWithStreamOutput != NULL);
    TEST_ASSERT(f->pfnCreateGeometryShaderWithStreamOutput != NULL);
    TEST_ASSERT(f->pfnCalcPrivateTessellationShaderSize != NULL);
    TEST_ASSERT(f->pfnCreateHullShader != NULL);
    TEST_ASSERT(f->pfnCreateDomainShader != NULL);
    TEST_ASSERT(f->pfnDestroyShader != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandQueueSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandQueue != NULL);
    TEST_ASSERT(f->pfnDestroyCommandQueue != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandPoolSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandPool != NULL);
    TEST_ASSERT(f->pfnDestroyCommandPool != NULL);
    TEST_ASSERT(f->pfnResetCommandPool != NULL);
    TEST_ASSERT(f->pfnCalcPrivatePipelineStateSize != NULL);
    TEST_ASSERT(f->pfnCreatePipelineState != NULL);
    TEST_ASSERT(f->pfnDestroyPipelineState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandListSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandList != NULL);
    TEST_ASSERT(f->pfnDestroyCommandList != NULL);
    TEST_ASSERT(f->pfnCalcPrivateFenceSize != NULL);
    TEST_ASSERT(f->pfnCreateFence != NULL);
    TEST_ASSERT(f->pfnDestroyFence != NULL);
    TEST_ASSERT(f->pfnCalcPrivateDescriptorHeapSize != NULL);
    TEST_ASSERT(f->pfnCreateDescriptorHeap != NULL);
    TEST_ASSERT(f->pfnDestroyDescriptorHeap != NULL);
    TEST_ASSERT(f->pfnGetDescriptorSizeInBytes != NULL);
    TEST_ASSERT(f->pfnGetCPUDescriptorHandleForHeapStart != NULL);
    TEST_ASSERT(f->pfnGetGPUDescriptorHandleForHeapStart != NULL);
    TEST_ASSERT(f->pfnCreateShaderResourceView != NULL);
    TEST_ASSERT(f->pfnCreateConstantBufferView != NULL);
    TEST_ASSERT(f->pfnCreateSampler != NULL);
    TEST_ASSERT(f->pfnCreateUnorderedAccessView != NULL);
    TEST_ASSERT(f->pfnCreateRenderTargetView != NULL);
    TEST_ASSERT(f->pfnCreateDepthStencilView != NULL);
    TEST_ASSERT(f->pfnCalcPrivateRootSignatureSize != NULL);
    TEST_ASSERT(f->pfnCreateRootSignature != NULL);
    TEST_ASSERT(f->pfnDestroyRootSignature != NULL);
    TEST_ASSERT(f->pfnMapHeap != NULL);
    TEST_ASSERT(f->pfnUnmapHeap != NULL);
    TEST_ASSERT(f->pfnCalcPrivateHeapAndResourceSizes != NULL);
    TEST_ASSERT(f->pfnCreateHeapAndResource != NULL);
    TEST_ASSERT(f->pfnDestroyHeapAndResource != NULL);
    TEST_ASSERT(f->pfnMakeResident != NULL);
    TEST_ASSERT(f->pfnEvict != NULL);
    TEST_ASSERT(f->pfnCalcPrivateOpenedHeapAndResourceSizes != NULL);
    TEST_ASSERT(f->pfnOpenHeapAndResource != NULL);
    TEST_ASSERT(f->pfnCopyDescriptors != NULL);
    TEST_ASSERT(f->pfnCopyDescriptorsSimple != NULL);
    TEST_ASSERT(f->pfnCalcPrivateQueryHeapSize != NULL);
    TEST_ASSERT(f->pfnCreateQueryHeap != NULL);
    TEST_ASSERT(f->pfnDestroyQueryHeap != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandSignatureSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandSignature != NULL);
    TEST_ASSERT(f->pfnDestroyCommandSignature != NULL);
    TEST_ASSERT(f->pfnCheckResourceVirtualAddress != NULL);
    TEST_ASSERT(f->pfnCheckResourceAllocationInfo != NULL);
    TEST_ASSERT(f->pfnCheckSubresourceInfo != NULL);
    TEST_ASSERT(f->pfnCheckExistingResourceAllocationInfo != NULL);
    TEST_ASSERT(f->pfnOfferResources != NULL);
    TEST_ASSERT(f->pfnReclaimResources != NULL);
    TEST_ASSERT(f->pfnGetImplicitPhysicalAdapterMask != NULL);
    TEST_ASSERT(f->pfnGetPresentPrivateDriverDataSize != NULL);
    TEST_ASSERT(f->pfnQueryNodeMap != NULL);
    TEST_ASSERT(f->pfnRetrieveShaderComment != NULL);
    TEST_ASSERT(f->pfnCheckResourceAllocationHandle != NULL);
    TEST_ASSERT(f->pfnCalcPrivatePipelineLibrarySize != NULL);
    TEST_ASSERT(f->pfnCreatePipelineLibrary != NULL);
    TEST_ASSERT(f->pfnDestroyPipelineLibrary != NULL);
    TEST_ASSERT(f->pfnAddPipelineStateToLibrary != NULL);
    TEST_ASSERT(f->pfnCalcSerializedLibrarySize != NULL);
    TEST_ASSERT(f->pfnSerializeLibrary != NULL);
    TEST_ASSERT(f->pfnGetDebugAllocationInfo != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandRecorderSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandRecorder != NULL);
    TEST_ASSERT(f->pfnDestroyCommandRecorder != NULL);
    TEST_ASSERT(f->pfnCommandRecorderSetCommandPoolAsTarget != NULL);
}

static void VerifyCore0096Slots(const D3D12DDI_DEVICE_FUNCS_CORE_0096 *f)
{
    TEST_ASSERT(f->pfnCheckFormatSupport != NULL);
    TEST_ASSERT(f->pfnCheckMultisampleQualityLevels != NULL);
    TEST_ASSERT(f->pfnGetMipPacking != NULL);
    TEST_ASSERT(f->pfnCalcPrivateElementLayoutSize != NULL);
    TEST_ASSERT(f->pfnCreateElementLayout != NULL);
    TEST_ASSERT(f->pfnDestroyElementLayout != NULL);
    TEST_ASSERT(f->pfnCalcPrivateBlendStateSize != NULL);
    TEST_ASSERT(f->pfnCreateBlendState != NULL);
    TEST_ASSERT(f->pfnDestroyBlendState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateDepthStencilStateSize != NULL);
    TEST_ASSERT(f->pfnCreateDepthStencilState != NULL);
    TEST_ASSERT(f->pfnDestroyDepthStencilState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateRasterizerStateSize != NULL);
    TEST_ASSERT(f->pfnCreateRasterizerState != NULL);
    TEST_ASSERT(f->pfnDestroyRasterizerState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateShaderSize != NULL);
    TEST_ASSERT(f->pfnCreateVertexShader != NULL);
    TEST_ASSERT(f->pfnCreatePixelShader != NULL);
    TEST_ASSERT(f->pfnCreateGeometryShader != NULL);
    TEST_ASSERT(f->pfnCreateComputeShader != NULL);
    TEST_ASSERT(f->pfnCalcPrivateGeometryShaderWithStreamOutput != NULL);
    TEST_ASSERT(f->pfnCreateGeometryShaderWithStreamOutput != NULL);
    TEST_ASSERT(f->pfnCalcPrivateTessellationShaderSize != NULL);
    TEST_ASSERT(f->pfnCreateHullShader != NULL);
    TEST_ASSERT(f->pfnCreateDomainShader != NULL);
    TEST_ASSERT(f->pfnDestroyShader != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandQueueSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandQueue != NULL);
    TEST_ASSERT(f->pfnDestroyCommandQueue != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandPoolSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandPool != NULL);
    TEST_ASSERT(f->pfnDestroyCommandPool != NULL);
    TEST_ASSERT(f->pfnResetCommandPool != NULL);
    TEST_ASSERT(f->pfnCalcPrivatePipelineStateSize != NULL);
    TEST_ASSERT(f->pfnCreatePipelineState != NULL);
    TEST_ASSERT(f->pfnDestroyPipelineState != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandListSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandList != NULL);
    TEST_ASSERT(f->pfnDestroyCommandList != NULL);
    TEST_ASSERT(f->pfnCalcPrivateFenceSize != NULL);
    TEST_ASSERT(f->pfnCreateFence != NULL);
    TEST_ASSERT(f->pfnDestroyFence != NULL);
    TEST_ASSERT(f->pfnCalcPrivateDescriptorHeapSize != NULL);
    TEST_ASSERT(f->pfnCreateDescriptorHeap != NULL);
    TEST_ASSERT(f->pfnDestroyDescriptorHeap != NULL);
    TEST_ASSERT(f->pfnGetDescriptorSizeInBytes != NULL);
    TEST_ASSERT(f->pfnGetCPUDescriptorHandleForHeapStart != NULL);
    TEST_ASSERT(f->pfnGetGPUDescriptorHandleForHeapStart != NULL);
    TEST_ASSERT(f->pfnCreateShaderResourceView != NULL);
    TEST_ASSERT(f->pfnCreateConstantBufferView != NULL);
    TEST_ASSERT(f->pfnCreateSampler != NULL);
    TEST_ASSERT(f->pfnCreateUnorderedAccessView != NULL);
    TEST_ASSERT(f->pfnCreateRenderTargetView != NULL);
    TEST_ASSERT(f->pfnCreateDepthStencilView != NULL);
    TEST_ASSERT(f->pfnCalcPrivateRootSignatureSize != NULL);
    TEST_ASSERT(f->pfnCreateRootSignature != NULL);
    TEST_ASSERT(f->pfnDestroyRootSignature != NULL);
    TEST_ASSERT(f->pfnMapHeap != NULL);
    TEST_ASSERT(f->pfnUnmapHeap != NULL);
    TEST_ASSERT(f->pfnCalcPrivateHeapAndResourceSizes != NULL);
    TEST_ASSERT(f->pfnCreateHeapAndResource != NULL);
    TEST_ASSERT(f->pfnDestroyHeapAndResource != NULL);
    TEST_ASSERT(f->pfnMakeResident != NULL);
    TEST_ASSERT(f->pfnEvict != NULL);
    TEST_ASSERT(f->pfnCalcPrivateOpenedHeapAndResourceSizes != NULL);
    TEST_ASSERT(f->pfnOpenHeapAndResource != NULL);
    TEST_ASSERT(f->pfnCopyDescriptors != NULL);
    TEST_ASSERT(f->pfnCopyDescriptorsSimple != NULL);
    TEST_ASSERT(f->pfnCalcPrivateQueryHeapSize != NULL);
    TEST_ASSERT(f->pfnCreateQueryHeap != NULL);
    TEST_ASSERT(f->pfnDestroyQueryHeap != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandSignatureSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandSignature != NULL);
    TEST_ASSERT(f->pfnDestroyCommandSignature != NULL);
    TEST_ASSERT(f->pfnCheckResourceVirtualAddress != NULL);
    TEST_ASSERT(f->pfnCheckResourceAllocationInfo != NULL);
    TEST_ASSERT(f->pfnCheckSubresourceInfo != NULL);
    TEST_ASSERT(f->pfnCheckExistingResourceAllocationInfo != NULL);
    TEST_ASSERT(f->pfnOfferResources != NULL);
    TEST_ASSERT(f->pfnReclaimResources != NULL);
    TEST_ASSERT(f->pfnGetImplicitPhysicalAdapterMask != NULL);
    TEST_ASSERT(f->pfnGetPresentPrivateDriverDataSize != NULL);
    TEST_ASSERT(f->pfnQueryNodeMap != NULL);
    TEST_ASSERT(f->pfnRetrieveShaderComment != NULL);
    TEST_ASSERT(f->pfnCheckResourceAllocationHandle != NULL);
    TEST_ASSERT(f->pfnCalcPrivatePipelineLibrarySize != NULL);
    TEST_ASSERT(f->pfnCreatePipelineLibrary != NULL);
    TEST_ASSERT(f->pfnDestroyPipelineLibrary != NULL);
    TEST_ASSERT(f->pfnAddPipelineStateToLibrary != NULL);
    TEST_ASSERT(f->pfnCalcSerializedLibrarySize != NULL);
    TEST_ASSERT(f->pfnSerializeLibrary != NULL);
    TEST_ASSERT(f->pfnGetDebugAllocationInfo != NULL);
    TEST_ASSERT(f->pfnCalcPrivateCommandRecorderSize != NULL);
    TEST_ASSERT(f->pfnCreateCommandRecorder != NULL);
    TEST_ASSERT(f->pfnDestroyCommandRecorder != NULL);
    TEST_ASSERT(f->pfnCommandRecorderSetCommandPoolAsTarget != NULL);
    TEST_ASSERT(f->pfnSetBackgroundProcessingMode != NULL);
    TEST_ASSERT(f->pfnEnumerateMetaCommands != NULL);
    TEST_ASSERT(f->pfnEnumerateMetaCommandParameters != NULL);
}

static void VerifyCmdList0040Slots(const D3D12DDI_COMMAND_LIST_FUNCS_3D_0040 *c)
{
    TEST_ASSERT(c->pfnCloseCommandList != NULL);
    TEST_ASSERT(c->pfnResetCommandList != NULL);
    TEST_ASSERT(c->pfnDrawInstanced != NULL);
    TEST_ASSERT(c->pfnDrawIndexedInstanced != NULL);
    TEST_ASSERT(c->pfnDispatch != NULL);
    TEST_ASSERT(c->pfnClearUnorderedAccessViewUint != NULL);
    TEST_ASSERT(c->pfnClearUnorderedAccessViewFloat != NULL);
    TEST_ASSERT(c->pfnClearRenderTargetView != NULL);
    TEST_ASSERT(c->pfnClearDepthStencilView != NULL);
    TEST_ASSERT(c->pfnDiscardResource != NULL);
    TEST_ASSERT(c->pfnCopyTextureRegion != NULL);
    TEST_ASSERT(c->pfnResourceCopy != NULL);
    TEST_ASSERT(c->pfnCopyTiles != NULL);
    TEST_ASSERT(c->pfnCopyBufferRegion != NULL);
    TEST_ASSERT(c->pfnResourceResolveSubresource != NULL);
    TEST_ASSERT(c->pfnExecuteBundle != NULL);
    TEST_ASSERT(c->pfnExecuteIndirect != NULL);
    TEST_ASSERT(c->pfnResourceBarrier != NULL);
    TEST_ASSERT(c->pfnBlt != NULL);
    TEST_ASSERT(c->pfnPresent != NULL);
    TEST_ASSERT(c->pfnBeginQuery != NULL);
    TEST_ASSERT(c->pfnEndQuery != NULL);
    TEST_ASSERT(c->pfnResolveQueryData != NULL);
    TEST_ASSERT(c->pfnSetPredication != NULL);
    TEST_ASSERT(c->pfnIaSetTopology != NULL);
    TEST_ASSERT(c->pfnRsSetViewports != NULL);
    TEST_ASSERT(c->pfnRsSetScissorRects != NULL);
    TEST_ASSERT(c->pfnOmSetBlendFactor != NULL);
    TEST_ASSERT(c->pfnOmSetStencilRef != NULL);
    TEST_ASSERT(c->pfnSetPipelineState != NULL);
    TEST_ASSERT(c->pfnSetDescriptorHeaps != NULL);
    TEST_ASSERT(c->pfnSetComputeRootSignature != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootSignature != NULL);
    TEST_ASSERT(c->pfnSetComputeRootDescriptorTable != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootDescriptorTable != NULL);
    TEST_ASSERT(c->pfnSetComputeRoot32BitConstant != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRoot32BitConstant != NULL);
    TEST_ASSERT(c->pfnSetComputeRoot32BitConstants != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRoot32BitConstants != NULL);
    TEST_ASSERT(c->pfnSetComputeRootConstantBufferView != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootConstantBufferView != NULL);
    TEST_ASSERT(c->pfnSetComputeRootShaderResourceView != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootShaderResourceView != NULL);
    TEST_ASSERT(c->pfnSetComputeRootUnorderedAccessView != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootUnorderedAccessView != NULL);
    TEST_ASSERT(c->pfnIASetIndexBuffer != NULL);
    TEST_ASSERT(c->pfnIASetVertexBuffers != NULL);
    TEST_ASSERT(c->pfnSOSetTargets != NULL);
    TEST_ASSERT(c->pfnOMSetRenderTargets != NULL);
    TEST_ASSERT(c->pfnSetMarker != NULL);
    TEST_ASSERT(c->pfnClearRootArguments != NULL);
    TEST_ASSERT(c->pfnAtomicCopyBufferRegion != NULL);
    TEST_ASSERT(c->pfnOMSetDepthBounds != NULL);
    TEST_ASSERT(c->pfnSetSamplePositions != NULL);
    TEST_ASSERT(c->pfnResourceResolveSubresourceRegion != NULL);
    TEST_ASSERT(c->pfnSetProtectedResourceSession != NULL);
    TEST_ASSERT(c->pfnWriteBufferImmediate != NULL);
    TEST_ASSERT(c->pfnSetViewInstanceMask != NULL);
}

static void VerifyCmdList0095Slots(const D3D12DDI_COMMAND_LIST_FUNCS_3D_0095 *c)
{
    TEST_ASSERT(c->pfnCloseCommandList != NULL);
    TEST_ASSERT(c->pfnResetCommandList != NULL);
    TEST_ASSERT(c->pfnDrawInstanced != NULL);
    TEST_ASSERT(c->pfnDrawIndexedInstanced != NULL);
    TEST_ASSERT(c->pfnDispatch != NULL);
    TEST_ASSERT(c->pfnClearUnorderedAccessViewUint != NULL);
    TEST_ASSERT(c->pfnClearUnorderedAccessViewFloat != NULL);
    TEST_ASSERT(c->pfnClearRenderTargetView != NULL);
    TEST_ASSERT(c->pfnClearDepthStencilView != NULL);
    TEST_ASSERT(c->pfnDiscardResource != NULL);
    TEST_ASSERT(c->pfnCopyTextureRegion != NULL);
    TEST_ASSERT(c->pfnResourceCopy != NULL);
    TEST_ASSERT(c->pfnCopyTiles != NULL);
    TEST_ASSERT(c->pfnCopyBufferRegion != NULL);
    TEST_ASSERT(c->pfnResourceResolveSubresource != NULL);
    TEST_ASSERT(c->pfnExecuteBundle != NULL);
    TEST_ASSERT(c->pfnExecuteIndirect != NULL);
    TEST_ASSERT(c->pfnResourceBarrier != NULL);
    TEST_ASSERT(c->pfnBlt != NULL);
    TEST_ASSERT(c->pfnPresent != NULL);
    TEST_ASSERT(c->pfnBeginQuery != NULL);
    TEST_ASSERT(c->pfnEndQuery != NULL);
    TEST_ASSERT(c->pfnResolveQueryData != NULL);
    TEST_ASSERT(c->pfnSetPredication != NULL);
    TEST_ASSERT(c->pfnIaSetTopology != NULL);
    TEST_ASSERT(c->pfnRsSetViewports != NULL);
    TEST_ASSERT(c->pfnRsSetScissorRects != NULL);
    TEST_ASSERT(c->pfnOmSetBlendFactor != NULL);
    TEST_ASSERT(c->pfnOmSetStencilRef != NULL);
    TEST_ASSERT(c->pfnOmSetFrontAndBackStencilRef != NULL);
    TEST_ASSERT(c->pfnSetPipelineState != NULL);
    TEST_ASSERT(c->pfnSetDescriptorHeaps != NULL);
    TEST_ASSERT(c->pfnSetComputeRootSignature != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootSignature != NULL);
    TEST_ASSERT(c->pfnSetComputeRootDescriptorTable != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootDescriptorTable != NULL);
    TEST_ASSERT(c->pfnSetComputeRoot32BitConstant != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRoot32BitConstant != NULL);
    TEST_ASSERT(c->pfnSetComputeRoot32BitConstants != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRoot32BitConstants != NULL);
    TEST_ASSERT(c->pfnSetComputeRootConstantBufferView != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootConstantBufferView != NULL);
    TEST_ASSERT(c->pfnSetComputeRootShaderResourceView != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootShaderResourceView != NULL);
    TEST_ASSERT(c->pfnSetComputeRootUnorderedAccessView != NULL);
    TEST_ASSERT(c->pfnSetGraphicsRootUnorderedAccessView != NULL);
    TEST_ASSERT(c->pfnIASetIndexBuffer != NULL);
    TEST_ASSERT(c->pfnIASetVertexBuffers != NULL);
    TEST_ASSERT(c->pfnSOSetTargets != NULL);
    TEST_ASSERT(c->pfnOMSetRenderTargets != NULL);
    TEST_ASSERT(c->pfnSetMarker != NULL);
    TEST_ASSERT(c->pfnClearRootArguments != NULL);
    TEST_ASSERT(c->pfnAtomicCopyBufferRegion != NULL);
    TEST_ASSERT(c->pfnOMSetDepthBounds != NULL);
    TEST_ASSERT(c->pfnSetSamplePositions != NULL);
    TEST_ASSERT(c->pfnResourceResolveSubresourceRegion != NULL);
    TEST_ASSERT(c->pfnSetProtectedResourceSession != NULL);
    TEST_ASSERT(c->pfnWriteBufferImmediate != NULL);
    TEST_ASSERT(c->pfnSetViewInstanceMask != NULL);
}

static void TestSuite1_AdapterAndDualDdiTables(HarnessCtx *ctx)
{
    g_TestsRun++;
    memset(ctx, 0, sizeof(*ctx));

    D3D12DDIARG_OPENADAPTER openArgs;
    memset(&openArgs, 0, sizeof(openArgs));
    openArgs.hRTAdapter.handle = (HANDLE)(uintptr_t)0x1001u;
    openArgs.pAdapterCallbacks = &ctx->adapterCallbacks;
    openArgs.pAdapterFuncs     = &ctx->adapterFuncs;

    HRESULT hr = OpenAdapter12(&openArgs);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(openArgs.hAdapter.pDrvPrivate != NULL);
    ctx->hAdapter = openArgs.hAdapter;

    TEST_ASSERT(ctx->adapterFuncs.pfnCalcPrivateDeviceSize != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnCreateDevice != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnCloseAdapter != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnGetSupportedVersions != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnGetCaps != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnGetOptionalDDITables != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnFillDDITable != NULL);
    TEST_ASSERT(ctx->adapterFuncs.pfnDestroyDevice != NULL);

    /* Query supported DDI versions: must contain BOTH 0098 (R8) and 0041 (R4) */
    UINT32 numVers = 0;
    hr = ctx->adapterFuncs.pfnGetSupportedVersions(ctx->hAdapter, &numVers, NULL);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(numVers >= 2u);

    UINT64 versions[8];
    memset(versions, 0, sizeof(versions));
    UINT32 cap = (numVers <= 8u) ? numVers : 8u;
    hr = ctx->adapterFuncs.pfnGetSupportedVersions(ctx->hAdapter, &cap, versions);
    TEST_ASSERT_EQ(hr, S_OK);
    bool has0098 = false, has0041 = false;
    for (UINT32 i = 0; i < cap; i++) {
        if (versions[i] == D3D12DDI_SUPPORTED_0098) has0098 = true;
        if (versions[i] == D3D12DDI_SUPPORTED_0041) has0041 = true;
    }
    TEST_ASSERT(has0098);
    TEST_ASSERT(has0041);

    /* Fill all 7 required DDI tables across 0098 (R8) and 0041 (R4) */
    D3D12DDI_HRTTABLE rtTable0;
    rtTable0.handle = (HANDLE)(uintptr_t)0x2001u;

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_DEVICE_CORE,
                                           &ctx->core0096, sizeof(ctx->core0096), 0, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    VerifyCore0096Slots(&ctx->core0096);

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_DEVICE_CORE,
                                           &ctx->core0040, sizeof(ctx->core0040), 0, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    VerifyCore0040Slots(&ctx->core0040);

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D,
                                           &ctx->cl0095, sizeof(ctx->cl0095), 0, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    VerifyCmdList0095Slots(&ctx->cl0095);

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D,
                                           &ctx->cl0040, sizeof(ctx->cl0040), 1, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    VerifyCmdList0040Slots(&ctx->cl0040);

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_0096_EXTENDED_FEATURES,
                                           &ctx->ext0096, sizeof(ctx->ext0096), 0, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(ctx->ext0096.pfnGetSupportedExtendedFeatures != NULL);
    TEST_ASSERT(ctx->ext0096.pfnGetSupportedExtendedFeatureVersions != NULL);
    TEST_ASSERT(ctx->ext0096.pfnEnableExtendedFeature != NULL);
    TEST_ASSERT(ctx->ext0096.pfnSetExtendedFeatureCallbacks != NULL);

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_0020_EXTENDED_FEATURES,
                                           &ctx->ext0021, sizeof(ctx->ext0021), 0, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(ctx->ext0021.pfnGetSupportedExtendedFeatures != NULL);
    TEST_ASSERT(ctx->ext0021.pfnGetSupportedExtendedFeatureVersions != NULL);
    TEST_ASSERT(ctx->ext0021.pfnEnableExtendedFeature != NULL);
    TEST_ASSERT(ctx->ext0021.pfnSetExtendedFeatureCallbacks != NULL);

    hr = ctx->adapterFuncs.pfnFillDDITable(ctx->hAdapter, D3D12DDI_TABLE_TYPE_COMMAND_QUEUE_3D,
                                           &ctx->queue0001, sizeof(ctx->queue0001), 0, rtTable0);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(ctx->queue0001.pfnExecuteCommandLists != NULL);
    TEST_ASSERT(ctx->queue0001.pfnUpdateTileMappings != NULL);
    TEST_ASSERT(ctx->queue0001.pfnCopyTileMappings != NULL);
    TEST_ASSERT(ctx->queue0001.pfnSignalFence != NULL);
    TEST_ASSERT(ctx->queue0001.pfnWaitForFence != NULL);

    /* Wire up WDDM KT + UM callbacks and call CreateDevice */
    ctx->ktCallbacks.pfnCreatePagingQueueCb                   = MockCreatePagingQueueCb;
    ctx->ktCallbacks.pfnDestroyPagingQueueCb                  = MockDestroyPagingQueueCb;
    ctx->ktCallbacks.pfnMakeResidentCb                        = MockMakeResidentCb;
    ctx->ktCallbacks.pfnCreateSynchronizationObject2Cb        = MockCreateSyncObj2Cb;
    ctx->ktCallbacks.pfnDestroySynchronizationObjectCb        = MockDestroySyncObjCb;
    ctx->ktCallbacks.pfnSignalSynchronizationObjectFromGpu2Cb = MockSignalSyncFromGpu2Cb;
    ctx->ktCallbacks.pfnWaitForSynchronizationObjectFromGpuCb = MockWaitSyncFromGpuCb;
    ctx->ktCallbacks.pfnSignalSynchronizationObjectFromCpuCb  = MockSignalSyncFromCpuCb;
    ctx->ktCallbacks.pfnWaitForSynchronizationObjectFromCpuCb = MockWaitSyncFromCpuCb;
    ctx->ktCallbacks.pfnEscapeCb                              = MockEscapeCb;
    ctx->ktCallbacks.pfnAllocateCb                            = MockKtAllocateCb;

    ctx->umCallbacks.pfnSetErrorCb                = MockSetErrorCb;
    ctx->umCallbacks.pfnSetCommandListErrorCb     = MockSetCommandListErrorCb;
    ctx->umCallbacks.pfnSetCommandListDDITableCb  = MockSetCommandListDDITableCb;
    ctx->umCallbacks.pfnCreateContextCb           = MockCreateContextCb;
    ctx->umCallbacks.pfnDestroyContextCb          = MockDestroyContextCb;
    ctx->umCallbacks.pfnAllocateCb                = MockUmAllocateCb;
    ctx->umCallbacks.pfnDeallocateCb              = MockUmDeallocateCb;

    D3D12DDIARG_CALCPRIVATEDEVICESIZE calcDev;
    memset(&calcDev, 0, sizeof(calcDev));
    calcDev.Interface = D3D12DDI_INTERFACE_VERSION;
    calcDev.Version   = D3D12DDI_BUILD_VERSION;
    SIZE_T devSz = ctx->adapterFuncs.pfnCalcPrivateDeviceSize(ctx->hAdapter, &calcDev);
    TEST_ASSERT(devSz > 0u);

    ctx->devStorage = calloc(1, devSz);
    TEST_ASSERT(ctx->devStorage != NULL);
    ctx->hDev.pDrvPrivate = ctx->devStorage;

    D3D12DDIARG_CREATEDEVICE_0003 createDev;
    memset(&createDev, 0, sizeof(createDev));
    createDev.hRTDevice.handle      = (HANDLE)(uintptr_t)0x3001u;
    createDev.Interface             = D3D12DDI_INTERFACE_VERSION;
    createDev.Version               = D3D12DDI_BUILD_VERSION;
    createDev.pKTCallbacks          = &ctx->ktCallbacks;
    createDev.hDrvDevice            = ctx->hDev;
    createDev.p12UMCallbacks_0022   = &ctx->umCallbacks;

    hr = ctx->adapterFuncs.pfnCreateDevice(ctx->hAdapter, &createDev);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.createPagingQueueCalls, 1u);
    TEST_ASSERT_EQ(g_Mock.deviceCreateCalls, 1u);
    TEST_ASSERT_EQ(g_Mock.deviceQueryCapsCalls, 1u);

    printf("[PASS] Suite 1: Adapter & Dual DDI Tables (0098 R8 & 0041 R4) + CreateDevice\n");
}

/* ============================================================================
 * Suite 2: Format Support & MSAA Verification
 * ============================================================================ */

static void TestSuite2_FormatSupportAndMsaa(HarnessCtx *ctx)
{
    g_TestsRun++;

    static const DXGI_FORMAT typelessMsaaFormats[] = {
        DXGI_FORMAT_R32_TYPELESS,
        DXGI_FORMAT_R24G8_TYPELESS,
        DXGI_FORMAT_R32G8X24_TYPELESS,
        DXGI_FORMAT_R8G8B8A8_TYPELESS,
        DXGI_FORMAT_B8G8R8A8_TYPELESS,
        DXGI_FORMAT_R16G16B16A16_TYPELESS,
    };

    for (size_t i = 0; i < sizeof(typelessMsaaFormats) / sizeof(typelessMsaaFormats[0]); i++) {
        DXGI_FORMAT fmt = typelessMsaaFormats[i];
        UINT support = 0u;
        ctx->core0096.pfnCheckFormatSupport(ctx->hDev, fmt, &support);
        TEST_ASSERT((support & D3D12DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET) != 0u);
        TEST_ASSERT((support & D3D12DDI_FORMAT_SUPPORT_TILED) != 0u);

        UINT qualityLevels = 0u;
        ctx->core0096.pfnCheckMultisampleQualityLevels(
            ctx->hDev, fmt, 4u, D3D12DDI_MULTISAMPLE_QUALITY_LEVEL_FLAG_NONE, &qualityLevels);
        TEST_ASSERT(qualityLevels > 0u);
    }

    /* B8G8R8X8_UNORM and B8G8R8X8_UNORM_SRGB must gain DISPLAY even though vkd3d omits it */
    static const DXGI_FORMAT xrgbFormats[] = {
        DXGI_FORMAT_B8G8R8X8_UNORM,
        DXGI_FORMAT_B8G8R8X8_UNORM_SRGB,
    };
    for (size_t i = 0; i < 2u; i++) {
        UINT support = 0u;
        ctx->core0096.pfnCheckFormatSupport(ctx->hDev, xrgbFormats[i], &support);
        TEST_ASSERT((support & D3D12DDI_FORMAT_SUPPORT_RENDERTARGET) != 0u);
        TEST_ASSERT((support & D3D12DDI_FORMAT_SUPPORT_DISPLAY) != 0u);
    }

    /* XR_BIAS gets D3D12DDI_FORMAT_SUPPORT_NOT_SUPPORTED and 0 MSAA quality levels */
    UINT xrSupport = 0u;
    ctx->core0096.pfnCheckFormatSupport(ctx->hDev, DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM, &xrSupport);
    TEST_ASSERT_EQ(xrSupport, D3D12DDI_FORMAT_SUPPORT_NOT_SUPPORTED);

    UINT xrMsaa = 99u;
    ctx->core0096.pfnCheckMultisampleQualityLevels(
        ctx->hDev, DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM, 4u,
        D3D12DDI_MULTISAMPLE_QUALITY_LEVEL_FLAG_NONE, &xrMsaa);
    TEST_ASSERT_EQ(xrMsaa, 0u);

    /* R8G8B8A8_UNORM standard typed format */
    UINT rgbaSupport = 0u;
    ctx->core0096.pfnCheckFormatSupport(ctx->hDev, DXGI_FORMAT_R8G8B8A8_UNORM, &rgbaSupport);
    TEST_ASSERT((rgbaSupport & D3D12DDI_FORMAT_SUPPORT_RENDERTARGET) != 0u);
    TEST_ASSERT((rgbaSupport & D3D12DDI_FORMAT_SUPPORT_BLENDABLE) != 0u);
    TEST_ASSERT((rgbaSupport & D3D12DDI_FORMAT_SUPPORT_DISPLAY) != 0u);
    TEST_ASSERT((rgbaSupport & D3D12DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET) != 0u);

    /* D32_FLOAT depth format: MSAA supported, RT & BLENDABLE stripped */
    UINT d32Support = 0u;
    ctx->core0096.pfnCheckFormatSupport(ctx->hDev, DXGI_FORMAT_D32_FLOAT, &d32Support);
    TEST_ASSERT((d32Support & D3D12DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET) != 0u);
    TEST_ASSERT_EQ(d32Support & D3D12DDI_FORMAT_SUPPORT_RENDERTARGET, 0u);
    TEST_ASSERT_EQ(d32Support & D3D12DDI_FORMAT_SUPPORT_BLENDABLE, 0u);

    /* Depth/stencil plane SRV cast-set guard: must trim MSAA RT and report 0 quality levels */
    UINT planeMsaa = 99u;
    ctx->core0096.pfnCheckMultisampleQualityLevels(
        ctx->hDev, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, 4u,
        D3D12DDI_MULTISAMPLE_QUALITY_LEVEL_FLAG_NONE, &planeMsaa);
    TEST_ASSERT_EQ(planeMsaa, 0u);

    printf("[PASS] Suite 2: Format Support & MSAA Verification\n");
}

/* ============================================================================
 * Suite 3: Heap, Resource, Placed Aliasing, Direct Primary, Shareable & Open
 * ============================================================================ */

static void TestSuite3_HeapResourcePrimaryAndOpen(HarnessCtx *ctx)
{
    g_TestsRun++;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 noProt = { NULL };
    D3D12DDI_HHEAP nullHeap = { NULL };
    D3D12DDI_HRESOURCE nullRes = { NULL };
    D3D12DDI_HRTRESOURCE nullRtRes = { NULL };

    /* --- Case A: Standalone Heap --- */
    D3D12DDIARG_CREATEHEAP_0001 hpArgsA;
    memset(&hpArgsA, 0, sizeof(hpArgsA));
    hpArgsA.ByteSize        = 256ULL * 1024ULL;
    hpArgsA.Alignment       = 65536ULL;
    hpArgsA.MemoryPool      = D3D12DDI_MEMORY_POOL_L0;
    hpArgsA.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    hpArgsA.Flags           = D3D12DDI_HEAP_FLAG_BUFFERS;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES szA =
        ctx->core0040.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, &hpArgsA, NULL, noProt);
    TEST_ASSERT(szA.Heap > 0u);
    TEST_ASSERT_EQ(szA.Resource, 0u);

    D3D12DDI_HHEAP hHeapA = AllocHeapHandle(szA.Heap);
    uint32_t prevHeapCreates = g_Mock.heapCreateCalls;
    HRESULT hr = ctx->core0040.pfnCreateHeapAndResource(
        ctx->hDev, &hpArgsA, hHeapA, nullRtRes, NULL, NULL, noProt, nullRes);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.heapCreateCalls, prevHeapCreates + 1u);
    TEST_ASSERT_EQ(g_Mock.lastHeapDesc.sizeBytes, 256ULL * 1024ULL);
    TEST_ASSERT_EQ(g_Mock.lastHeapDesc.ddiCpuPageProperty, 1u); /* 0-based DDI -> 1-based API */
    A740Vkd3dHeap *standaloneVkHeap = g_Mock.lastCreatedHeap;
    TEST_ASSERT(standaloneVkHeap != NULL);

    /* --- Case B1: Heap (< 64 KiB) + Buffer -> vkHeap created (64 KiB) & placed buffer at offset 0 --- */
    D3D12DDIARG_CREATEHEAP_0001 hpArgsB1;
    memset(&hpArgsB1, 0, sizeof(hpArgsB1));
    hpArgsB1.ByteSize        = 4096ULL; /* < 64 KiB */
    hpArgsB1.Alignment       = 65536ULL;
    hpArgsB1.MemoryPool      = D3D12DDI_MEMORY_POOL_L0;
    hpArgsB1.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_WRITE_COMBINE;
    hpArgsB1.Flags           = D3D12DDI_HEAP_FLAG_BUFFERS;

    D3D12DDIARG_CREATERESOURCE_0003 resArgsB1;
    memset(&resArgsB1, 0, sizeof(resArgsB1));
    resArgsB1.ResourceType         = D3D12DDI_RT_BUFFER;
    resArgsB1.Width                = 4096ULL;
    resArgsB1.Height               = 1u;
    resArgsB1.DepthOrArraySize     = 1u;
    resArgsB1.MipLevels            = 1u;
    resArgsB1.Format               = DXGI_FORMAT_UNKNOWN;
    resArgsB1.SampleDesc.Count     = 1u;
    resArgsB1.Layout               = D3D12DDI_TL_ROW_MAJOR;
    resArgsB1.InitialResourceState = D3D12DDI_RESOURCE_STATE_COMMON;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES szB1 =
        ctx->core0040.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, &hpArgsB1, &resArgsB1, noProt);
    D3D12DDI_HHEAP hHeapB1 = AllocHeapHandle(szB1.Heap);
    D3D12DDI_HRESOURCE hResB1 = AllocResHandle(szB1.Resource);

    uint32_t prevHeapB1 = g_Mock.heapCreateCalls;
    uint32_t prevPlacedB1 = g_Mock.resCreatePlacedCalls;
    uint32_t prevCommitB1 = g_Mock.resCreateCommittedCalls;
    hr = ctx->core0040.pfnCreateHeapAndResource(
        ctx->hDev, &hpArgsB1, hHeapB1, nullRtRes, &resArgsB1, NULL, noProt, hResB1);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.heapCreateCalls, prevHeapB1 + 1u);
    TEST_ASSERT_EQ(g_Mock.lastHeapDesc.sizeBytes, 65536ULL);
    TEST_ASSERT_EQ(g_Mock.resCreatePlacedCalls, prevPlacedB1 + 1u);
    TEST_ASSERT_EQ(g_Mock.lastPlacedOffset, 0ULL);
    TEST_ASSERT(g_Mock.lastPlacedHeap == g_Mock.lastCreatedHeap);
    TEST_ASSERT_EQ(g_Mock.resCreateCommittedCalls, prevCommitB1);

    /* --- Case B2: Heap (UINT64_MAX) + Buffer -> vkHeap created & placed buffer at offset 0 --- */
    D3D12DDIARG_CREATEHEAP_0001 hpArgsB2 = hpArgsB1;
    hpArgsB2.ByteSize = UINT64_MAX;
    D3D12DDIARG_CREATERESOURCE_0003 resArgsB2 = resArgsB1;
    resArgsB2.Width = 8192ULL;

    D3D12DDI_HHEAP hHeapB2 = AllocHeapHandle(szB1.Heap);
    D3D12DDI_HRESOURCE hResB2 = AllocResHandle(szB1.Resource);
    uint32_t prevHeapB2 = g_Mock.heapCreateCalls;
    uint32_t prevPlacedB2 = g_Mock.resCreatePlacedCalls;
    uint32_t prevCommitB2 = g_Mock.resCreateCommittedCalls;
    uint32_t prevAllocInfoB2 = g_Mock.getResAllocInfoCalls;

    hr = ctx->core0040.pfnCreateHeapAndResource(
        ctx->hDev, &hpArgsB2, hHeapB2, nullRtRes, &resArgsB2, NULL, noProt, hResB2);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.getResAllocInfoCalls, prevAllocInfoB2 + 1u);
    TEST_ASSERT_EQ(g_Mock.heapCreateCalls, prevHeapB2 + 1u);
    TEST_ASSERT_EQ(g_Mock.lastHeapDesc.sizeBytes, 65536ULL);
    TEST_ASSERT_EQ(g_Mock.resCreatePlacedCalls, prevPlacedB2 + 1u);
    TEST_ASSERT_EQ(g_Mock.lastPlacedOffset, 0ULL);
    TEST_ASSERT(g_Mock.lastPlacedHeap == g_Mock.lastCreatedHeap);
    TEST_ASSERT_EQ(g_Mock.resCreateCommittedCalls, prevCommitB2);

    ctx->core0040.pfnDestroyHeapAndResource(ctx->hDev, hHeapB1, hResB1);
    ctx->core0040.pfnDestroyHeapAndResource(ctx->hDev, hHeapB2, hResB2);
    free(hHeapB1.pDrvPrivate); free(hResB1.pDrvPrivate);
    free(hHeapB2.pDrvPrivate); free(hResB2.pDrvPrivate);

    /* --- Case C: Placed resource on existing heap + fail placed NEVER falls back to committed --- */
    D3D12DDIARG_CREATERESOURCE_0003 resArgsC = resArgsB1;
    resArgsC.Width = 16384ULL;
    resArgsC.ReuseBufferGPUVA.BaseAddress.UMD.Offset = 65536ULL;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES szC =
        ctx->core0040.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, NULL, &resArgsC, noProt);
    D3D12DDI_HRESOURCE hResC_ok = AllocResHandle(szC.Resource);
    hr = ctx->core0040.pfnCreateHeapAndResource(
        ctx->hDev, NULL, hHeapA, nullRtRes, &resArgsC, NULL, noProt, hResC_ok);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(g_Mock.lastPlacedHeap == standaloneVkHeap);
    TEST_ASSERT_EQ(g_Mock.lastPlacedOffset, 65536ULL);

    D3D12DDI_HRESOURCE hResC_fail = AllocResHandle(szC.Resource);
    uint32_t prevCommitC = g_Mock.resCreateCommittedCalls;
    g_Mock.failNextResCreatePlaced = true;
    hr = ctx->core0040.pfnCreateHeapAndResource(
        ctx->hDev, NULL, hHeapA, nullRtRes, &resArgsC, NULL, noProt, hResC_fail);
    TEST_ASSERT(FAILED(hr));
    TEST_ASSERT_EQ(g_Mock.resCreateCommittedCalls, prevCommitC); /* NEVER fell back to committed! */

    ctx->core0040.pfnDestroyHeapAndResource(ctx->hDev, nullHeap, hResC_ok);
    ctx->core0040.pfnDestroyHeapAndResource(ctx->hDev, hHeapA, nullRes);
    free(hResC_fail.pDrvPrivate);
    free(hResC_ok.pDrvPrivate);
    free(hHeapA.pDrvPrivate);

    /* --- DDI 0088 with NumCastableFormats != 0 -> E_NOTIMPL --- */
    DXGI_FORMAT castFmt = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    D3D12DDIARG_CREATERESOURCE_0088 resArgs88;
    memset(&resArgs88, 0, sizeof(resArgs88));
    resArgs88.ResourceType         = D3D12DDI_RT_TEXTURE2D;
    resArgs88.Width                = 256ULL;
    resArgs88.Height               = 256u;
    resArgs88.DepthOrArraySize     = 1u;
    resArgs88.MipLevels            = 1u;
    resArgs88.Format               = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    resArgs88.SampleDesc.Count     = 1u;
    resArgs88.Layout               = D3D12DDI_TL_UNDEFINED;
    resArgs88.InitialBarrierLayout = D3D12DDI_BARRIER_LAYOUT_COMMON;
    resArgs88.NumCastableFormats   = 1u;
    resArgs88.pCastableFormats     = &castFmt;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES sz88 =
        ctx->core0096.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, &hpArgsA, &resArgs88, noProt);
    D3D12DDI_HHEAP hHeap88 = AllocHeapHandle(sz88.Heap);
    D3D12DDI_HRESOURCE hRes88 = AllocResHandle(sz88.Resource);
    hr = ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpArgsA, hHeap88, nullRtRes, &resArgs88, NULL, noProt, hRes88);
    TEST_ASSERT_EQ(hr, E_NOTIMPL);
    free(hHeap88.pDrvPrivate);
    free(hRes88.pDrvPrivate);

    /* --- Swapchain Primary (D3D12DDI_HEAP_FLAG_PRIMARY) + MakeResident E_PENDING wait --- */
    D3D12DDIARG_CREATEHEAP_0001 hpPrimary;
    memset(&hpPrimary, 0, sizeof(hpPrimary));
    hpPrimary.ByteSize        = 0ULL;
    hpPrimary.Alignment       = 65536ULL;
    hpPrimary.MemoryPool      = D3D12DDI_MEMORY_POOL_L0;
    hpPrimary.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    hpPrimary.Flags           = (D3D12DDI_HEAP_FLAGS)(D3D12DDI_HEAP_FLAG_PRIMARY | D3D12DDI_HEAP_FLAG_RT_DS_TEXTURES);

    D3D12DDIARG_CREATERESOURCE_0088 resPrimary;
    memset(&resPrimary, 0, sizeof(resPrimary));
    resPrimary.ResourceType         = D3D12DDI_RT_TEXTURE2D;
    resPrimary.Width                = 1920ULL;
    resPrimary.Height               = 1080u;
    resPrimary.DepthOrArraySize     = 1u;
    resPrimary.MipLevels            = 1u;
    resPrimary.Format               = DXGI_FORMAT_B8G8R8A8_UNORM;
    resPrimary.SampleDesc.Count     = 1u;
    resPrimary.Layout               = D3D12DDI_TL_UNDEFINED;
    resPrimary.Flags                = (D3D12DDI_RESOURCE_FLAGS_0003)(
        D3D12DDI_RESOURCE_FLAG_0003_RENDER_TARGET | D3D12DDI_RESOURCE_FLAG_0003_SHADER_RESOURCE);
    resPrimary.InitialBarrierLayout = D3D12DDI_BARRIER_LAYOUT_PRESENT;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES szPrim =
        ctx->core0096.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, &hpPrimary, &resPrimary, noProt);
    ctx->primaryHeap = AllocHeapHandle(szPrim.Heap);
    ctx->primaryRes  = AllocResHandle(szPrim.Resource);

    D3D12DDI_HRTRESOURCE rtPrim;
    rtPrim.handle = (HANDLE)(uintptr_t)0x4100u;

    uint32_t prevLinExt = g_Mock.resCreateLinearExternalCalls;
    uint32_t prevUmAlloc = g_Mock.umAllocateCalls;
    uint32_t prevMakeRes = g_Mock.makeResidentCalls;
    uint32_t prevWaitCpu = g_Mock.waitFromCpuCalls;
    g_Mock.makeResidentReturnPendingOnce = true;
    g_Mock.makeResidentPendingFenceVal   = 0x77ULL;

    hr = ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpPrimary, ctx->primaryHeap, rtPrim, &resPrimary, NULL, noProt, ctx->primaryRes);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt + 1u);
    TEST_ASSERT_EQ(g_Mock.lastLinearExtImportGem, 0u);
    TEST_ASSERT_EQ(g_Mock.umAllocateCalls, prevUmAlloc + 1u);
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.magic, TOPAZGPU_ALLOC_MAGIC);
    TEST_ASSERT((g_Mock.lastTopazAlloc.flags & TOPAZGPU_ALLOC_F_PRIMARY) != 0u);
    TEST_ASSERT((g_Mock.lastTopazAlloc.flags & TOPAZGPU_ALLOC_F_D3D12) != 0u);
    TEST_ASSERT_NE(g_Mock.lastTopazAlloc.reserved[0], 0u); /* Gallium pipe_format */
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.reserved[0], 54u); /* PIPE_FORMAT_B8G8R8A8_UNORM */
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.reserved[2], 0u); /* no NV12 UV GEM collision */
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.reserved[3], 0x01u); /* D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET */
    TEST_ASSERT_EQ(g_Mock.makeResidentCalls, prevMakeRes + 1u);
    TEST_ASSERT_EQ(g_Mock.waitFromCpuCalls, prevWaitCpu + 1u);
    TEST_ASSERT_EQ(g_Mock.lastWaitFromCpuObj, g_Mock.pagingSyncObjHandle);
    TEST_ASSERT_EQ(g_Mock.lastWaitFromCpuVal, 0x77ULL);

    ctx->primaryKmtAlloc = ctx->core0096.pfnCheckResourceAllocationHandle(ctx->hDev, ctx->primaryRes);
    TEST_ASSERT_EQ(ctx->primaryKmtAlloc, g_Mock.lastUmAllocHandle);

    /* --- Shareable Texture (9On12 FLIPEX / 11On12) --- */
    D3D12DDIARG_CREATEHEAP_0001 hpShare = hpPrimary;
    hpShare.Flags = D3D12DDI_HEAP_FLAG_RT_DS_TEXTURES;
    D3D12DDIARG_CREATERESOURCE_0088 resShare = resPrimary;
    resShare.Width  = 1280ULL;
    resShare.Height = 720u;
    resShare.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    resShare.Flags  = (D3D12DDI_RESOURCE_FLAGS_0003)(
        D3D12DDI_RESOURCE_FLAG_0003_RENDER_TARGET |
        D3D12DDI_RESOURCE_FLAG_0003_SIMULTANEOUS_ACCESS |
        D3D12DDI_RESOURCE_FLAG_0003_SHADER_RESOURCE);

    D3D12DDI_HHEAP hHeapSh = AllocHeapHandle(szPrim.Heap);
    D3D12DDI_HRESOURCE hResSh = AllocResHandle(szPrim.Resource);
    D3D12DDI_HRTRESOURCE rtSh = { (HANDLE)(uintptr_t)0x4101u };
    prevLinExt = g_Mock.resCreateLinearExternalCalls;
    prevMakeRes = g_Mock.makeResidentCalls;

    hr = ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpShare, hHeapSh, rtSh, &resShare, NULL, noProt, hResSh);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt + 1u);
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.flags & TOPAZGPU_ALLOC_F_PRIMARY, 0u);
    TEST_ASSERT((g_Mock.lastTopazAlloc.flags & TOPAZGPU_ALLOC_F_D3D12) != 0u);
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.reserved[0], 53u); /* PIPE_FORMAT_R8G8B8A8_UNORM */
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.reserved[2], 0u);
    TEST_ASSERT_EQ(g_Mock.lastTopazAlloc.reserved[3], 0x21u); /* RT | SIMULTANEOUS_ACCESS */
    TEST_ASSERT_EQ(g_Mock.makeResidentCalls, prevMakeRes + 1u);

    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hHeapSh, hResSh);
    free(hHeapSh.pDrvPrivate);
    free(hResSh.pDrvPrivate);

    /* --- OpenHeapAndResource (0003 & 0043) + Heap-only Open --- */
    struct topazgpu_alloc openPriv;
    memset(&openPriv, 0, sizeof(openPriv));
    openPriv.magic       = TOPAZGPU_ALLOC_MAGIC;
    openPriv.kind        = TOPAZGPU_ALLOC_UMD;
    openPriv.width       = 1920u;
    openPriv.height      = 1080u;
    openPriv.pitch       = 7680u;
    openPriv.format      = 21u;
    openPriv.bo          = 0x777u;
    openPriv.size        = 1920u * 1080u * 4u;
    openPriv.flags       = TOPAZGPU_ALLOC_F_D3D12;
    openPriv.reserved[0] = 54u;
    openPriv.reserved[1] = (unsigned)DXGI_FORMAT_B8G8R8A8_UNORM;
    openPriv.reserved[2] = 0u;
    openPriv.reserved[3] = 0x21u; /* ALLOW_RENDER_TARGET | ALLOW_SIMULTANEOUS_ACCESS */

    D3DDDI_OPENALLOCATIONINFO openAllocInfo;
    memset(&openAllocInfo, 0, sizeof(openAllocInfo));
    openAllocInfo.hAllocation           = 0x9001u;
    openAllocInfo.pPrivateDriverData    = &openPriv;
    openAllocInfo.PrivateDriverDataSize = sizeof(openPriv);

    D3D12DDIARG_OPENHEAP_0003 openArgs;
    memset(&openArgs, 0, sizeof(openArgs));
    openArgs.NumAllocations       = 1u;
    openArgs.pOpenAllocationInfo  = &openAllocInfo;
    openArgs.InitialResourceState = D3D12DDI_RESOURCE_STATE_COMMON;

    /* 0003 open (R4 core0040) */
    D3D12DDI_HEAP_AND_RESOURCE_SIZES szOpen03 =
        ctx->core0040.pfnCalcPrivateOpenedHeapAndResourceSizes(ctx->hDev, &openArgs);
    D3D12DDI_HHEAP hOpenHeap03 = AllocHeapHandle(szOpen03.Heap);
    D3D12DDI_HRESOURCE hOpenRes03 = AllocResHandle(szOpen03.Resource);
    D3D12DDI_HRTRESOURCE rtOpen03 = { (HANDLE)(uintptr_t)0x4201u };

    prevLinExt  = g_Mock.resCreateLinearExternalCalls;
    prevMakeRes = g_Mock.makeResidentCalls;
    hr = ctx->core0040.pfnOpenHeapAndResource(ctx->hDev, &openArgs, hOpenHeap03, rtOpen03, hOpenRes03);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt + 1u);
    TEST_ASSERT_EQ(g_Mock.lastLinearExtImportGem, 0x777u);
    TEST_ASSERT_EQ(g_Mock.lastLinearExtDesc.d3d12Flags, 0x21u);
    TEST_ASSERT_EQ(g_Mock.makeResidentCalls, prevMakeRes + 1u);
    TEST_ASSERT_EQ(g_Mock.lastMakeResidentAlloc, 0x9001u);

    uint32_t prevDealloc = g_Mock.umDeallocateCalls;
    ctx->core0040.pfnDestroyHeapAndResource(ctx->hDev, hOpenHeap03, hOpenRes03);
    TEST_ASSERT_EQ(g_Mock.umDeallocateCalls, prevDealloc); /* opened alloc is runtime-owned */
    free(hOpenHeap03.pDrvPrivate);
    free(hOpenRes03.pDrvPrivate);

    /* 0043 open (R8 core0096) */
    openAllocInfo.hAllocation = 0x9002u;
    D3D12DDI_HEAP_AND_RESOURCE_SIZES szOpen43 =
        ctx->core0096.pfnCalcPrivateOpenedHeapAndResourceSizes(ctx->hDev, &openArgs, noProt);
    D3D12DDI_HHEAP hOpenHeap43 = AllocHeapHandle(szOpen43.Heap);
    D3D12DDI_HRESOURCE hOpenRes43 = AllocResHandle(szOpen43.Resource);
    D3D12DDI_HRTRESOURCE rtOpen43 = { (HANDLE)(uintptr_t)0x4202u };

    prevLinExt  = g_Mock.resCreateLinearExternalCalls;
    prevMakeRes = g_Mock.makeResidentCalls;
    hr = ctx->core0096.pfnOpenHeapAndResource(ctx->hDev, &openArgs, hOpenHeap43, rtOpen43, noProt, hOpenRes43);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt + 1u);
    TEST_ASSERT_EQ(g_Mock.lastLinearExtImportGem, 0x777u);
    TEST_ASSERT_EQ(g_Mock.lastLinearExtDesc.d3d12Flags, 0x21u);
    TEST_ASSERT_EQ(g_Mock.makeResidentCalls, prevMakeRes + 1u);
    TEST_ASSERT_EQ(g_Mock.lastMakeResidentAlloc, 0x9002u);

    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hOpenHeap43, hOpenRes43);
    free(hOpenHeap43.pDrvPrivate);
    free(hOpenRes43.pDrvPrivate);

    /* Heap-only open (hRes == NULL) succeeds cleanly without texture import */
    openAllocInfo.hAllocation = 0x9003u;
    D3D12DDI_HHEAP hOpenHeapOnly = AllocHeapHandle(szOpen43.Heap);
    prevLinExt  = g_Mock.resCreateLinearExternalCalls;
    prevMakeRes = g_Mock.makeResidentCalls;
    hr = ctx->core0096.pfnOpenHeapAndResource(ctx->hDev, &openArgs, hOpenHeapOnly, nullRtRes, noProt, nullRes);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt); /* no texture import */
    TEST_ASSERT_EQ(g_Mock.makeResidentCalls, prevMakeRes + 1u);
    TEST_ASSERT_EQ(g_Mock.lastMakeResidentAlloc, 0x9003u);

    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hOpenHeapOnly, nullRes);
    free(hOpenHeapOnly.pDrvPrivate);

    printf("[PASS] Suite 3: Heap, Resource, Placed Aliasing, Primary, Shareable & OpenHeapAndResource\n");
}

/* ============================================================================
 * Suite 4: CPU-Visible Textures, MapHeap/UnmapHeap, CheckSubresourceInfo, ECL Flush
 * ============================================================================ */

static void TestSuite4_CpuVisibleTexturesAndFlush(HarnessCtx *ctx)
{
    g_TestsRun++;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 noProt = { NULL };

    /* Create a temporary Direct command queue + command list for ECL flush verification */
    D3D12DDIARG_CREATECOMMANDQUEUE_0050 qArgs;
    memset(&qArgs, 0, sizeof(qArgs));
    qArgs.QueueFlags         = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    qArgs.NodeMask           = 1u;
    qArgs.QueueCreationFlags = D3D12DDI_COMMAND_QUEUE_CREATION_FLAG_NONE;

    SIZE_T qSz = ctx->core0096.pfnCalcPrivateCommandQueueSize(ctx->hDev, &qArgs);
    D3D12DDI_HCOMMANDQUEUE hQueue = { calloc(1, qSz) };
    D3D12DDI_HRTCOMMANDQUEUE hRTQueue = { (HANDLE)(uintptr_t)0x6100u };
    HRESULT hr = ctx->core0096.pfnCreateCommandQueue(ctx->hDev, &qArgs, hQueue, hRTQueue);
    TEST_ASSERT_EQ(hr, S_OK);

    D3D12DDIARG_CREATE_COMMAND_LIST_0040 clArgs;
    memset(&clArgs, 0, sizeof(clArgs));
    clArgs.Type       = D3D12DDI_COMMAND_LIST_TYPE_DIRECT;
    clArgs.QueueFlags = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    clArgs.NodeMask   = 1u;

    SIZE_T clSz = ctx->core0096.pfnCalcPrivateCommandListSize(ctx->hDev, &clArgs);
    D3D12DDI_HCOMMANDLIST hCl = { calloc(1, clSz) };
    D3D12DDI_HRTCOMMANDLIST hRTCl = { (HANDLE)(uintptr_t)0x6101u };
    hr = ctx->core0096.pfnCreateCommandList(ctx->hDev, &clArgs, hCl, hRTCl);
    TEST_ASSERT_EQ(hr, S_OK);

    D3D12DDIARG_RESETCOMMANDLIST_0040 resetArgs;
    memset(&resetArgs, 0, sizeof(resetArgs));

    /* Helper desc for 256x256 R8G8B8A8_UNORM committed texture */
    D3D12DDIARG_CREATERESOURCE_0088 texDesc;
    memset(&texDesc, 0, sizeof(texDesc));
    texDesc.ResourceType         = D3D12DDI_RT_TEXTURE2D;
    texDesc.Width                = 256ULL;
    texDesc.Height               = 256u;
    texDesc.DepthOrArraySize     = 1u;
    texDesc.MipLevels            = 4u;
    texDesc.Format               = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count     = 1u;
    texDesc.Layout               = D3D12DDI_TL_UNDEFINED;
    texDesc.Flags                = D3D12DDI_RESOURCE_FLAG_0003_SHADER_RESOURCE;
    texDesc.InitialBarrierLayout = D3D12DDI_BARRIER_LAYOUT_COMMON;

    /* 1) GPU-only texture MapHeap -> *ppData == NULL and returns S_OK */
    D3D12DDIARG_CREATEHEAP_0001 hpGpu;
    memset(&hpGpu, 0, sizeof(hpGpu));
    hpGpu.Alignment       = 65536ULL;
    hpGpu.MemoryPool      = D3D12DDI_MEMORY_POOL_L0;
    hpGpu.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    hpGpu.Flags           = D3D12DDI_HEAP_FLAG_NON_RT_DS_TEXTURES;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES texSizes =
        ctx->core0096.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, &hpGpu, &texDesc, noProt);
    D3D12DDI_HHEAP hHeapGpu = AllocHeapHandle(texSizes.Heap);
    D3D12DDI_HRESOURCE hResGpu = AllocResHandle(texSizes.Resource);
    D3D12DDI_HRTRESOURCE rtGpu = { (HANDLE)(uintptr_t)0x6201u };
    hr = ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpGpu, hHeapGpu, rtGpu, &texDesc, NULL, noProt, hResGpu);
    TEST_ASSERT_EQ(hr, S_OK);

    void *mappedPtr = (void *)(uintptr_t)0xDEADBEEFu;
    hr = ctx->core0096.pfnMapHeap(ctx->hDev, hHeapGpu, &mappedPtr);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(mappedPtr == NULL);

    /* 2) WRITE_COMBINE texture: MapHeap -> ECL flushes -> UnmapHeap flushes & untracks */
    D3D12DDIARG_CREATEHEAP_0001 hpWc = hpGpu;
    hpWc.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_WRITE_COMBINE;

    D3D12DDI_HHEAP hHeapWc = AllocHeapHandle(texSizes.Heap);
    D3D12DDI_HRESOURCE hResWc = AllocResHandle(texSizes.Resource);
    D3D12DDI_HRTRESOURCE rtWc = { (HANDLE)(uintptr_t)0x6202u };
    hr = ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpWc, hHeapWc, rtWc, &texDesc, NULL, noProt, hResWc);
    TEST_ASSERT_EQ(hr, S_OK);
    A740Vkd3dResource *wcVkRes = g_Mock.lastCreatedRes;
    TEST_ASSERT(wcVkRes != NULL);

    mappedPtr = NULL;
    hr = ctx->core0096.pfnMapHeap(ctx->hDev, hHeapWc, &mappedPtr);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(mappedPtr != NULL);

    ctx->cl0095.pfnResetCommandList(hCl, &resetArgs);
    ctx->cl0095.pfnCloseCommandList(hCl);
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    TEST_ASSERT_EQ(wcVkRes->flushCount, 1u);

    /* Second ECL while persistently mapped -> still flushes WRITE_COMBINE */
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    TEST_ASSERT_EQ(wcVkRes->flushCount, 2u);

    /* UnmapHeap flushes and untracks */
    ctx->core0096.pfnUnmapHeap(ctx->hDev, hHeapWc);
    TEST_ASSERT_EQ(wcVkRes->flushCount, 3u);
    TEST_ASSERT_EQ(wcVkRes->unmapCount, 1u);

    /* Subsequent ECL after UnmapHeap MUST NOT flush */
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    TEST_ASSERT_EQ(wcVkRes->flushCount, 3u);

    /* 3) WRITE_BACK texture: MapHeap -> CopyTextureRegion (GPU write) -> ECL -> no clobber on follow-up ECL/Unmap */
    D3D12DDIARG_CREATEHEAP_0001 hpWb = hpGpu;
    hpWb.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_WRITE_BACK;

    D3D12DDI_HHEAP hHeapWb = AllocHeapHandle(texSizes.Heap);
    D3D12DDI_HRESOURCE hResWb = AllocResHandle(texSizes.Resource);
    D3D12DDI_HRTRESOURCE rtWb = { (HANDLE)(uintptr_t)0x6203u };
    hr = ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpWb, hHeapWb, rtWb, &texDesc, NULL, noProt, hResWb);
    TEST_ASSERT_EQ(hr, S_OK);
    A740Vkd3dResource *wbVkRes = g_Mock.lastCreatedRes;
    TEST_ASSERT(wbVkRes != NULL);

    mappedPtr = NULL;
    hr = ctx->core0096.pfnMapHeap(ctx->hDev, hHeapWb, &mappedPtr);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(mappedPtr != NULL);

    ctx->cl0095.pfnResetCommandList(hCl, &resetArgs);
    D3D12DDIARG_BUFFER_PLACEMENT dstPl;
    memset(&dstPl, 0, sizeof(dstPl));
    dstPl.BaseAddress.UMD.hResource = hResWb;
    dstPl.BaseAddress.UMD.Offset    = 0ULL;
    D3D12DDIARG_BUFFER_PLACEMENT srcPl;
    memset(&srcPl, 0, sizeof(srcPl));
    srcPl.BaseAddress.UMD.hResource = hResGpu;
    srcPl.BaseAddress.UMD.Offset    = 0ULL;
    D3D12DDIARG_PLACED_RESOURCE subLoc;
    subLoc.Layout  = D3D12DDI_RL_SELECT_SUBRESOURCE;
    subLoc.pLayout = NULL;

    ctx->cl0095.pfnCopyTextureRegion(hCl, &dstPl, subLoc, 0u, 0u, 0u, &srcPl, subLoc, NULL);
    ctx->cl0095.pfnCloseCommandList(hCl);

    /* First ECL executes the GPU copy into wbTex (flushes pre-copy CPU dirtiness & clears cpuWriteDirty) */
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    TEST_ASSERT_EQ(wbVkRes->flushCount, 1u);

    /* Subsequent ECL while still mapped for CPU readback MUST NOT clobber GPU results with CPU flush */
    ctx->cl0095.pfnResetCommandList(hCl, &resetArgs);
    ctx->cl0095.pfnCloseCommandList(hCl);
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    TEST_ASSERT_EQ(wbVkRes->flushCount, 1u);

    /* UnmapHeap on GPU-written WRITE_BACK texture MUST NOT clobber GPU results either */
    ctx->core0096.pfnUnmapHeap(ctx->hDev, hHeapWb);
    TEST_ASSERT_EQ(wbVkRes->flushCount, 1u);
    TEST_ASSERT_EQ(wbVkRes->unmapCount, 1u);

    /* 4) CheckSubresourceInfo queries A740Vkd3dResGetSubresourceLayout and returns exact layout */
    D3D12DDI_SUBRESOURCE_INFO subInfo;
    memset(&subInfo, 0, sizeof(subInfo));
    uint32_t prevSubCalls = g_Mock.resGetSubresourceLayoutCalls;
    ctx->core0096.pfnCheckSubresourceInfo(ctx->hDev, hResWc, 2u, &subInfo);
    TEST_ASSERT_EQ(g_Mock.resGetSubresourceLayoutCalls, prevSubCalls + 1u);
    TEST_ASSERT_EQ(g_Mock.lastSubresourceQueried, 2u);
    TEST_ASSERT_EQ(subInfo.Offset, 4096ULL * 2ULL);
    TEST_ASSERT_EQ(subInfo.RowStride, 1024ULL);
    TEST_ASSERT_EQ(subInfo.DepthStride, 1024ULL * 64ULL);

    /* Cleanup Suite 4 temporary objects */
    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hHeapWb, hResWb);
    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hHeapWc, hResWc);
    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hHeapGpu, hResGpu);
    ctx->core0096.pfnDestroyCommandList(ctx->hDev, hCl);
    ctx->core0096.pfnDestroyCommandQueue(ctx->hDev, hQueue);
    free(hHeapWb.pDrvPrivate);  free(hResWb.pDrvPrivate);
    free(hHeapWc.pDrvPrivate);  free(hResWc.pDrvPrivate);
    free(hHeapGpu.pDrvPrivate); free(hResGpu.pDrvPrivate);
    free(hCl.pDrvPrivate);
    free(hQueue.pDrvPrivate);

    printf("[PASS] Suite 4: CPU-Visible Textures, MapHeap/UnmapHeap, CheckSubresourceInfo & ECL Flush\n");
}

/* ============================================================================
 * Suite 5: PSOs, SO-without-GS, Compute Error Guard & Pipeline Library HRESULTs
 * ============================================================================ */

static void TestSuite5_PsoSoAndPipelineLibrary(HarnessCtx *ctx)
{
    g_TestsRun++;

    /* Create a minimal Root Signature */
    D3D12DDI_ROOT_SIGNATURE_0013 rsDesc;
    memset(&rsDesc, 0, sizeof(rsDesc));
    D3D12DDIARG_CREATE_ROOT_SIGNATURE_0013 rsArgs;
    memset(&rsArgs, 0, sizeof(rsArgs));
    rsArgs.Version            = D3D12DDI_ROOT_SIGNATURE_VERSION_1_1;
    rsArgs.pRootSignature_1_1 = &rsDesc;

    SIZE_T rsSz = ctx->core0096.pfnCalcPrivateRootSignatureSize(ctx->hDev, &rsArgs);
    D3D12DDI_HROOTSIGNATURE hRs = { calloc(1, rsSz) };
    HRESULT hr = ctx->core0096.pfnCreateRootSignature(ctx->hDev, &rsArgs, hRs);
    TEST_ASSERT_EQ(hr, S_OK);

    /* Minimal valid SM5 raw shader token streams (dwords = 4 at code[1]) */
    static const uint32_t kDummyVsSm5[4] = { 0x00010050u, 4u, 0u, 0u };
    static const uint32_t kDummyPsSm5[4] = { 0x00000050u, 4u, 0u, 0u };
    static const uint32_t kDummyCsSm5[4] = { 0x00050050u, 4u, 0u, 0u };

    D3D12DDIARG_CREATE_SHADER_0026 shNullCsArgs;
    memset(&shNullCsArgs, 0, sizeof(shNullCsArgs));
    shNullCsArgs.pShaderCode = NULL;

    SIZE_T shSz = ctx->core0096.pfnCalcPrivateShaderSize(ctx->hDev, &shNullCsArgs);

    /* 1) Compute PSO with NULL bytecode -> E_INVALIDARG and NEVER calls A740Vkd3dGraphicsPsoCreate */
    D3D12DDI_HSHADER hNullCs = { calloc(1, shSz) };
    uint32_t prevErrs = g_Mock.setErrorCalls;
    ctx->core0096.pfnCreateComputeShader(ctx->hDev, &shNullCsArgs, hNullCs);
    TEST_ASSERT_EQ(g_Mock.setErrorCalls, prevErrs + 1u);
    TEST_ASSERT_EQ(g_Mock.lastDeviceError, E_INVALIDARG);

    D3D12DDIARG_CREATE_PIPELINE_STATE_0075 csNullPsoArgs;
    memset(&csNullPsoArgs, 0, sizeof(csNullPsoArgs));
    csNullPsoArgs.hComputeShader = hNullCs;
    csNullPsoArgs.hRootSignature = hRs;

    SIZE_T psoSz = ctx->core0096.pfnCalcPrivatePipelineStateSize(ctx->hDev, &csNullPsoArgs);
    D3D12DDI_HPIPELINESTATE hPso = { calloc(1, psoSz) };
    D3D12DDI_HRTPIPELINESTATE hRTPso = { (HANDLE)(uintptr_t)0x7100u };

    uint32_t prevGfxPso = g_Mock.graphicsPsoCreateCalls;
    uint32_t prevCmpPso = g_Mock.computePsoCreateCalls;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &csNullPsoArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, E_INVALIDARG);
    TEST_ASSERT_EQ(g_Mock.graphicsPsoCreateCalls, prevGfxPso); /* MUST NOT fall through to Graphics PSO! */
    TEST_ASSERT_EQ(g_Mock.computePsoCreateCalls, prevCmpPso);

    /* 2) Graphics PSO with NULL DepthStencilState -> depthEnable == 1 */
    D3D12DDIARG_STAGE_IO_SIGNATURES vsIo;
    memset(&vsIo, 0, sizeof(vsIo));
    D3D12DDIARG_SIGNATURE_ENTRY_0012 vsOutSigs[2];
    memset(vsOutSigs, 0, sizeof(vsOutSigs));
    vsOutSigs[0].SystemValue           = D3D10_SB_NAME_POSITION;
    vsOutSigs[0].Register              = 0u;
    vsOutSigs[0].Mask                  = 0xFu;
    vsOutSigs[0].Stream                = 0u;
    vsOutSigs[0].RegisterComponentType = D3D10_SB_REGISTER_COMPONENT_FLOAT32;
    vsOutSigs[1].SystemValue           = D3D10_SB_NAME_UNDEFINED;
    vsOutSigs[1].Register              = 1u;
    vsOutSigs[1].Mask                  = 0x7u;
    vsOutSigs[1].Stream                = 0u;
    vsOutSigs[1].RegisterComponentType = D3D10_SB_REGISTER_COMPONENT_FLOAT32;
    vsIo.pOutputSignature          = vsOutSigs;
    vsIo.NumOutputSignatureEntries = 2u;

    D3D12DDIARG_CREATE_SHADER_0026 vsArgs;
    memset(&vsArgs, 0, sizeof(vsArgs));
    vsArgs.pShaderCode           = kDummyVsSm5;
    vsArgs.IOSignatures.Standard = &vsIo;
    D3D12DDI_HSHADER hVs = { calloc(1, shSz) };
    ctx->core0096.pfnCreateVertexShader(ctx->hDev, &vsArgs, hVs);

    D3D12DDIARG_CREATE_SHADER_0026 psArgs;
    memset(&psArgs, 0, sizeof(psArgs));
    psArgs.pShaderCode = kDummyPsSm5;
    D3D12DDI_HSHADER hPs = { calloc(1, shSz) };
    ctx->core0096.pfnCreatePixelShader(ctx->hDev, &psArgs, hPs);

    D3D12DDIARG_CREATE_PIPELINE_STATE_0075 gfxPsoArgs;
    memset(&gfxPsoArgs, 0, sizeof(gfxPsoArgs));
    gfxPsoArgs.hVertexShader         = hVs;
    gfxPsoArgs.hPixelShader          = hPs;
    gfxPsoArgs.hRootSignature        = hRs;
    gfxPsoArgs.hDepthStencilState.pDrvPrivate = NULL; /* Explicitly NULL -> default depthEnable == 1 */
    gfxPsoArgs.SampleMask            = 0xFFFFFFFFu;
    gfxPsoArgs.IBStripCutValue       = D3D12DDI_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    gfxPsoArgs.PrimitiveTopologyType = D3D12DDI_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    gfxPsoArgs.NumRenderTargets      = 1u;
    gfxPsoArgs.RTVFormats[0]         = DXGI_FORMAT_R8G8B8A8_UNORM;
    gfxPsoArgs.DSVFormat             = DXGI_FORMAT_D32_FLOAT;
    gfxPsoArgs.SampleDesc.Count      = 1u;

    prevGfxPso = g_Mock.graphicsPsoCreateCalls;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &gfxPsoArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.graphicsPsoCreateCalls, prevGfxPso + 1u);
    TEST_ASSERT_EQ(g_Mock.lastGfxPsoDesc.depthStencil.depthEnable, 1u);
    ctx->core0096.pfnDestroyPipelineState(ctx->hDev, hPso);

    /* 3) Graphics PSO with D12CreateGsSo_0026(pShaderCode == NULL) + padding gap RegisterIndex == 0xFFFFFFFF */
    D3D12DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY soDecl[3];
    memset(soDecl, 0, sizeof(soDecl));
    soDecl[0].Stream        = 0u;
    soDecl[0].OutputSlot    = 0u;
    soDecl[0].RegisterIndex = 0u;
    soDecl[0].RegisterMask  = 0xFu; /* SV_Position xyzw */
    soDecl[1].Stream        = 0u;
    soDecl[1].OutputSlot    = 0u;
    soDecl[1].RegisterIndex = 0xFFFFFFFFu; /* Padding gap! */
    soDecl[1].RegisterMask  = 0x3u; /* 2 components */
    soDecl[2].Stream        = 0u;
    soDecl[2].OutputSlot    = 0u;
    soDecl[2].RegisterIndex = 1u;
    soDecl[2].RegisterMask  = 0x7u; /* __WDDM_REG__ xyz */

    const UINT soStrides[1] = { 36u };
    D3D12DDIARG_CREATE_GEOMETRY_SHADER_WITH_STREAM_OUTPUT_0026 gsSoArgs;
    memset(&gsSoArgs, 0, sizeof(gsSoArgs));
    gsSoArgs.CreateShader.pShaderCode           = NULL; /* SO-without-GS! */
    gsSoArgs.CreateShader.IOSignatures.Standard = &vsIo;
    gsSoArgs.pOutputStreamDecl                  = soDecl;
    gsSoArgs.NumEntries                         = 3u;
    gsSoArgs.BufferStridesInBytes               = soStrides;
    gsSoArgs.NumStrides                         = 1u;
    gsSoArgs.RasterizedStream                   = 0u;

    SIZE_T gsSoSz = ctx->core0096.pfnCalcPrivateGeometryShaderWithStreamOutput(ctx->hDev, &gsSoArgs);
    D3D12DDI_HSHADER hGsSo = { calloc(1, gsSoSz) };

    prevErrs = g_Mock.setErrorCalls;
    ctx->core0096.pfnCreateGeometryShaderWithStreamOutput(ctx->hDev, &gsSoArgs, hGsSo);
    TEST_ASSERT_EQ(g_Mock.setErrorCalls, prevErrs); /* NULL bytecode MUST be valid for SO-without-GS */

    D3D12DDIARG_CREATE_PIPELINE_STATE_0075 soPsoArgs = gfxPsoArgs;
    soPsoArgs.hGeometryShader = hGsSo;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &soPsoArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT(g_Mock.lastGfxPsoDesc.gs.code == NULL);
    TEST_ASSERT_EQ(g_Mock.lastGfxPsoDesc.gs.size, 0u);
    TEST_ASSERT_EQ(g_Mock.lastSoNumEntries, 3u);
    TEST_ASSERT(g_Mock.lastSoEntries[0].hasSemanticName);
    TEST_ASSERT(strcmp(g_Mock.lastSoEntries[0].semanticName, "SV_Position") == 0);
    TEST_ASSERT(!g_Mock.lastSoEntries[1].hasSemanticName); /* semanticName == NULL for 0xFFFFFFFF gap! */
    TEST_ASSERT_EQ(g_Mock.lastSoEntries[1].componentCount, 2u);
    TEST_ASSERT(g_Mock.lastSoEntries[2].hasSemanticName);
    TEST_ASSERT(strcmp(g_Mock.lastSoEntries[2].semanticName, "__WDDM_REG__") == 0);
    TEST_ASSERT_EQ(g_Mock.lastSoNumStrides, 1u);
    TEST_ASSERT_EQ(g_Mock.lastSoStrides[0], 36u);
    ctx->core0096.pfnDestroyPipelineState(ctx->hDev, hPso);

    /* 4) D12SetPipelineState(NULL) -> A740Vkd3dCmdSetPso(cl, NULL) called cleanly */
    D3D12DDIARG_CREATE_COMMAND_LIST_0040 clArgs;
    memset(&clArgs, 0, sizeof(clArgs));
    clArgs.Type       = D3D12DDI_COMMAND_LIST_TYPE_DIRECT;
    clArgs.QueueFlags = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    clArgs.NodeMask   = 1u;
    SIZE_T clSz = ctx->core0096.pfnCalcPrivateCommandListSize(ctx->hDev, &clArgs);
    D3D12DDI_HCOMMANDLIST hCl = { calloc(1, clSz) };
    D3D12DDI_HRTCOMMANDLIST hRTCl = { (HANDLE)(uintptr_t)0x7200u };
    hr = ctx->core0096.pfnCreateCommandList(ctx->hDev, &clArgs, hCl, hRTCl);
    TEST_ASSERT_EQ(hr, S_OK);

    g_Mock.lastCmdSetPsoArg = (A740Vkd3dPso *)(uintptr_t)0x1234u;
    uint32_t prevSetPso = g_Mock.cmdSetPsoCalls;
    D3D12DDI_HPIPELINESTATE nullPso = { NULL };
    ctx->cl0095.pfnSetPipelineState(hCl, nullPso);
    /* Match DDI reset semantics: NULL hPso is safely ignored (never passed to vkd3d) */
    TEST_ASSERT_EQ(g_Mock.cmdSetPsoCalls, prevSetPso);
    TEST_ASSERT(g_Mock.lastCmdSetPsoArg == (A740Vkd3dPso *)(uintptr_t)0x1234u);

    /* 5) Pipeline Library: exact D3D12_ERROR_DRIVER_VERSION_MISMATCH & ADAPTER_NOT_FOUND propagation */
    const uint8_t dummyBlob[16] = { 1, 2, 3, 4 };
    D3D12DDIARG_CREATE_PIPELINE_LIBRARY_0010 libArgs;
    memset(&libArgs, 0, sizeof(libArgs));
    libArgs.pInitialData    = dummyBlob;
    libArgs.InitialDataSize = sizeof(dummyBlob);

    SIZE_T libSz = ctx->core0096.pfnCalcPrivatePipelineLibrarySize(ctx->hDev, &libArgs);
    D3D12DDI_HPIPELINELIBRARY hLib = { calloc(1, libSz) };

    g_Mock.nextPipeLibCreateHr = D3D12_ERROR_DRIVER_VERSION_MISMATCH;
    hr = ctx->core0096.pfnCreatePipelineLibrary(ctx->hDev, &libArgs, hLib);
    TEST_ASSERT_EQ(hr, D3D12_ERROR_DRIVER_VERSION_MISMATCH);

    g_Mock.nextPipeLibCreateHr = D3D12_ERROR_ADAPTER_NOT_FOUND;
    hr = ctx->core0096.pfnCreatePipelineLibrary(ctx->hDev, &libArgs, hLib);
    TEST_ASSERT_EQ(hr, D3D12_ERROR_ADAPTER_NOT_FOUND);

    g_Mock.nextPipeLibCreateHr = S_OK;
    hr = ctx->core0096.pfnCreatePipelineLibrary(ctx->hDev, &libArgs, hLib);
    TEST_ASSERT_EQ(hr, S_OK);

    /* LoadGraphicsPso error propagation & success */
    D3D12DDIARG_CREATE_PIPELINE_STATE_0075 libGfxArgs = gfxPsoArgs;
    libGfxArgs.LibraryReference.hLibrary      = hLib;
    libGfxArgs.LibraryReference.PipelineIndex = 0x1234u;

    g_Mock.nextPipeLibLoadHr = D3D12_ERROR_DRIVER_VERSION_MISMATCH;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libGfxArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, D3D12_ERROR_DRIVER_VERSION_MISMATCH);

    g_Mock.nextPipeLibLoadHr = D3D12_ERROR_ADAPTER_NOT_FOUND;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libGfxArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, D3D12_ERROR_ADAPTER_NOT_FOUND);

    /* Cache miss (E_INVALIDARG, e.g. empty legacy UMD cache blob) must compile from pArgs & store */
    uint32_t preMissGfxStore = g_Mock.pipeLibStoreCalls;
    g_Mock.nextPipeLibLoadHr = E_INVALIDARG;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libGfxArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.pipeLibStoreCalls, preMissGfxStore + 1u);
    ctx->core0096.pfnDestroyPipelineState(ctx->hDev, hPso);

    g_Mock.nextPipeLibLoadHr = S_OK;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libGfxArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.lastPipeLibLoadName[0], (uint16_t)'0');
    TEST_ASSERT_EQ(g_Mock.lastPipeLibLoadName[4], (uint16_t)'1');
    TEST_ASSERT_EQ(g_Mock.lastPipeLibLoadName[5], (uint16_t)'2');
    TEST_ASSERT_EQ(g_Mock.lastPipeLibLoadName[6], (uint16_t)'3');
    TEST_ASSERT_EQ(g_Mock.lastPipeLibLoadName[7], (uint16_t)'4');
    ctx->core0096.pfnDestroyPipelineState(ctx->hDev, hPso);

    /* LoadComputePso error propagation & success */
    D3D12DDIARG_CREATE_SHADER_0026 validCsArgs;
    memset(&validCsArgs, 0, sizeof(validCsArgs));
    validCsArgs.pShaderCode = kDummyCsSm5;
    D3D12DDI_HSHADER hValidCs = { calloc(1, shSz) };
    ctx->core0096.pfnCreateComputeShader(ctx->hDev, &validCsArgs, hValidCs);

    D3D12DDIARG_CREATE_PIPELINE_STATE_0075 libCsArgs;
    memset(&libCsArgs, 0, sizeof(libCsArgs));
    libCsArgs.hComputeShader                 = hValidCs;
    libCsArgs.hRootSignature                 = hRs;
    libCsArgs.LibraryReference.hLibrary      = hLib;
    libCsArgs.LibraryReference.PipelineIndex = 0xABCDu;

    g_Mock.nextPipeLibLoadHr = D3D12_ERROR_DRIVER_VERSION_MISMATCH;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libCsArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, D3D12_ERROR_DRIVER_VERSION_MISMATCH);

    g_Mock.nextPipeLibLoadHr = D3D12_ERROR_ADAPTER_NOT_FOUND;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libCsArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, D3D12_ERROR_ADAPTER_NOT_FOUND);

    /* Compute cache miss (E_INVALIDARG) must compile from pArgs & store */
    uint32_t preMissCsStore = g_Mock.pipeLibStoreCalls;
    g_Mock.nextPipeLibLoadHr = E_INVALIDARG;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libCsArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.pipeLibStoreCalls, preMissCsStore + 1u);
    ctx->core0096.pfnDestroyPipelineState(ctx->hDev, hPso);

    g_Mock.nextPipeLibLoadHr = S_OK;
    hr = ctx->core0096.pfnCreatePipelineState(ctx->hDev, &libCsArgs, hPso, hRTPso);
    TEST_ASSERT_EQ(hr, S_OK);

    /* Store & serialize sanity check */
    TEST_ASSERT_EQ(ctx->core0096.pfnAddPipelineStateToLibrary(ctx->hDev, hLib, hPso, 0xABCDu), S_OK);
    SIZE_T serSz = ctx->core0096.pfnCalcSerializedLibrarySize(ctx->hDev, hLib);
    TEST_ASSERT_EQ(serSz, 64u);
    uint8_t serBuf[64];
    TEST_ASSERT_EQ(ctx->core0096.pfnSerializeLibrary(ctx->hDev, hLib, serBuf), S_OK);

    /* Cleanup Suite 5 */
    ctx->core0096.pfnDestroyPipelineState(ctx->hDev, hPso);
    ctx->core0096.pfnDestroyPipelineLibrary(ctx->hDev, hLib);
    ctx->core0096.pfnDestroyCommandList(ctx->hDev, hCl);
    ctx->core0096.pfnDestroyShader(ctx->hDev, hValidCs);
    ctx->core0096.pfnDestroyShader(ctx->hDev, hGsSo);
    ctx->core0096.pfnDestroyShader(ctx->hDev, hPs);
    ctx->core0096.pfnDestroyShader(ctx->hDev, hVs);
    ctx->core0096.pfnDestroyShader(ctx->hDev, hNullCs);
    ctx->core0096.pfnDestroyRootSignature(ctx->hDev, hRs);

    free(hPso.pDrvPrivate);
    free(hLib.pDrvPrivate);
    free(hCl.pDrvPrivate);
    free(hValidCs.pDrvPrivate);
    free(hGsSo.pDrvPrivate);
    free(hPs.pDrvPrivate);
    free(hVs.pDrvPrivate);
    free(hNullCs.pDrvPrivate);
    free(hRs.pDrvPrivate);

    printf("[PASS] Suite 5: PSOs, SO-without-GS, Compute Error Guard & Pipeline Library HRESULTs\n");
}

/* ============================================================================
 * Suite 6: GravityMark Regression & Present / Queue Sync + Full Teardown
 * ============================================================================ */

static void TestSuite6_GravityMarkPresentAndTeardown(HarnessCtx *ctx)
{
    g_TestsRun++;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 noProt = { NULL };
    D3D12DDI_HHEAP nullHeap = { NULL };
    D3D12DDI_HRESOURCE nullRes = { NULL };

    /* 1) Queue flag validation + Direct queue creation */
    D3D12DDIARG_CREATECOMMANDQUEUE_0023 qBad;
    memset(&qBad, 0, sizeof(qBad));
    SIZE_T qSz = ctx->core0040.pfnCalcPrivateCommandQueueSize(ctx->hDev, &qBad);
    D3D12DDI_HCOMMANDQUEUE hQueue = { calloc(1, qSz) };
    D3D12DDI_HRTCOMMANDQUEUE hRTQueue = { (HANDLE)(uintptr_t)0x8100u };

    /* QueueFlags == NONE -> E_INVALIDARG */
    qBad.QueueFlags = D3D12DDI_COMMAND_QUEUE_FLAG_NONE;
    TEST_ASSERT_EQ(ctx->core0040.pfnCreateCommandQueue(ctx->hDev, &qBad, hQueue, hRTQueue), E_INVALIDARG);

    /* Unsupported Video Decode queue flag -> E_INVALIDARG */
    qBad.QueueFlags = D3D12DDI_COMMAND_QUEUE_FLAG_0022_VIDEO_DECODE;
    TEST_ASSERT_EQ(ctx->core0040.pfnCreateCommandQueue(ctx->hDev, &qBad, hQueue, hRTQueue), E_INVALIDARG);

    /* Invalid QueueCreationFlags bit -> E_INVALIDARG */
    qBad.QueueFlags         = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    qBad.QueueCreationFlags = (D3D12DDI_COMMAND_QUEUE_CREATION_FLAGS)0x2u;
    TEST_ASSERT_EQ(ctx->core0040.pfnCreateCommandQueue(ctx->hDev, &qBad, hQueue, hRTQueue), E_INVALIDARG);

    /* Valid Direct queue -> S_OK + monitored-fence bridge created */
    D3D12DDIARG_CREATECOMMANDQUEUE_0023 qDirect;
    memset(&qDirect, 0, sizeof(qDirect));
    qDirect.QueueFlags         = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    qDirect.NodeMask           = 1u;
    qDirect.QueueCreationFlags = D3D12DDI_COMMAND_QUEUE_CREATION_FLAG_NONE;

    uint32_t prevSync2 = g_Mock.createSyncObj2Calls;
    uint32_t prevCtx   = g_Mock.createContextCalls;
    HRESULT hr = ctx->core0040.pfnCreateCommandQueue(ctx->hDev, &qDirect, hQueue, hRTQueue);
    TEST_ASSERT_EQ(hr, S_OK);
    TEST_ASSERT_EQ(g_Mock.createContextCalls, prevCtx + 1u);
    TEST_ASSERT_EQ(g_Mock.createSyncObj2Calls, prevSync2 + 1u);

    /* Create Command Pool, Command Recorder, and Command List */
    D3D12DDIARG_CREATE_COMMAND_POOL_0040 poolArgs;
    memset(&poolArgs, 0, sizeof(poolArgs));
    SIZE_T poolSz = ctx->core0040.pfnCalcPrivateCommandPoolSize(ctx->hDev, &poolArgs);
    D3D12DDI_HCOMMANDPOOL_0040 hPool = { calloc(1, poolSz) };
    TEST_ASSERT_EQ(ctx->core0040.pfnCreateCommandPool(ctx->hDev, &poolArgs, hPool), S_OK);

    D3D12DDIARG_CREATE_COMMAND_RECORDER_0040 recArgs;
    memset(&recArgs, 0, sizeof(recArgs));
    recArgs.QueueFlags = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    SIZE_T recSz = ctx->core0040.pfnCalcPrivateCommandRecorderSize(ctx->hDev, &recArgs);
    D3D12DDI_HCOMMANDRECORDER_0040 hRec = { calloc(1, recSz) };
    TEST_ASSERT_EQ(ctx->core0040.pfnCreateCommandRecorder(ctx->hDev, &recArgs, hRec), S_OK);
    ctx->core0040.pfnCommandRecorderSetCommandPoolAsTarget(ctx->hDev, hRec, hPool);

    D3D12DDIARG_CREATE_COMMAND_LIST_0040 clArgs;
    memset(&clArgs, 0, sizeof(clArgs));
    clArgs.Type       = D3D12DDI_COMMAND_LIST_TYPE_DIRECT;
    clArgs.QueueFlags = D3D12DDI_COMMAND_QUEUE_FLAG_3D;
    clArgs.NodeMask   = 1u;
    SIZE_T clSz = ctx->core0040.pfnCalcPrivateCommandListSize(ctx->hDev, &clArgs);
    D3D12DDI_HCOMMANDLIST hCl = { calloc(1, clSz) };
    D3D12DDI_HRTCOMMANDLIST hRTCl = { (HANDLE)(uintptr_t)0x8101u };
    TEST_ASSERT_EQ(ctx->core0040.pfnCreateCommandList(ctx->hDev, &clArgs, hCl, hRTCl), S_OK);

    /* 2) GravityMark regression: Graphics + ClearRootArguments + Compute + ClearRootArguments */
    D3D12DDIARG_RESETCOMMANDLIST_0040 resetArgs;
    memset(&resetArgs, 0, sizeof(resetArgs));
    resetArgs.hDrvCommandRecorder = hRec;
    ctx->cl0040.pfnResetCommandList(hCl, &resetArgs);

    uint32_t prevDraws    = g_Mock.cmdDrawCalls;
    uint32_t prevDisp     = g_Mock.cmdDispatchCalls;
    uint32_t prevClearArg = g_Mock.cmdClearRootArgumentsCalls;

    ctx->cl0040.pfnDrawInstanced(hCl, 3u, 1u, 0u, 0u);
    ctx->cl0040.pfnClearRootArguments(hCl);
    ctx->cl0040.pfnDispatch(hCl, 8u, 8u, 1u);
    ctx->cl0040.pfnClearRootArguments(hCl);

    TEST_ASSERT_EQ(g_Mock.cmdDrawCalls, prevDraws + 1u);
    TEST_ASSERT_EQ(g_Mock.cmdDispatchCalls, prevDisp + 1u);
    TEST_ASSERT_EQ(g_Mock.cmdClearRootArgumentsCalls, prevClearArg + 2u);

    ctx->cl0040.pfnCloseCommandList(hCl);
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);

    /* 3) D12ClPresent_0028 with SurfacesToPresent == 2 -> SetCommandListErrorCb(E_INVALIDARG) */
    D3D12DDI_ARG_PRESENTSURFACE twoSurfs[2];
    memset(twoSurfs, 0, sizeof(twoSurfs));
    twoSurfs[0].hSurface = ctx->primaryRes;
    twoSurfs[1].hSurface = ctx->primaryRes;

    D3D12DDIARG_PRESENT_0001 badPres;
    memset(&badPres, 0, sizeof(badPres));
    badPres.phSurfacesToPresent = twoSurfs;
    badPres.SurfacesToPresent   = 2u;

    D3D12DDI_PRESENT_0028 presOut;
    memset(&presOut, 0, sizeof(presOut));

    uint32_t prevClErr = g_Mock.setCmdListErrorCalls;
    g_Mock.lastCmdListError = S_OK;
    ctx->cl0040.pfnPresent(hCl, hQueue, &badPres, &presOut);
    TEST_ASSERT_EQ(g_Mock.setCmdListErrorCalls, prevClErr + 1u);
    TEST_ASSERT_EQ(g_Mock.lastCmdListError, E_INVALIDARG);
    TEST_ASSERT(g_Mock.lastCmdListErrorHandle.handle == hRTCl.handle);

    /* 4) D12ClPresent_0028 on Direct Primary (flip) -> hSrcAllocation matches KMT handle */
    D3D12DDI_ARG_PRESENTSURFACE oneSurf;
    memset(&oneSurf, 0, sizeof(oneSurf));
    oneSurf.hSurface         = ctx->primaryRes;
    oneSurf.SubResourceIndex = 0u;

    D3D12DDIARG_PRESENT_0001 flipPres;
    memset(&flipPres, 0, sizeof(flipPres));
    flipPres.phSurfacesToPresent = &oneSurf;
    flipPres.SurfacesToPresent   = 1u;
    flipPres.Flags.Flip          = 1u;
    flipPres.Flags.Blt           = 0u;

    memset(&presOut, 0, sizeof(presOut));
    ctx->cl0040.pfnPresent(hCl, hQueue, &flipPres, &presOut);
    TEST_ASSERT_EQ(presOut.hSrcAllocation, ctx->primaryKmtAlloc);
    TEST_ASSERT_EQ(presOut.BroadcastSrcAllocation[0], ctx->primaryKmtAlloc);
    TEST_ASSERT(presOut.hContext != NULL);
    TEST_ASSERT_EQ(presOut.AddedGpuWork, FALSE);
    TEST_ASSERT_EQ(presOut.BackBufferMultiplicity, 1u);

    /* Also exercise D12ClPresent_0051 (0095 command list table) on Direct Primary */
    D3D12DDI_PRESENT_0051 presOut51;
    D3D12DDI_PRESENT_CONTEXTS_0051 presCtx51;
    D3D12DDI_PRESENT_HWQUEUES_0051 presHwq51;
    memset(&presOut51, 0, sizeof(presOut51));
    memset(&presCtx51, 0, sizeof(presCtx51));
    memset(&presHwq51, 0, sizeof(presHwq51));
    ctx->cl0095.pfnPresent(hCl, hQueue, &flipPres, &presOut51, &presCtx51, &presHwq51);
    TEST_ASSERT_EQ(presOut51.BroadcastSrcAllocation[0], ctx->primaryKmtAlloc);
    TEST_ASSERT(presCtx51.hContext != NULL);

    /* 4b) Windowed Flip-Model Present (Flags.Blt=1, Flags.Flip=0, AllowTearing=1, hDstResource=NULL)
     *     on Direct Primary with FenceBridge MUST remain asynchronous (no 5s A740QueueWaitRetired stall!),
     *     and D12SignalFence MUST use async queue signal rather than synchronous CPU drain. */
    {
        EnterCriticalSection(&g_Mock.lock);
        g_Mock.holdAsyncSignal = true;
        g_Mock.heldFence       = NULL;
        g_Mock.heldVal         = 0ULL;
        LeaveCriticalSection(&g_Mock.lock);

        ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);

        D3D12DDIARG_PRESENT_0001 winPres;
        memset(&winPres, 0, sizeof(winPres));
        winPres.phSurfacesToPresent = &oneSurf;
        winPres.SurfacesToPresent   = 1u;
        winPres.Flags.Value         = 0x31u; /* Blt | AllowTearing | AllowFlexibleRefresh, Flip=0 */

        ULONGLONG t0 = GetTickCount64();
        memset(&presOut, 0, sizeof(presOut));
        ctx->cl0040.pfnPresent(hCl, hQueue, &winPres, &presOut);
        ULONGLONG dt = GetTickCount64() - t0;
        TEST_ASSERT(dt < 1000ULL); /* Would be ~5000ms if A740QueueWaitRetired stalled! */
        TEST_ASSERT_EQ(presOut.hSrcAllocation, ctx->primaryKmtAlloc);
        TEST_ASSERT_EQ(presOut.AddedGpuWork, FALSE);

        /* Release held ECL execFence before testing D12SignalFence */
        EnterCriticalSection(&g_Mock.lock);
        A740Vkd3dFence *heldF = g_Mock.heldFence;
        uint64_t heldV        = g_Mock.heldVal;
        g_Mock.holdAsyncSignal = false;
        LeaveCriticalSection(&g_Mock.lock);
        if (heldF) {
            A740Vkd3dFenceSignalCpu(heldF, heldV);
        }

        /* Verify D12SignalFence uses async path under FenceBridge (zero synchronous CPU wait) */
        D3D12DDIARG_CREATE_FENCE fenceArgs;
        memset(&fenceArgs, 0, sizeof(fenceArgs));
        SIZE_T fSz = ctx->core0096.pfnCalcPrivateFenceSize(ctx->hDev, &fenceArgs);
        D3D12DDI_HFENCE hFence = { calloc(1, fSz ? fSz : 64u) };
        TEST_ASSERT(hFence.pDrvPrivate != NULL);
        TEST_ASSERT_EQ(ctx->core0096.pfnCreateFence(ctx->hDev, hFence, &fenceArgs), S_OK);

        EnterCriticalSection(&g_Mock.lock);
        uint32_t prevSyncSig  = g_Mock.queueSignalSyncCalls;
        uint32_t prevAsyncSig = g_Mock.queueSignalAsyncCalls;
        LeaveCriticalSection(&g_Mock.lock);

        D3D12DDIARG_FENCE_OPERATION sigOp;
        memset(&sigOp, 0, sizeof(sigOp));
        sigOp.Fence = hFence;
        sigOp.Value = 42ULL;
        ctx->queue0001.pfnSignalFence(hQueue, &sigOp);
        TEST_ASSERT_EQ(sigOp.PhysicalAdapterMask, 1u);

        EnterCriticalSection(&g_Mock.lock);
        uint32_t curSyncSig  = g_Mock.queueSignalSyncCalls;
        uint32_t curAsyncSig = g_Mock.queueSignalAsyncCalls;
        LeaveCriticalSection(&g_Mock.lock);
        TEST_ASSERT_EQ(curSyncSig, prevSyncSig);
        TEST_ASSERT_EQ(curAsyncSig, prevAsyncSig + 1u);

        ctx->core0096.pfnDestroyFence(ctx->hDev, hFence);
        free(hFence.pDrvPrivate);
    }

    /* 5) D12ClPresent_0028 on non-primary blt resource -> lazy presentShadow (PRIMARY) + CopyResource + AddedGpuWork */
    D3D12DDIARG_CREATEHEAP_0001 hpBlt;
    memset(&hpBlt, 0, sizeof(hpBlt));
    hpBlt.Alignment       = 65536ULL;
    hpBlt.MemoryPool      = D3D12DDI_MEMORY_POOL_L0;
    hpBlt.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    hpBlt.Flags           = D3D12DDI_HEAP_FLAG_RT_DS_TEXTURES;

    D3D12DDIARG_CREATERESOURCE_0088 resBlt;
    memset(&resBlt, 0, sizeof(resBlt));
    resBlt.ResourceType         = D3D12DDI_RT_TEXTURE2D;
    resBlt.Width                = 1280ULL;
    resBlt.Height               = 720u;
    resBlt.DepthOrArraySize     = 1u;
    resBlt.MipLevels            = 1u;
    resBlt.Format               = DXGI_FORMAT_B8G8R8A8_UNORM;
    resBlt.SampleDesc.Count     = 1u;
    resBlt.Layout               = D3D12DDI_TL_UNDEFINED;
    resBlt.Flags                = D3D12DDI_RESOURCE_FLAG_0003_RENDER_TARGET; /* NOT shareable, NOT primary -> kmtAlloc == 0 */
    resBlt.InitialBarrierLayout = D3D12DDI_BARRIER_LAYOUT_COMMON;

    D3D12DDI_HEAP_AND_RESOURCE_SIZES szBlt =
        ctx->core0096.pfnCalcPrivateHeapAndResourceSizes(ctx->hDev, &hpBlt, &resBlt, noProt);
    D3D12DDI_HHEAP hHeapBlt = AllocHeapHandle(szBlt.Heap);
    D3D12DDI_HRESOURCE hResBlt = AllocResHandle(szBlt.Resource);
    D3D12DDI_HRTRESOURCE rtBlt = { (HANDLE)(uintptr_t)0x8200u };
    TEST_ASSERT_EQ(ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpBlt, hHeapBlt, rtBlt, &resBlt, NULL, noProt, hResBlt), S_OK);
    TEST_ASSERT_EQ(ctx->core0096.pfnCheckResourceAllocationHandle(ctx->hDev, hResBlt), 0u);

    ctx->cl0040.pfnResetCommandList(hCl, &resetArgs);
    oneSurf.hSurface = hResBlt;
    D3D12DDIARG_PRESENT_0001 bltPres;
    memset(&bltPres, 0, sizeof(bltPres));
    bltPres.phSurfacesToPresent = &oneSurf;
    bltPres.SurfacesToPresent   = 1u;
    bltPres.Flags.Blt           = 1u;
    bltPres.Flags.Flip          = 0u;

    uint32_t prevLinExt  = g_Mock.resCreateLinearExternalCalls;
    uint32_t prevCopyRes = g_Mock.cmdCopyResourceCalls;
    uint32_t prevUmAlloc = g_Mock.umAllocateCalls;
    memset(&presOut, 0, sizeof(presOut));

    ctx->cl0040.pfnPresent(hCl, hQueue, &bltPres, &presOut);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt + 1u); /* lazy presentShadow created */
    TEST_ASSERT_EQ(g_Mock.umAllocateCalls, prevUmAlloc + 1u);
    TEST_ASSERT((g_Mock.lastTopazAlloc.flags & TOPAZGPU_ALLOC_F_PRIMARY) != 0u);
    TEST_ASSERT((g_Mock.lastTopazAlloc.flags & TOPAZGPU_ALLOC_F_D3D12) != 0u);
    TEST_ASSERT_EQ(g_Mock.cmdCopyResourceCalls, prevCopyRes + 1u);
    TEST_ASSERT_EQ(presOut.AddedGpuWork, TRUE);
    TEST_ASSERT_NE(presOut.hSrcAllocation, 0u);
    D3DKMT_HANDLE shadowAlloc = presOut.hSrcAllocation;

    /* Submit synchronousPresent command list -> worker thread retires doneFence via SignalFromCpuCb */
    ctx->cl0040.pfnCloseCommandList(hCl);
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    EnterCriticalSection(&g_Mock.lock);
    uint32_t cpuSigCount = g_Mock.signalFromCpuCalls;
    LeaveCriticalSection(&g_Mock.lock);
    TEST_ASSERT(cpuSigCount > 0u);

    /* Second blt Present reuses existing presentShadow (no duplicate shadow creation) */
    ctx->cl0040.pfnResetCommandList(hCl, &resetArgs);
    prevLinExt  = g_Mock.resCreateLinearExternalCalls;
    prevCopyRes = g_Mock.cmdCopyResourceCalls;
    memset(&presOut, 0, sizeof(presOut));
    ctx->cl0040.pfnPresent(hCl, hQueue, &bltPres, &presOut);
    TEST_ASSERT_EQ(g_Mock.resCreateLinearExternalCalls, prevLinExt); /* reused! */
    TEST_ASSERT_EQ(g_Mock.cmdCopyResourceCalls, prevCopyRes + 1u);
    TEST_ASSERT_EQ(presOut.AddedGpuWork, TRUE);
    TEST_ASSERT_EQ(presOut.hSrcAllocation, shadowAlloc);
    ctx->cl0040.pfnCloseCommandList(hCl);
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);

    /* 6) D12DestroyHeapAndResource with hHeap == NULL clears committedRes cleanly */
    D3D12DDIARG_CREATEHEAP_0001 hpSplit = hpBlt;
    hpSplit.CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_WRITE_COMBINE;
    D3D12DDI_HHEAP hHeapSplit = AllocHeapHandle(szBlt.Heap);
    D3D12DDI_HRESOURCE hResSplit = AllocResHandle(szBlt.Resource);
    D3D12DDI_HRTRESOURCE rtSplit = { (HANDLE)(uintptr_t)0x8201u };
    TEST_ASSERT_EQ(ctx->core0096.pfnCreateHeapAndResource(
        ctx->hDev, &hpSplit, hHeapSplit, rtSplit, &resBlt, NULL, noProt, hResSplit), S_OK);

    void *splitPtr = NULL;
    TEST_ASSERT_EQ(ctx->core0096.pfnMapHeap(ctx->hDev, hHeapSplit, &splitPtr), S_OK);
    TEST_ASSERT(splitPtr != NULL);

    /* Destroy resource FIRST with hHeap == NULL -> must untrack mapped texture & clear committedRes */
    uint32_t prevResDestroy = g_Mock.resDestroyCalls;
    uint32_t prevFlushes    = g_Mock.resFlushCpuWritesCalls;
    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, nullHeap, hResSplit);
    TEST_ASSERT_EQ(g_Mock.resDestroyCalls, prevResDestroy + 1u);

    /* Submitting ECL now must NOT touch or flush the untracked/destroyed split texture */
    ctx->cl0040.pfnResetCommandList(hCl, &resetArgs);
    ctx->cl0040.pfnCloseCommandList(hCl);
    ctx->queue0001.pfnExecuteCommandLists(hQueue, 1u, &hCl);
    TEST_ASSERT_EQ(g_Mock.resFlushCpuWritesCalls, prevFlushes);

    /* MapHeap on the now-resourceless heap must NOT dereference dangling committedRes */
    splitPtr = (void *)(uintptr_t)0x1u;
    hr = ctx->core0096.pfnMapHeap(ctx->hDev, hHeapSplit, &splitPtr);
    TEST_ASSERT_EQ(hr, E_OUTOFMEMORY);
    TEST_ASSERT(splitPtr == NULL);

    /* Finish destroying the heap with hRes == NULL */
    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hHeapSplit, nullRes);
    free(hHeapSplit.pDrvPrivate);
    free(hResSplit.pDrvPrivate);

    /* Destroy non-primary blt resource (destroys both res and presentShadow) & primary resource */
    prevResDestroy = g_Mock.resDestroyCalls;
    uint32_t prevDealloc = g_Mock.umDeallocateCalls;
    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, hHeapBlt, hResBlt);
    TEST_ASSERT_EQ(g_Mock.resDestroyCalls, prevResDestroy + 2u); /* shadow + resource */
    TEST_ASSERT_EQ(g_Mock.umDeallocateCalls, prevDealloc + 1u);  /* shadow KMT alloc */
    free(hHeapBlt.pDrvPrivate);
    free(hResBlt.pDrvPrivate);

    ctx->core0096.pfnDestroyHeapAndResource(ctx->hDev, ctx->primaryHeap, ctx->primaryRes);
    free(ctx->primaryHeap.pDrvPrivate);
    free(ctx->primaryRes.pDrvPrivate);

    /* Destroy command list, recorder, pool, queue, device & adapter */
    ctx->core0040.pfnDestroyCommandList(ctx->hDev, hCl);
    ctx->core0040.pfnDestroyCommandRecorder(ctx->hDev, hRec);
    ctx->core0040.pfnDestroyCommandPool(ctx->hDev, hPool);

    uint32_t prevDestroyCtx  = g_Mock.destroyContextCalls;
    uint32_t prevDestroySync = g_Mock.destroySyncObjCalls;
    ctx->core0040.pfnDestroyCommandQueue(ctx->hDev, hQueue);
    TEST_ASSERT_EQ(g_Mock.destroyContextCalls, prevDestroyCtx + 1u);
    TEST_ASSERT_EQ(g_Mock.destroySyncObjCalls, prevDestroySync + 1u);

    free(hCl.pDrvPrivate);
    free(hRec.pDrvPrivate);
    free(hPool.pDrvPrivate);
    free(hQueue.pDrvPrivate);

    /* DestroyDevice -> asserts DestroyPagingQueueCb & A740Vkd3dDeviceDestroy called */
    uint32_t prevDestroyPq = g_Mock.destroyPagingQueueCalls;
    uint32_t prevDevDestroy = g_Mock.deviceDestroyCalls;
    ctx->adapterFuncs.pfnDestroyDevice(ctx->hDev);
    TEST_ASSERT_EQ(g_Mock.deviceDestroyCalls, prevDevDestroy + 1u);
    TEST_ASSERT_EQ(g_Mock.destroyPagingQueueCalls, prevDestroyPq + 1u);
    TEST_ASSERT_EQ(g_Mock.lastDestroyedPagingQueue, g_Mock.pagingQueueHandle);
    free(ctx->devStorage);
    ctx->devStorage = NULL;

    /* CloseAdapter */
    TEST_ASSERT_EQ(ctx->adapterFuncs.pfnCloseAdapter(ctx->hAdapter), S_OK);

    printf("[PASS] Suite 6: GravityMark Regression, Present (Flip & Shadow Blt), Queue Sync & Teardown\n");
}

/* ============================================================================
 * Entry Point
 * ============================================================================ */

int main(void)
{
    MockInit();

    HarnessCtx ctx;
    TestSuite1_AdapterAndDualDdiTables(&ctx);
    TestSuite2_FormatSupportAndMsaa(&ctx);
    TestSuite3_HeapResourcePrimaryAndOpen(&ctx);
    TestSuite4_CpuVisibleTexturesAndFlush(&ctx);
    TestSuite5_PsoSoAndPipelineLibrary(&ctx);
    TestSuite6_GravityMarkPresentAndTeardown(&ctx);

    MockShutdown();
    printf("ALL %d D3D12 UMD BEHAVIORAL SUITES PASSED (%d assertions verified)!\n",
           g_TestsRun, g_ChecksPassed);
    return 0;
}
