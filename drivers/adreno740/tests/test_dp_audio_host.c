#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kmd/src/dp.h"

static void fix_edid_checksum(uint8_t block[128])
{
    uint32_t sum = 0U;
    for (unsigned i = 0U; i < 127U; i++) {
        sum += block[i];
    }
    block[127] = (uint8_t)((256U - (sum & 0xFFU)) & 0xFFU);
}

static void make_base_edid(uint8_t block[128], uint8_t ext_count)
{
    static const uint8_t hdr[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    memset(block, 0, 128);
    memcpy(block, hdr, 8);
    block[18] = 1U;
    block[19] = 4U;
    block[126] = ext_count;
    fix_edid_checksum(block);
}

static void make_cta_audio_ext(uint8_t ext[128], uint8_t flags,
                               const uint8_t *dbc, size_t dbc_len)
{
    memset(ext, 0, 128);
    ext[0] = A740_DP_EDID_EXT_CTA;
    ext[1] = 0x03U; /* CTA-861 rev 3 */
    ext[2] = (uint8_t)(4U + dbc_len);
    ext[3] = flags;
    if (dbc && dbc_len > 0U) {
        memcpy(ext + 4U, dbc, dbc_len);
    }
    fix_edid_checksum(ext);
}

/* Independent reference of mainline drivers/gpu/drm/msm/dp/dp_utils.c parity */
static uint8_t ref_dp_parity(uint8_t byte)
{
    uint8_t x0 = 0U, x1 = 0U;
    for (unsigned i = 0U; i < 2U; i++) {
        uint8_t nibble = (uint8_t)((byte >> (i * 4U)) & 0x0FU);
        uint8_t ci = (uint8_t)(nibble ^ x1);
        uint8_t c[4] = {
            (uint8_t)((ci >> 0) & 1U),
            (uint8_t)((ci >> 1) & 1U),
            (uint8_t)((ci >> 2) & 1U),
            (uint8_t)((ci >> 3) & 1U)
        };
        uint8_t g0 = (uint8_t)(c[3] | ((c[0] ^ c[3]) << 1) | (c[1] << 2) | (c[2] << 3));
        uint8_t g1 = (uint8_t)((c[0] ^ c[3]) | ((c[0] ^ c[1] ^ c[3]) << 1) |
                               ((c[1] ^ c[2]) << 2) | ((c[2] ^ c[3]) << 3));
        x1 = (uint8_t)(x0 ^ g1);
        x0 = g0;
    }
    return (uint8_t)(x1 | (x0 << 4));
}

static void test_register_offsets(void)
{
    /* Verify exact mainline SM8550 DP0 (0x0AE90000 + link 0x400) register offsets */
    assert(SM8550_PA_DP_AHB  == 0x0AE90000ULL);
    assert(SM8550_PA_DP_AUX  == 0x0AE90200ULL);
    assert(SM8550_PA_DP_LINK == 0x0AE90400ULL);
    assert(SM8550_PA_DP_P0   == 0x0AE91000ULL);
    assert(SM8550_PA_DP_P1   == 0x0AE91400ULL);

    assert(REG_DP_MAINLINK_LEVELS        == 0x0044U);
    assert(REG_DP_AUDIO_TIMING_GEN       == 0x0080U);
    assert(REG_DP_AUDIO_TIMING_RBR_32    == 0x0084U);
    assert(REG_DP_AUDIO_TIMING_HBR_32    == 0x0088U);
    assert(REG_DP_AUDIO_TIMING_RBR_44    == 0x008CU);
    assert(REG_DP_AUDIO_TIMING_HBR_44    == 0x0090U);
    assert(REG_DP_AUDIO_TIMING_RBR_48    == 0x0094U);
    assert(REG_DP_AUDIO_TIMING_HBR_48    == 0x0098U);

    assert(REG_DP_AUDIO_CFG              == 0x0200U);
    assert(REG_DP_AUDIO_STATUS           == 0x0204U);
    assert(REG_DP_AUDIO_PKT_CTRL         == 0x0208U);
    assert(REG_DP_AUDIO_PKT_CTRL2        == 0x020CU);
    assert(REG_DP_AUDIO_ACR_CTRL         == 0x0210U);
    assert(REG_DP_AUDIO_CTRL_RESET       == 0x0214U);
    assert(REG_DP_SDP_CFG                == 0x0228U);
    assert(REG_DP_SDP_CFG2               == 0x022CU);
    assert(REG_DP_AUDIO_TIMESTAMP_0      == 0x0230U);
    assert(REG_DP_AUDIO_TIMESTAMP_1      == 0x0234U);
    assert(REG_DP_AUDIO_STREAM_0         == 0x0240U);
    assert(REG_DP_AUDIO_STREAM_1         == 0x0244U);
    assert(REG_DP_SDP_CFG3               == 0x024CU);
    assert(REG_DP_AUDIO_COPYMANAGEMENT_0 == 0x0278U);
    assert(REG_DP_AUDIO_COPYMANAGEMENT_1 == 0x027CU);
    assert(REG_DP_AUDIO_ISRC_0           == 0x0290U);
    assert(REG_DP_AUDIO_ISRC_1           == 0x0294U);
    assert(REG_DP_AUDIO_INFOFRAME_0      == 0x02A8U);
    assert(REG_DP_AUDIO_INFOFRAME_1      == 0x02ACU);
    assert(REG_DP_AUDIO_INFOFRAME_2      == 0x02B0U);
    assert(REG_DP_GENERIC0_0             == 0x0300U);
    assert(REG_DP_GENERIC0_9             == 0x0324U);
}

static void test_edid_audio_parsing(void)
{
    uint8_t edid[256];
    A740_DP_AUDIO_CAPS caps;

    /* 1. CTA-861 with Basic Audio + 3 SADs (2ch LPCM, 6ch LPCM, 6ch AC3) + Speaker Allocation */
    make_base_edid(edid, 1U);
    const uint8_t dbc[] = {
        /* Audio Data Block: tag=1, len=9 (3 SADs x 3 bytes) */
        (uint8_t)((A740_DP_CTA_TAG_AUDIO << 5) | 9U),
        /* SAD 0: LPCM (1), 2ch (1), 32/44.1/48/96/192k (0x57), 16/20/24-bit (0x07) */
        (uint8_t)((A740_DP_AUD_FMT_LPCM << 3) | 1U), 0x57U, 0x07U,
        /* SAD 1: LPCM (1), 6ch (5), 48/96k (0x14), 24-bit (0x04) */
        (uint8_t)((A740_DP_AUD_FMT_LPCM << 3) | 5U), 0x14U, 0x04U,
        /* SAD 2: AC-3 (2), 6ch (5), 32/44.1/48k (0x07), max bitrate 640kbps (80) */
        (uint8_t)((A740_DP_AUD_FMT_AC3 << 3) | 5U), 0x07U, 80U,
        /* Speaker Allocation Data Block: tag=4, len=3 -> 5.1 (0x0F) */
        (uint8_t)((A740_DP_CTA_TAG_SPEAKER << 5) | 3U),
        0x0FU, 0x00U, 0x00U
    };
    make_cta_audio_ext(edid + 128U, A740_DP_CTA_BASIC_AUDIO_BIT, dbc, sizeof(dbc));

    assert(a740_dp_parse_edid_audio(edid, sizeof(edid), &caps) == 0);
    assert(caps.has_cta_ext == 1U);
    assert(caps.basic_audio == 1U);
    assert(caps.sad_count == 3U);
    assert(caps.max_lpcm_channels == 6U);
    assert(caps.lpcm_rate_mask == 0x57U);
    assert(caps.lpcm_bits_mask == 0x07U);
    assert(caps.speaker_alloc == 0x0FU);
    assert(caps.sads[0].format_code == A740_DP_AUD_FMT_LPCM && caps.sads[0].max_channels == 2U);
    assert(caps.sads[1].format_code == A740_DP_AUD_FMT_LPCM && caps.sads[1].max_channels == 6U);
    assert(caps.sads[2].format_code == A740_DP_AUD_FMT_AC3  && caps.sads[2].max_channels == 6U);

    /* 2. CTA-861 with Basic Audio flag ONLY (no Audio Data Block) -> 2ch 16-bit 32/44.1/48k fallback */
    make_cta_audio_ext(edid + 128U, A740_DP_CTA_BASIC_AUDIO_BIT, NULL, 0U);
    assert(a740_dp_parse_edid_audio(edid, sizeof(edid), &caps) == 0);
    assert(caps.has_cta_ext == 1U);
    assert(caps.basic_audio == 1U);
    assert(caps.sad_count == 0U);
    assert(caps.max_lpcm_channels == 2U);
    assert(caps.lpcm_rate_mask == (A740_DP_AUD_RATE_32K | A740_DP_AUD_RATE_44K1 | A740_DP_AUD_RATE_48K));
    assert(caps.lpcm_bits_mask == A740_DP_AUD_BITS_16);

    /* 3. Base-only EDID (no CTA extension) -> succeeds with zero audio caps */
    make_base_edid(edid, 0U);
    assert(a740_dp_parse_edid_audio(edid, 128U, &caps) == 0);
    assert(caps.has_cta_ext == 0U && caps.basic_audio == 0U && caps.sad_count == 0U);

    /* 4. Corrupted CTA extension checksum MUST fail */
    make_base_edid(edid, 1U);
    make_cta_audio_ext(edid + 128U, A740_DP_CTA_BASIC_AUDIO_BIT, dbc, sizeof(dbc));
    edid[255] ^= 0x01U;
    assert(a740_dp_parse_edid_audio(edid, sizeof(edid), &caps) < 0);

    /* 5. Corrupted base checksum, truncated buffer, and malformed DBC length */
    edid[127] ^= 0x01U;
    assert(a740_dp_parse_edid_audio(edid, sizeof(edid), &caps) < 0);
    assert(a740_dp_parse_edid_audio(edid, 64U, &caps) < 0);
    assert(a740_dp_parse_edid_audio(NULL, sizeof(edid), &caps) < 0);

    make_base_edid(edid, 1U);
    const uint8_t bad_dbc[] = { (uint8_t)((A740_DP_CTA_TAG_AUDIO << 5) | 30U), 0x09U, 0x07U };
    make_cta_audio_ext(edid + 128U, 0U, bad_dbc, sizeof(bad_dbc));
    assert(a740_dp_parse_edid_audio(edid, sizeof(edid), &caps) == 0);
    assert(caps.sad_count == 0U);
}

static void test_acr_tables(void)
{
    static const struct {
        uint8_t  code;
        uint64_t lclk_hz;
        uint32_t expected_acr_ctrl;
    } kLinks[] = {
        { DP_LINK_RATE_RBR,  162000000ULL, 0x80004100U },
        { DP_LINK_RATE_HBR,  270000000ULL, 0x80004110U },
        { DP_LINK_RATE_HBR2, 540000000ULL, 0x80004120U },
        { DP_LINK_RATE_HBR3, 810000000ULL, 0x80004130U },
    };
    static const uint32_t kRates[] = {
        32000U, 44100U, 48000U, 88200U, 96000U, 176400U, 192000U
    };

    for (size_t li = 0U; li < sizeof(kLinks) / sizeof(kLinks[0]); li++) {
        assert(a740_dp_audio_acr_ctrl_reg(kLinks[li].code) == kLinks[li].expected_acr_ctrl);
        for (size_t ri = 0U; ri < sizeof(kRates) / sizeof(kRates[0]); ri++) {
            uint32_t m = 0U, n = 0U;
            assert(a740_dp_calc_audio_acr(kLinks[li].code, kRates[ri], &m, &n) == 0);
            assert(n == DP_AUDIO_ACR_NAUD_DEFAULT);
            /* Verify Maud = round(512 * Fs * Naud / f_LS_Clk) */
            uint64_t num = 512ULL * (uint64_t)kRates[ri] * (uint64_t)n;
            uint32_t expected_m = (uint32_t)((num + kLinks[li].lclk_hz / 2ULL) / kLinks[li].lclk_hz);
            assert(m == expected_m);
        }
    }

    /* Explicit DisplayPort 1.4 Table 2-104 spot checks */
    uint32_t m = 0U, n = 0U;
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_RBR,  48000U, &m, &n) == 0 && m == 4971U && n == 32768U);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR,  48000U, &m, &n) == 0 && m == 2983U && n == 32768U);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR2, 48000U, &m, &n) == 0 && m == 1491U && n == 32768U);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR3, 48000U, &m, &n) == 0 && m == 994U  && n == 32768U);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR,  44100U, &m, &n) == 0 && m == 2740U && n == 32768U);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR2, 192000U, &m, &n) == 0 && m == 5965U && n == 32768U);

    /* Invalid inputs MUST fail */
    assert(a740_dp_calc_audio_acr(0xFFU, 48000U, &m, &n) < 0);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR, 22050U, &m, &n) < 0);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR, 48000U, NULL, &n) < 0);
    assert(a740_dp_calc_audio_acr(DP_LINK_RATE_HBR, 48000U, &m, NULL) < 0);
}

static void test_sdp_parity_and_infoframe(void)
{
    /* Exhaustively check all 256 single-byte parity values against mainline dp_utils.c */
    for (uint32_t b = 0U; b <= 0xFFU; b++) {
        assert(a740_dp_sdp_parity(b) == ref_dp_parity((uint8_t)b));
    }

    /* Stereo 48 kHz 16-bit Audio InfoFrame */
    uint32_t sdp[4] = { 0U, 0U, 0U, 0U };
    assert(a740_dp_build_audio_infoframe(2U, 48000U, 16U, sdp) == 0);
    assert((sdp[0] & 0xFFU) == 0x00U);
    assert(((sdp[0] >> 8) & 0xFFU) == ref_dp_parity(0x00U));
    assert(((sdp[0] >> 16) & 0xFFU) == 0x84U);
    assert(((sdp[0] >> 24) & 0xFFU) == ref_dp_parity(0x84U));
    assert((sdp[1] & 0xFFU) == 0x1BU);
    assert(((sdp[1] >> 8) & 0xFFU) == ref_dp_parity(0x1BU));
    assert(((sdp[1] >> 16) & 0xFFU) == 0x44U);
    assert(((sdp[1] >> 24) & 0xFFU) == ref_dp_parity(0x44U));
    /* DB0 = (LPCM=1 << 4) | (2-1) = 0x11; DB1 = (48k=3 << 2) | (16b=1) = 0x0D; DB2 = 0; DB3 = CA(2ch) = 0x00 */
    assert(sdp[2] == 0x00000D11U);
    assert(sdp[3] == 0x00000000U);

    /* 5.1 (6ch) 96 kHz 24-bit Audio InfoFrame */
    assert(a740_dp_build_audio_infoframe(6U, 96000U, 24U, sdp) == 0);
    /* DB0 = 0x15; DB1 = (5<<2)|3 = 0x17; DB2 = 0; DB3 = 0x0B */
    assert(sdp[2] == 0x0B001715U);
    assert(sdp[3] == 0x00000000U);

    /* 7.1 (8ch) 192 kHz 24-bit Audio InfoFrame */
    assert(a740_dp_build_audio_infoframe(8U, 192000U, 24U, sdp) == 0);
    /* DB0 = 0x17; DB1 = (7<<2)|3 = 0x1F; DB2 = 0; DB3 = 0x13 */
    assert(sdp[2] == 0x13001F17U);

    /* Audio Stream SDP header packing check (2ch -> HB3 = 1) */
    uint32_t stream_hdr[2] = { 0U, 0U };
    a740_dp_pack_sdp_header(0x00U, DP_SDP_TYPE_AUDIO_STREAM, 0x00U, 1U, stream_hdr);
    assert(((stream_hdr[0] >> 16) & 0xFFU) == 0x02U);
    assert(((stream_hdr[1] >> 16) & 0xFFU) == 0x01U);
    assert(((stream_hdr[1] >> 24) & 0xFFU) == ref_dp_parity(0x01U));

    /* Invalid InfoFrame inputs MUST fail */
    assert(a740_dp_build_audio_infoframe(1U, 48000U, 16U, sdp) < 0);
    assert(a740_dp_build_audio_infoframe(9U, 48000U, 16U, sdp) < 0);
    assert(a740_dp_build_audio_infoframe(2U, 40000U, 16U, sdp) < 0);
    assert(a740_dp_build_audio_infoframe(2U, 48000U, 32U, sdp) < 0);
    assert(a740_dp_build_audio_infoframe(2U, 48000U, 16U, NULL) < 0);

    /* Safe-to-exit levels (mainline msm_dp_audio_safe_to_exit_level) */
    assert(a740_dp_audio_safe_to_exit_level(1U) == 14U);
    assert(a740_dp_audio_safe_to_exit_level(2U) == 8U);
    assert(a740_dp_audio_safe_to_exit_level(4U) == 5U);
}

int main(void)
{
    test_register_offsets();
    test_edid_audio_parsing();
    test_acr_tables();
    test_sdp_parity_and_infoframe();

    printf("PASS: SM8550 DP0 Audio (EDID CTA-861 SAD, ACR M/N, SDP GF(2^4) Parity & Audio InfoFrame) ASan+UBSan tests\n");
    return 0;
}
