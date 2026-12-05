/*
 * Adreno 740 Global Pure-DXVK WDDM D3D11 UMD — Exhaustive Host ASan+UBSan Tests
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Verifies every portable ABI & data-transformation invariant shared with the
 * Windows ARM64X and x86 WOW64 pure-DXVK D3D11 UMDs:
 *   1. struct topazgpu_alloc KMD ABI layout & 64-bit bounds validation
 *   2. Shared/primary/presentable tiling selection (linear vs optimal)
 *   3. DXVK MiscFlags normalization (preventing SHARED | KEYEDMUTEX throws)
 *   4. Cross-API allocation packing & unpacking (DXVK D3D11, D3D12, GDI, WSI/WGL)
 *   5. Format support augmentation (NV12, P010, BGRA8, BGRX8, RGBA8, RGB10A2, RGBA16F)
 *   6. Isolated shader cache path formatting (dxvk / vulkan / opengl)
 *   7. ALL 7 SM8550 Iris v3 hardware decode profiles & 8-bit/10-bit pixel format gating
 *   8. Padded NV12 & 10-bit P010 planar repacking for DXVK UpdateSubresource
 *   9. AVCC/HVCC -> Annex-B bitstream normalization & fuzz edge cases
 */
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../umd/d3d11/a740_d11_abi.h"
#include "../umd/d3d11/iris_bitstream_norm.h"

static int g_tests_run = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void test_kmd_alloc_abi_layout(void) {
    /* Must match Adreno740.sys KMD (kmd/src/adreno740_escape.h) exactly */
    CHECK(sizeof(struct topazgpu_alloc) == 64u);
    CHECK(offsetof(struct topazgpu_alloc, magic) == 0u);
    CHECK(offsetof(struct topazgpu_alloc, kind) == 4u);
    CHECK(offsetof(struct topazgpu_alloc, width) == 8u);
    CHECK(offsetof(struct topazgpu_alloc, height) == 12u);
    CHECK(offsetof(struct topazgpu_alloc, pitch) == 16u);
    CHECK(offsetof(struct topazgpu_alloc, format) == 20u);
    CHECK(offsetof(struct topazgpu_alloc, bo) == 24u);
    CHECK(offsetof(struct topazgpu_alloc, bo_offset) == 28u);
    CHECK(offsetof(struct topazgpu_alloc, size) == 32u);
    CHECK(offsetof(struct topazgpu_alloc, vidpn) == 36u);
    CHECK(offsetof(struct topazgpu_alloc, flags) == 40u);
    CHECK(offsetof(struct topazgpu_alloc, reserved) == 44u);
    CHECK(TOPAZGPU_ALLOC_MAGIC == 0x41475054u);
    g_tests_run++;
}

static void test_tiling_and_format_classification(void) {
    /* Primary / presentable MUST ALWAYS use linear for DPU9 scanout & WSI/DWM */
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_B8G8R8A8_UNORM, true));
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_R10G10B10A2_UNORM, true));
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_R16G16B16A16_FLOAT, true));

    /* Non-primary planar YUV shared surfaces -> linear for QcomIris zero-copy */
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_NV12, false));
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_P010, false));
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_P016, false));

    /* Ordinary cross-process shared 2D RGBA/BGRA surfaces -> linear (cross-API D3D11/D3D12/Vulkan/DPU9) */
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_B8G8R8A8_UNORM, false));
    CHECK(a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_R8G8B8A8_UNORM, false));

    /* Multi-mip, array, MSAA, and BC1..BC7 shared textures -> optimal */
    CHECK(!a740_d11_should_use_linear_shared(4, 1, 1, A740_DXGI_FORMAT_B8G8R8A8_UNORM, false));
    CHECK(!a740_d11_should_use_linear_shared(1, 6, 1, A740_DXGI_FORMAT_R8G8B8A8_UNORM, false));
    CHECK(!a740_d11_should_use_linear_shared(1, 1, 4, A740_DXGI_FORMAT_R8G8B8A8_UNORM, false));
    CHECK(!a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_BC1_UNORM, false));
    CHECK(!a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_BC3_UNORM_SRGB, false));
    CHECK(!a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_BC6H_UF16, false));
    CHECK(!a740_d11_should_use_linear_shared(1, 1, 1, A740_DXGI_FORMAT_BC7_UNORM, false));

    /* Planar YUV classification */
    CHECK(a740_d11_is_planar_yuv(A740_DXGI_FORMAT_NV12));
    CHECK(a740_d11_is_planar_yuv(A740_DXGI_FORMAT_P010));
    CHECK(a740_d11_is_planar_yuv(A740_DXGI_FORMAT_P016));
    CHECK(a740_d11_is_planar_yuv(A740_DXGI_FORMAT_420_OPAQUE));
    CHECK(!a740_d11_is_planar_yuv(A740_DXGI_FORMAT_B8G8R8A8_UNORM));
    CHECK(!a740_d11_is_planar_yuv(A740_DXGI_FORMAT_YUY2));
    g_tests_run++;
}

static void test_dxvk_misc_flags_normalization(void) {
    /* Bare 0 -> SHARED */
    CHECK(a740_d11_normalize_dxvk_misc_flags(0u) == A740_D3D11_MISC_SHARED);
    /* SHARED | DISPLAYABLE -> SHARED only */
    CHECK(a740_d11_normalize_dxvk_misc_flags(
        A740_D3D11_MISC_SHARED | A740_D3D11_MISC_SHARED_DISPLAYABLE) == A740_D3D11_MISC_SHARED);
    /* Conflicting SHARED | SHARED_KEYEDMUTEX -> strip SHARED, keep KEYEDMUTEX */
    uint32_t km = a740_d11_normalize_dxvk_misc_flags(
        A740_D3D11_MISC_SHARED | A740_D3D11_MISC_SHARED_KEYEDMUTEX);
    CHECK((km & A740_D3D11_MISC_SHARED) == 0u);
    CHECK((km & A740_D3D11_MISC_SHARED_KEYEDMUTEX) != 0u);
    /* SHARED_NTHANDLE alone -> pair with SHARED */
    uint32_t nt = a740_d11_normalize_dxvk_misc_flags(A740_D3D11_MISC_SHARED_NTHANDLE);
    CHECK((nt & A740_D3D11_MISC_SHARED) != 0u);
    CHECK((nt & A740_D3D11_MISC_SHARED_NTHANDLE) != 0u);
    /* SHARED_NTHANDLE | SHARED_KEYEDMUTEX -> keep both without SHARED */
    uint32_t nt_km = a740_d11_normalize_dxvk_misc_flags(
        A740_D3D11_MISC_SHARED | A740_D3D11_MISC_SHARED_NTHANDLE | A740_D3D11_MISC_SHARED_KEYEDMUTEX);
    CHECK((nt_km & A740_D3D11_MISC_SHARED) == 0u);
    CHECK((nt_km & A740_D3D11_MISC_SHARED_KEYEDMUTEX) != 0u);
    CHECK((nt_km & A740_D3D11_MISC_SHARED_NTHANDLE) != 0u);
    g_tests_run++;
}

static void test_topazgpu_alloc_pack_unpack_and_interop(void) {
    struct topazgpu_alloc ta;

    /* 1. Native Sheng 3048x2032 BGRA8 Primary */
    CHECK(a740_d11_pack_alloc(
        &ta, 3048u, 2032u, 12288u, A740_DXGI_FORMAT_B8G8R8A8_UNORM,
        42u, 0u, 32u * 1024u * 1024u, 0u, 0u, 1u, 1u, 1u, true, 0u, false));
    CHECK(ta.magic == TOPAZGPU_ALLOC_MAGIC);
    CHECK(ta.kind == TOPAZGPU_ALLOC_UMD);
    CHECK(ta.bo == 42u);
    CHECK(ta.pitch == 12288u);
    CHECK(ta.size == 12288u * 2032u);
    CHECK(ta.format == A740_D3DDDIFMT_A8R8G8B8);
    CHECK(ta.flags == TOPAZGPU_ALLOC_F_PRIMARY);
    CHECK(ta.reserved[0] == A740_D11_ALLOC_TAG_LINEAR);
    CHECK(ta.reserved[1] == A740_DXGI_FORMAT_B8G8R8A8_UNORM);
    CHECK(!a740_d11_alloc_is_optimal(&ta));
    CHECK(a740_d11_dxgi_from_alloc(&ta) == A740_DXGI_FORMAT_B8G8R8A8_UNORM);

    /* 2. Linear 4K NV12 shared video texture */
    uint32_t nv12_p0_pitch = 3840u;
    uint32_t nv12_p1_off   = 3840u * 2160u;
    uint32_t nv12_p1_pitch = 3840u;
    CHECK(a740_d11_pack_alloc(
        &ta, 3840u, 2160u, nv12_p0_pitch, A740_DXGI_FORMAT_NV12,
        77u, 0u, 16u * 1024u * 1024u, nv12_p1_off, nv12_p1_pitch,
        1u, 1u, 1u, false, 0u, false));
    CHECK(ta.size == 3840u * 2160u + 3840u * 1080u);
    CHECK(ta.reserved[1] == A740_DXGI_FORMAT_NV12);
    CHECK(ta.reserved[2] == nv12_p1_off);
    CHECK(ta.reserved[3] == nv12_p1_pitch);
    CHECK(a740_d11_dxgi_from_alloc(&ta) == A740_DXGI_FORMAT_NV12);

    /* 3. Linear 4K 10-bit P010 shared video texture */
    uint32_t p010_pitch = 7680u;
    uint32_t p010_uv_off = 7680u * 2160u;
    CHECK(a740_d11_pack_alloc(
        &ta, 3840u, 2160u, p010_pitch, A740_DXGI_FORMAT_P010,
        88u, 0u, 32u * 1024u * 1024u, p010_uv_off, p010_pitch,
        1u, 1u, 1u, false, 0u, false));
    CHECK(ta.size == 7680u * 2160u + 7680u * 1080u);
    CHECK(a740_d11_dxgi_from_alloc(&ta) == A740_DXGI_FORMAT_P010);

    /* 4. Optimal shared multi-mip 4x MSAA / BC7 texture */
    CHECK(a740_d11_pack_alloc(
        &ta, 1024u, 1024u, 0u, A740_DXGI_FORMAT_BC7_UNORM,
        99u, 0u, 2u * 1024u * 1024u, 0u, 0u, 8u, 2u, 1u, false, 0u, true));
    CHECK(a740_d11_alloc_is_optimal(&ta));
    CHECK(a740_d11_dxgi_from_alloc(&ta) == A740_DXGI_FORMAT_BC7_UNORM);
    uint32_t mips = 0, arr = 0, samples = 0;
    a740_d11_alloc_unpack_dims(&ta, &mips, &arr, &samples);
    CHECK(mips == 8u && arr == 2u && samples == 1u);

    /* 5. Cross-API interop: D3D12 UMD allocation (reserved[0]==0, reserved[1]==DXGI_FORMAT) */
    struct topazgpu_alloc d12_ta;
    memset(&d12_ta, 0, sizeof(d12_ta));
    d12_ta.magic = TOPAZGPU_ALLOC_MAGIC;
    d12_ta.kind  = TOPAZGPU_ALLOC_UMD;
    d12_ta.flags = TOPAZGPU_ALLOC_F_D3D12;
    d12_ta.width = 1920u;
    d12_ta.height = 1080u;
    d12_ta.pitch = 7680u;
    d12_ta.format = A740_D3DDDIFMT_A2B10G10R10;
    d12_ta.bo = 123u;
    d12_ta.size = 7680u * 1080u;
    d12_ta.reserved[1] = A740_DXGI_FORMAT_R10G10B10A2_UNORM;
    CHECK(!a740_d11_alloc_is_optimal(&d12_ta));
    CHECK(a740_d11_dxgi_from_alloc(&d12_ta) == A740_DXGI_FORMAT_R10G10B10A2_UNORM);
    a740_d11_alloc_unpack_dims(&d12_ta, &mips, &arr, &samples);
    CHECK(mips == 1u && arr == 1u && samples == 1u);

    /* 6. Cross-API interop: GDI redirection allocation (reserved[1]==0, D3DDDIFORMAT only) */
    struct topazgpu_alloc gdi_ta;
    memset(&gdi_ta, 0, sizeof(gdi_ta));
    gdi_ta.magic = TOPAZGPU_ALLOC_MAGIC;
    gdi_ta.kind  = TOPAZGPU_ALLOC_GDI;
    gdi_ta.format = A740_D3DDDIFMT_X8R8G8B8;
    CHECK(a740_d11_dxgi_from_alloc(&gdi_ta) == A740_DXGI_FORMAT_B8G8R8X8_UNORM);
    gdi_ta.format = A740_D3DDDIFMT_A16B16G16R16F;
    CHECK(a740_d11_dxgi_from_alloc(&gdi_ta) == A740_DXGI_FORMAT_R16G16B16A16_FLOAT);

    /* 7. Error / bounds rejection */
    CHECK(!a740_d11_pack_alloc(&ta, 1920u, 1080u, 7680u, A740_DXGI_FORMAT_B8G8R8A8_UNORM,
                               0u, 0u, 16u * 1024u * 1024u, 0u, 0u, 1u, 1u, 1u, false, 0u, false));
    CHECK(!a740_d11_pack_alloc(&ta, 1920u, 1080u, 0u, A740_DXGI_FORMAT_B8G8R8A8_UNORM,
                               5u, 0u, 16u * 1024u * 1024u, 0u, 0u, 1u, 1u, 1u, false, 0u, false));
    CHECK(!a740_d11_pack_alloc(&ta, 1920u, 1080u, 7680u, A740_DXGI_FORMAT_B8G8R8A8_UNORM,
                               5u, 0u, 0x20000001ULL, 0u, 0u, 1u, 1u, 1u, false, 0u, false));
    CHECK(!a740_d11_validate_alloc_bounds(4096u, 4096u, 4096u));
    CHECK(!a740_d11_validate_alloc_bounds(1024u * 1024u * 1024u, 0u, 0x20000001u));
    CHECK(a740_d11_validate_alloc_bounds(65536u, 4096u, 61440u));
    g_tests_run++;
}

static void test_format_support_augmentation(void) {
    /* Exact WDK d3d10umddi.h bit positions */
    CHECK(A740_DDI_FMT_DECODER_OUTPUT == 0x00000020u);
    CHECK(A740_DDI_FMT_VIDEO_PROCESSOR_OUTPUT == 0x00000040u);
    CHECK(A740_DDI_FMT_VIDEO_PROCESSOR_INPUT == 0x00000080u);
    CHECK(A740_DDI_FMT_VIDEO_ENCODER == 0x00001000u);
    CHECK(A740_DDI_FMT_DISPLAY == 0x00200000u);

    uint32_t nv12 = a740_d11_augment_format_support(A740_DXGI_FORMAT_NV12, 0u);
    CHECK((nv12 & A740_DDI_FMT_SHADER_SAMPLE) != 0u);
    CHECK((nv12 & A740_DDI_FMT_DECODER_OUTPUT) != 0u);
    CHECK((nv12 & A740_DDI_FMT_VIDEO_PROCESSOR_INPUT) != 0u);
    CHECK((nv12 & A740_DDI_FMT_VIDEO_PROCESSOR_OUTPUT) != 0u);
    CHECK((nv12 & A740_DDI_FMT_VIDEO_ENCODER) != 0u);

    uint32_t p010 = a740_d11_augment_format_support(A740_DXGI_FORMAT_P010, 0u);
    CHECK(p010 == nv12);

    const uint32_t display_fmts[] = {
        A740_DXGI_FORMAT_B8G8R8A8_UNORM,
        A740_DXGI_FORMAT_B8G8R8X8_UNORM,
        A740_DXGI_FORMAT_R8G8B8A8_UNORM,
        A740_DXGI_FORMAT_R10G10B10A2_UNORM,
        A740_DXGI_FORMAT_R16G16B16A16_FLOAT,
    };
    for (size_t i = 0; i < sizeof(display_fmts) / sizeof(display_fmts[0]); i++) {
        uint32_t s = a740_d11_augment_format_support(display_fmts[i], A740_DDI_FMT_RENDERTARGET);
        CHECK((s & A740_DDI_FMT_RENDERTARGET) != 0u);
        CHECK((s & A740_DDI_FMT_DISPLAY) != 0u);
        CHECK((s & A740_DDI_FMT_VIDEO_PROCESSOR_INPUT) != 0u);
        CHECK((s & A740_DDI_FMT_VIDEO_PROCESSOR_OUTPUT) != 0u);
    }

    CHECK(a740_d11_augment_format_support(A740_DXGI_FORMAT_R32_FLOAT, 0x123u) == 0x123u);
    g_tests_run++;
}

static void test_shader_cache_path_isolation(void) {
    char buf[260];
    CHECK(a740_d11_format_cache_dir("C:\\Users\\Alice\\AppData\\Local\\", "dxvk", buf, sizeof(buf)));
    CHECK(strcmp(buf, "C:\\Users\\Alice\\AppData\\Local\\Adreno740\\shader_cache\\dxvk") == 0);

    CHECK(a740_d11_format_cache_dir("C:/Windows/Temp///", "vulkan", buf, sizeof(buf)));
    CHECK(strcmp(buf, "C:/Windows/Temp\\Adreno740\\shader_cache\\vulkan") == 0);

    CHECK(a740_d11_format_cache_dir("C:\\ProgramData", "opengl", buf, sizeof(buf)));
    CHECK(strcmp(buf, "C:\\ProgramData\\Adreno740\\shader_cache\\opengl") == 0);

    CHECK(!a740_d11_format_cache_dir("", "dxvk", buf, sizeof(buf)));
    CHECK(!a740_d11_format_cache_dir("///", "dxvk", buf, sizeof(buf)));
    CHECK(!a740_d11_format_cache_dir("C:\\Users\\Alice", "dxvk", buf, 12u));
    g_tests_run++;
}

static void test_all_7_iris_video_profiles(void) {
    CHECK(A740_VIDEO_PROFILE_COUNT == 7u);
    CHECK(a740_d11_video_profile_at(7u) == NULL);

    /* All 7 GUIDs must be unique and resolve cleanly */
    for (uint32_t i = 0; i < A740_VIDEO_PROFILE_COUNT; i++) {
        const A740Guid16 *gi = a740_d11_video_profile_at(i);
        CHECK(gi != NULL);
        for (uint32_t j = i + 1u; j < A740_VIDEO_PROFILE_COUNT; j++) {
            const A740Guid16 *gj = a740_d11_video_profile_at(j);
            CHECK(!a740_d11_guid16_eq(gi, gj));
        }
        uint32_t codec = 0u;
        bool allow10 = false;
        CHECK(a740_d11_video_profile_to_codec(gi, &codec, &allow10));
        CHECK(codec >= A740_IRIS_CODEC_H264 && codec <= A740_IRIS_CODEC_AV1);
        /* Every hardware decode profile supports 8-bit NV12 and rejects BGRA8 */
        CHECK(a740_d11_video_format_supported(gi, A740_DXGI_FORMAT_NV12));
        CHECK(!a740_d11_video_format_supported(gi, A740_DXGI_FORMAT_B8G8R8A8_UNORM));
        CHECK(a740_d11_video_format_supported(gi, A740_DXGI_FORMAT_P010) == allow10);
    }

    /* Exact codec & 10-bit P010 matrix */
    uint32_t codec = 0;
    bool allow10 = false;
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileH264VldNoFgt, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_H264 && !allow10);
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileH264VldFgt, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_H264 && !allow10);
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileHevcVldMain, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_HEVC && !allow10);
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileHevcVldMain10, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_HEVC && allow10);
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileVp9VldProfile0, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_VP9 && !allow10);
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileVp9VldProfile2, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_VP9 && allow10);
    CHECK(a740_d11_video_profile_to_codec(&kA740ProfileAv1VldProfile0, &codec, &allow10));
    CHECK(codec == A740_IRIS_CODEC_AV1 && allow10);

    /* Unknown GUID must be rejected */
    CHECK(!a740_d11_video_profile_to_codec(&kA740DxvaNoEncrypt, &codec, &allow10));
    CHECK(!a740_d11_video_format_supported(&kA740DxvaNoEncrypt, A740_DXGI_FORMAT_NV12));
    g_tests_run++;
}

static void test_planar_yuv_repacker_nv12_and_p010(void) {
    /* 1. Padded NV12: 16x8 visible inside 32-stride x 16-height Iris DMA buffer */
    const uint32_t src_stride = 32u, src_h = 16u;
    const uint32_t dst_w = 16u, dst_h = 8u;
    uint8_t src_nv12[32u * 24u];
    memset(src_nv12, 0xEE, sizeof(src_nv12));
    for (uint32_t y = 0; y < dst_h; y++)
        for (uint32_t x = 0; x < dst_w; x++)
            src_nv12[y * src_stride + x] = (uint8_t)(0x10u + y * 16u + x);
    for (uint32_t y = 0; y < dst_h / 2u; y++)
        for (uint32_t x = 0; x < dst_w; x++)
            src_nv12[src_stride * src_h + y * src_stride + x] = (uint8_t)(0xA0u + y * 16u + x);

    uint8_t dst_nv12[16u * 12u];
    uint32_t out_pitch = 0u;
    size_t written = a740_d11_pack_planar_yuv(
        src_nv12, sizeof(src_nv12), src_stride, src_h,
        dst_w, dst_h, false, dst_nv12, sizeof(dst_nv12), &out_pitch);
    CHECK(written == 16u * 12u);
    CHECK(out_pitch == 16u);
    for (uint32_t y = 0; y < dst_h; y++)
        for (uint32_t x = 0; x < dst_w; x++)
            CHECK(dst_nv12[y * dst_w + x] == (uint8_t)(0x10u + y * 16u + x));
    for (uint32_t y = 0; y < dst_h / 2u; y++)
        for (uint32_t x = 0; x < dst_w; x++)
            CHECK(dst_nv12[dst_w * dst_h + y * dst_w + x] == (uint8_t)(0xA0u + y * 16u + x));

    /* 2. Padded 10-bit P010: 8x4 visible (row_bytes=16) inside 64-stride x 8-height buffer */
    uint8_t src_p010[64u * 12u];
    memset(src_p010, 0xCC, sizeof(src_p010));
    for (uint32_t y = 0; y < 4u; y++)
        for (uint32_t b = 0; b < 16u; b++)
            src_p010[y * 64u + b] = (uint8_t)(y * 32u + b);
    for (uint32_t y = 0; y < 2u; y++)
        for (uint32_t b = 0; b < 16u; b++)
            src_p010[64u * 8u + y * 64u + b] = (uint8_t)(0x80u + y * 32u + b);

    uint8_t dst_p010[16u * 6u];
    written = a740_d11_pack_planar_yuv(
        src_p010, sizeof(src_p010), 64u, 8u,
        8u, 4u, true, dst_p010, sizeof(dst_p010), &out_pitch);
    CHECK(written == 16u * 6u);
    CHECK(out_pitch == 16u);
    for (uint32_t y = 0; y < 4u; y++)
        for (uint32_t b = 0; b < 16u; b++)
            CHECK(dst_p010[y * 16u + b] == (uint8_t)(y * 32u + b));
    for (uint32_t y = 0; y < 2u; y++)
        for (uint32_t b = 0; b < 16u; b++)
            CHECK(dst_p010[16u * 4u + y * 16u + b] == (uint8_t)(0x80u + y * 32u + b));

    /* Buffer too small rejected cleanly */
    CHECK(a740_d11_pack_planar_yuv(src_p010, sizeof(src_p010), 64u, 8u, 8u, 4u, true, dst_p010, 32u, &out_pitch) == 0u);
    g_tests_run++;
}

static void test_bitstream_normalizer(void) {
    /* Multi-NAL AVCC -> Annex-B */
    const uint8_t avcc[] = {
        0x00, 0x00, 0x00, 0x03, 0x67, 0x42, 0x00,
        0x00, 0x00, 0x00, 0x02, 0x68, 0xCE,
    };
    const uint8_t expected[] = {
        0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00,
        0x00, 0x00, 0x00, 0x01, 0x68, 0xCE,
    };
    uint8_t out[64];
    size_t n = iris_normalize_bitstream(0u, avcc, sizeof(avcc), out, sizeof(out));
    CHECK(n == sizeof(expected));
    CHECK(memcmp(out, expected, sizeof(expected)) == 0);

    /* Existing Annex-B passthrough */
    n = iris_normalize_bitstream(1u, expected, sizeof(expected), out, sizeof(out));
    CHECK(n == sizeof(expected) && memcmp(out, expected, sizeof(expected)) == 0);

    /* VP9/AV1 OBU passthrough (codec >= 2) */
    const uint8_t av1_obu[] = { 0x12, 0x00, 0x0A, 0x0B, 0x0C };
    n = iris_normalize_bitstream(3u, av1_obu, sizeof(av1_obu), out, sizeof(out));
    CHECK(n == sizeof(av1_obu) && memcmp(out, av1_obu, sizeof(av1_obu)) == 0);

    /* Truncated / zero-length NAL rejected cleanly */
    const uint8_t bad_trunc[] = { 0x00, 0x00, 0x00, 0x10, 0x65 };
    const uint8_t bad_zero[]  = { 0x00, 0x00, 0x00, 0x00 };
    CHECK(iris_normalize_bitstream(0u, bad_trunc, sizeof(bad_trunc), out, sizeof(out)) == 0u);
    CHECK(iris_normalize_bitstream(0u, bad_zero, sizeof(bad_zero), out, sizeof(out)) == 0u);
    CHECK(iris_normalize_bitstream(0u, avcc, sizeof(avcc), out, 4u) == 0u);
    g_tests_run++;
}

int main(void) {
    test_kmd_alloc_abi_layout();
    test_tiling_and_format_classification();
    test_dxvk_misc_flags_normalization();
    test_topazgpu_alloc_pack_unpack_and_interop();
    test_format_support_augmentation();
    test_shader_cache_path_isolation();
    test_all_7_iris_video_profiles();
    test_planar_yuv_repacker_nv12_and_p010();
    test_bitstream_normalizer();
    printf("[PASS] test_d3d11_dxvk_host: ALL %d test groups passed!\n", g_tests_run);
    return 0;
}
