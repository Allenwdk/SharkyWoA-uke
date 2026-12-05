/*
 * test_d3d11_video_host.c - ASan/UBSan host unit tests for D3D11.1 Video DDI helpers:
 *   - iris_normalize_bitstream() (Annex-B passthrough, AVCC/HVCC length-prefix conversion,
 *     VP9/AV1 OBU passthrough, truncated/overflow safety)
 *   - WinIris IOCTL ABI struct sizes & magic constants
 *   - BT.709 / BT.601 YUV->BGRA color conversion & clamping math
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../umd/mesa_overlay/overlay/src/gallium/frontends/d3d10umd/win_iris_ioctl.h"
#include "../umd/mesa_overlay/overlay/src/gallium/frontends/d3d10umd/iris_bitstream_norm.h"

static uint8_t clamp_u8(int v) {
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static void yuv_to_bgra(int Y, int U, int V, int bt709, uint8_t out[4]) {
    int c = Y - 16; if (c < 0) c = 0;
    int d = U - 128;
    int e = V - 128;
    int r, g, b;
    if (bt709) {
        r = (298 * c + 459 * e + 128) >> 8;
        g = (298 * c - 55 * d - 136 * e + 128) >> 8;
        b = (298 * c + 541 * d + 128) >> 8;
    } else {
        r = (298 * c + 409 * e + 128) >> 8;
        g = (298 * c - 100 * d - 208 * e + 128) >> 8;
        b = (298 * c + 516 * d + 128) >> 8;
    }
    out[0] = clamp_u8(b);
    out[1] = clamp_u8(g);
    out[2] = clamp_u8(r);
    out[3] = 255;
}

int main(void) {
    /* 1. Verify QcomIris IOCTL ABI layout matches WinQcomIris.sys */
    assert(WIN_IRIS_ABI_VERSION == 0x00020000U);
    assert(IOCTL_IRIS_OPEN_SESSION == 0x00222004U);
    assert(IOCTL_IRIS_DECODE_FRAME == 0x00222008U);
    assert(IOCTL_IRIS_CLOSE_SESSION == 0x00222010U);
    assert(sizeof(WIN_IRIS_OPEN_REQ) == 16);
    assert(sizeof(WIN_IRIS_OPEN_RESP) == 24);
    assert(sizeof(WIN_IRIS_DECODE_REQ) == 24);
    assert(sizeof(WIN_IRIS_DECODE_RESP) == 48);

    /* 2. Annex-B passthrough for H.264 / HEVC */
    const uint8_t annexb[] = { 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E };
    uint8_t out[64];
    size_t n = iris_normalize_bitstream(IRIS_CODEC_H264, annexb, sizeof(annexb), out, sizeof(out));
    assert(n == sizeof(annexb));
    assert(memcmp(out, annexb, sizeof(annexb)) == 0);

    /* 3. AVCC/HVCC 4-byte length prefix -> Annex-B conversion */
    const uint8_t avcc[] = {
        0x00, 0x00, 0x00, 0x03, 0x67, 0x42, 0x00,
        0x00, 0x00, 0x00, 0x02, 0x68, 0xCE
    };
    const uint8_t expected[] = {
        0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00,
        0x00, 0x00, 0x00, 0x01, 0x68, 0xCE
    };
    n = iris_normalize_bitstream(IRIS_CODEC_H264, avcc, sizeof(avcc), out, sizeof(out));
    assert(n == sizeof(expected));
    assert(memcmp(out, expected, sizeof(expected)) == 0);

    /* 4. VP9/AV1 OBU passthrough untouched */
    const uint8_t av1_obu[] = { 0x12, 0x00, 0x0A, 0x0B, 0x0C };
    n = iris_normalize_bitstream(IRIS_CODEC_AV1, av1_obu, sizeof(av1_obu), out, sizeof(out));
    assert(n == sizeof(av1_obu));
    assert(memcmp(out, av1_obu, sizeof(av1_obu)) == 0);

    /* 5. Truncated / overflow rejection */
    const uint8_t bad_avcc[] = { 0x00, 0x00, 0x02, 0x00, 0x65 };
    assert(iris_normalize_bitstream(IRIS_CODEC_H264, bad_avcc, sizeof(bad_avcc), out, sizeof(out)) == 0);
    assert(iris_normalize_bitstream(IRIS_CODEC_H264, annexb, sizeof(annexb), out, 4) == 0);

    /* 6. BT.709 / BT.601 YUV->BGRA math */
    uint8_t px[4];
    yuv_to_bgra(16, 128, 128, 1, px);  /* black */
    assert(px[0] == 0 && px[1] == 0 && px[2] == 0 && px[3] == 255);
    yuv_to_bgra(235, 128, 128, 1, px); /* white */
    assert(px[0] == 255 && px[1] == 255 && px[2] == 255 && px[3] == 255);
    yuv_to_bgra(81, 90, 240, 0, px);   /* red */
    assert(px[2] >= 245 && px[1] <= 10 && px[0] <= 10);

    printf("test_d3d11_video_host: ALL PASSED!\n");
    return 0;
}
