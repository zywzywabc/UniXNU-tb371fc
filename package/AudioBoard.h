// SPDX-License-Identifier: BSD-2-Clause-Patent
// tb371fc (Lenovo Xiaoxin Pad Pro 12.7 2023, SM8250-AC "kona") internal audio board facts and pure helpers
// for Tb371fcAudio.cpp / Tb371fcSound.cpp; host-tested by AudioTests.c.
//
// Hardware topology (Linux mainline board DTS: tb371fc-port/.../0002-arm64-dts-qcom-sm8250-add-Lenovo-TB371FC.patch):
//   1. Quad NXP TFA9894 N1A1 smart speaker amplifiers on i2c15 (QUPV3_2 SE2, i2c@884000), 7-bit addresses
//      0x34 (pri_l), 0x35 (pri_r), 0x36 (sec_l), 0x37 (sec_r); active-high resets on TLMM GPIO 115, 117, 118, 116.
//      They share PRIMARY_TDM_RX_0 (q6afedai DAI id 24, AFE port 0x9000) on MI2S0: GPIO 138 sck, 139 data0,
//      140 data1, 141 ws (WEST, function 1, 8 mA, bias-disable). TDM: sync-mode 1, sync-src 1, data-out 0,
//      invert-sync 1, data-delay 1, data-align 0. Tuning: the device's own tfa98xx_QS.cnt / tfa98xx_YC.cnt.
//   2. Qualcomm WCD9380 audio codec (headset/mic, reset GPIO 32 SOUTH) on SoundWire SWR1 (RX @ 0x03210000) &
//      SWR2 (TX @ 0x03230000), backed by LPASS RX/TX/VA macros (0x03200000, 0x03220000, 0x03370000).
//   3. Qualcomm ADSP remoteproc @ 0x17300000 (adsp_mem @ 0x8bb00000 size 0x2500000, Xiaomi-signed adsp.mbn,
//      IPCC mailbox @ 0x00408000 GIC_SPI 229).
//
// Sources:
//   - ref_linux/sm8250.dtsi: i2c15 = i2c@884000 under qupv3_id_2 geniqup@8c0000 (clock GCC_QUPV3_WRAP2_S1_CLK,
//     GIC_SPI 583, qup_i2c15_default on gpio44/gpio45), qupv3 wrapper 2 clocks.
//   - ref_linux/gcc-sm8250.c: wrap2 m/s_ahb (halt 0x1e004/0x1e008, vote 0x52010 bits 2/1), core / core_2x
//     (halt 0x23270/0x23278, vote bits 0/3), s1 (halt 0x1e13c, RCG cmd 0x1e140, vote bit 5), parent map 0 (TCXO=0).
//   - Linux mainline drivers/pinctrl/qcom/pinctrl-sm8250.c: GPIO 44/45 SOUTH func qup15, GPIO 138..141 WEST
//     func mi2s0_*, GPIO 115..118 NORTH, GPIO 32/62/129 SOUTH, GPIO 133..137/144 WEST.
//   - Linux dt-bindings/sound/qcom,q6dsp-lpass-ports.h: PRIMARY_TDM_RX_0 = 24; sound/soc/qcom/qdsp6/q6afe.c:
//     AFE_PORT_ID_PRIMARY_TDM_RX = 0x9000; q6afe.h: Q6AFE_LPASS_CLK_ID_PRI_TDM_IBIT = 0x200.
//   - NXP TFA98xx downstream driver (tb371fc-port/.../0001-13-ASoC-codecs-import-the-TFA98xx-downstream-driver.patch):
//     tfa9894_tfafieldnames.h (reg 0x00 PWDN/I2CR, 0x03 REV, 0x10 STATUS, 0x51 CFSM/VOL, 0x90 RST), tfa_init.c
//     (tfa9894_specific optimal settings), tfa_dsp.c (0x51[15:8] volume: 0x00 = 0 dB, 0.5 dB per step, 0xFF mute).
#ifndef TB371FC_AUDIO_BOARD_H

// ===== TB371FC audio: quad NXP TFA9894 on i2c15 (i2c@884000, QUPV3_2 SE2), shared primary TDM =====
#define AUD_QUP2_WRAPPER_BASE   0x008c0000ULL   // geniqup@8c0000 (qupv3_id_2)
#include <stddef.h>
#include <stdint.h>
#define AUD_QUP2_WRAPPER_SIZE   0x6000ULL
#define AUD_QUP2_SMMU_SID       0x63u

#define AUD_I2C15_BASE          0x00884000ULL   // i2c@884000 = QUPV3_2 SE2 (i2c15)
#define AUD_I2C15_SIZE          0x4000ULL
#define AUD_I2C15_GIC_SPI       583u
#define AUD_I2C15_INTID         (AUD_I2C15_GIC_SPI + 32u)

// GCC base and the vote page: wrapper 0 votes live at 0x52008, wrapper 2 votes at 0x52010 (gcc-sm8250.c).
#define AUD_GCC_BASE            0x00100000ULL
#define AUD_GCC_VOTE_PAGE       0x52000u
#define AUD_CBCR_CLK_OFF        (1u << 31)

// GCC QUPV3 wrapper 2 votes live in a second vote register (gcc-sm8250.c: enable_reg 0x52010).
#define AUD_GCC_VOTE_WRAP2      0x52010u
#define AUD_VOTE_WRAP2_CORE     (1u << 0)       // gcc_qupv3_wrap2_core_clk    halt 0x23270
#define AUD_VOTE_WRAP2_S_AHB    (1u << 1)       // gcc_qupv3_wrap_2_s_ahb_clk  halt 0x1e008
#define AUD_VOTE_WRAP2_M_AHB    (1u << 2)       // gcc_qupv3_wrap_2_m_ahb_clk  halt 0x1e004
#define AUD_VOTE_WRAP2_CORE_2X  (1u << 3)       // gcc_qupv3_wrap2_core_2x_clk halt 0x23278
#define AUD_VOTE_WRAP2_S1       (1u << 5)       // gcc_qupv3_wrap2_s1_clk      halt 0x1e13c, RCG 0x1e140
#define AUD_VOTE_WRAP2_ALL      (AUD_VOTE_WRAP2_CORE | AUD_VOTE_WRAP2_S_AHB | AUD_VOTE_WRAP2_M_AHB | \
                                 AUD_VOTE_WRAP2_CORE_2X | AUD_VOTE_WRAP2_S1)
#define AUD_HALT_WRAP2_M_AHB    0x1e004u
#define AUD_HALT_WRAP2_S_AHB    0x1e008u
#define AUD_HALT_WRAP2_S1       0x1e13cu
#define AUD_S1_WRAP2_RCG        0x1e140u
#define AUD_HALT_WRAP2_CORE     0x23270u
#define AUD_HALT_WRAP2_CORE_2X  0x23278u

// RCG2 CFG register (at cmd_rcgr + 0): [7:0] SRC_SEL, [12:8] SRC_DIV (hardware divider = SRC_DIV + 1).
#define AUD_RCG_CFG_SRC_MASK    0x00001FFFu
#define AUD_RCG_SRC_TCXO        0u              // gcc_parent_map_0: P_BI_TCXO = 0
#define AUD_RCG_DIV_1           1u              // 19.2 MHz / 1

// i2c15 pins: GPIO 44 (SDA) / 45 (SCL), SOUTH tile, function qup15 = 1, 2 mA, bias-disable.
#define AUD_GPIO_I2C15_SDA      44u
#define AUD_GPIO_I2C15_SCL      45u
#define AUD_FUNC_QUP15          1u

// LPASS / ADSP / SoundWire / IPCC hardware blocks (sm8250.dtsi & board DTS).
#define AUD_ADSP_BASE           0x17300000ULL   // adsp: remoteproc@17300000
#define AUD_ADSP_SIZE           0x100ULL
#define AUD_ADSP_MEM_BASE       0x8bb00000ULL   // tb371fc reserved-memory adsp@8bb00000
#define AUD_ADSP_MEM_SIZE       0x02500000ULL
#define AUD_ADSP_PAS_ID         1u
#define AUD_IPCC_BASE           0x00408000ULL   // ipcc: mailbox@408000
#define AUD_IPCC_SIZE           0x1000ULL
#define AUD_IPCC_GIC_SPI        229u

#define AUD_RXMACRO_BASE        0x03200000ULL   // rxmacro@3200000
#define AUD_RXMACRO_SIZE        0x1000ULL
#define AUD_SWR1_BASE           0x03210000ULL   // swr1: soundwire@3210000 (WCD9380-rx @ 0,4)
#define AUD_SWR1_SIZE           0x2000ULL
#define AUD_SWR1_GIC_SPI        298u
#define AUD_TXMACRO_BASE        0x03220000ULL   // txmacro@3220000
#define AUD_TXMACRO_SIZE        0x1000ULL
#define AUD_SWR2_BASE           0x03230000ULL   // swr2: soundwire@3230000 (WCD9380-tx @ 0,3)
#define AUD_SWR2_SIZE           0x2000ULL
#define AUD_SWR2_GIC_SPI        297u
#define AUD_VAMACRO_BASE        0x03370000ULL   // vamacro: codec@3370000 (DMIC 4.8 MHz)
#define AUD_VAMACRO_SIZE        0x1000ULL
#define AUD_LPASS_TLMM_BASE     0x033c0000ULL   // lpass_tlmm: pinctrl@33c0000
#define AUD_LPASS_TLMM_SIZE     0x20000ULL
#define AUD_LPASS_TLMM_SLEW     0x03550000ULL
#define AUD_LPASS_TLMM_SLEW_SZ  0x10000ULL

// Q6AFE primary TDM routing identifiers (board DTS sound: speaker-dai-link / q6afedai dai@18).
#define AUD_DAI_PRI_TDM_RX_0    24u             // dt-bindings PRIMARY_TDM_RX_0
#define AUD_AFE_PORT_PRI_TDM_RX 0x9000u         // AFE_PORT_ID_PRIMARY_TDM_RX_0
#define AUD_AFE_CLK_PRI_TDM_IBIT 0x200u         // Q6AFE_LPASS_CLK_ID_PRI_TDM_IBIT
#define AUD_TDM_SYNC_MODE       1u              // qcom,tdm-sync-mode
#define AUD_TDM_SYNC_SRC        1u              // qcom,tdm-sync-src
#define AUD_TDM_DATA_OUT        0u              // qcom,tdm-data-out
#define AUD_TDM_INVERT_SYNC     1u              // qcom,tdm-invert-sync (differs from the pad-6 tertiary line)
#define AUD_TDM_DATA_DELAY      1u              // qcom,tdm-data-delay
#define AUD_TDM_DATA_ALIGN      0u              // qcom,tdm-data-align

// TLMM tiles and GPIO pins (pinctrl-sm8250.c).
#define AUD_TLMM_BASE           0x0f000000ULL
#define AUD_TILE_WEST           0x100000u
#define AUD_TILE_SOUTH          0x500000u
#define AUD_TILE_NORTH          0x900000u
#define AUD_GPIO_STRIDE         0x1000u

// Primary TDM (pri_tdm_active): MI2S0, all WEST, function 1, 8 mA drive, bias-disable.
#define AUD_GPIO_TDM_SCK        138u            // mi2s0_sck
#define AUD_GPIO_TDM_DIN        139u            // mi2s0_data0
#define AUD_GPIO_TDM_DOUT       140u            // mi2s0_data1
#define AUD_GPIO_TDM_WS         141u            // mi2s0_ws
#define AUD_FUNC_GPIO           0u
#define AUD_FUNC_MI2S0          1u
#define AUD_DRIVE_2MA           0u
#define AUD_DRIVE_8MA           3u              // (8/2 - 1) = 3

// WCD9380 codec reset GPIO (active-low, SOUTH).
#define AUD_GPIO_WCD9380_RST    32u

// Quad TFA9894 speaker amplifiers (board DTS &i2c15 tfa9894_pri_l/pri_r/sec_l/sec_r).
#define AUD_AMP_COUNT           4u
struct aud_amp_desc {
    uint8_t  index;
    uint8_t  i2c_addr;      // 7-bit I2C address on i2c15
    uint16_t reset_gpio;    // active-high TLMM GPIO
    const char *label;
};

static const struct aud_amp_desc kTb371fcAmps[AUD_AMP_COUNT] = {
    { 0u, 0x34u, 115u, "tfa9894_pri_l" },   // Primary Left
    { 1u, 0x35u, 117u, "tfa9894_pri_r" },   // Primary Right
    { 2u, 0x36u, 118u, "tfa9894_sec_l" },   // Secondary Left
    { 3u, 0x37u, 116u, "tfa9894_sec_r" },   // Secondary Right
};

// TFA9894 register-level constants not covered by Tfa9894Core.h (tfa9894_tfafieldnames.h).
#define AUD_TFA_REG_MODE        0x00u           // PWDN bit0, CFE bit1, AMPE bit2, DCA bit3, I2CR bit4
#define AUD_TFA_MODE_PWDN       (1u << 0)
#define AUD_TFA_MODE_I2CR       (1u << 4)
#define AUD_TFA_REG_DSPRESET    0x90u           // RST bit0 = CoolFlux DSP reset
#define AUD_TFA_DSP_RST         (1u << 0)
#define AUD_TFA_REG_STATUS      0x10u           // VDDS0 PLLS1 OTDS2 OVDS3 UVDS4 OCDS5 CLKS6 MTPB7 NOCLK8 ...
#define AUD_TFA_STATUS_OTDS     (1u << 2)
#define AUD_TFA_STATUS_OVDS     (1u << 3)
#define AUD_TFA_STATUS_UVDS     (1u << 4)
#define AUD_TFA_STATUS_OCDS     (1u << 5)
#define AUD_TFA_STATUS_CLKS     (1u << 6)
#define AUD_TFA_STATUS_NOCLK    (1u << 8)
#define AUD_TFA_STATUS_FAULTS   (AUD_TFA_STATUS_OTDS | AUD_TFA_STATUS_OVDS | AUD_TFA_STATUS_UVDS | AUD_TFA_STATUS_OCDS)
#define AUD_TFA_REG_CFSM_VOL    0x51u           // [3] CFSM soft mute, [15:8] VOL (0x00 = 0 dB, 0.5 dB/step, 0xFF mute)
#define AUD_TFA_CFSM_BIT        3u
#define AUD_TFA_VOL_SHIFT       8u
#define AUD_TFA_VOL_MUTE        0xFFu

// GENI I2C registers & 400 kHz timing at 19.2 MHz TCXO (shared with BacklightBoard.h; self-contained).
#define AUD_GENI_STATUS         0x040u
#define AUD_GENI_SER_M_CLK_CFG  0x048u
#define AUD_GENI_FW_REVISION_RO 0x068u
#define AUD_GENI_BYTE_GRAN      0x254u
#define AUD_GENI_DMA_MODE_EN    0x258u
#define AUD_GENI_TX_PACK0       0x260u
#define AUD_GENI_TX_PACK1       0x264u
#define AUD_I2C_TX_TRANS_LEN    0x26cu
#define AUD_I2C_RX_TRANS_LEN    0x270u
#define AUD_I2C_SCL_COUNTERS    0x278u
#define AUD_GENI_RX_PACK0       0x284u
#define AUD_GENI_RX_PACK1       0x288u
#define AUD_GENI_M_CMD0         0x600u
#define AUD_GENI_M_CMD_CTRL     0x604u
#define AUD_GENI_M_IRQ_STATUS   0x610u
#define AUD_GENI_M_IRQ_CLEAR    0x618u
#define AUD_GENI_TX_FIFO0       0x700u
// Four 8-bit FIFO vectors, shifting each I2C byte MSB first.
#define AUD_GENI_I2C_PACK_0     0x0007f8feu
#define AUD_GENI_I2C_PACK_1     0x000ffefeu
#define AUD_GENI_RX_FIFO_STATUS  0x804u
#define AUD_GENI_RX_FIFO_WORDS   0x01ffffffu
#define AUD_GENI_RX_FIFO0       0x780u
#define AUD_GENI_PROTO_I2C      3u
#define AUD_I2C_400K_CLK_DIV    2u
#define AUD_I2C_400K_SCL_CNT    ((5u << 20) | (11u << 10) | 22u)

// CoreAudio default stream format & Darwin 26/27 VirtualAudio HAL descriptors for Tb371fcAudioEngine.
// Darwin VirtualAudio.plugin UID/volume/silence-guard patterns informed by oosexgang/hakios-xnu-kernel
// (components/audio/audio_plugin.c & drivers/board/audio.c; APSL-2.0, clean-room BSD-2-Clause-Patent impl).
#define AUD_DEFAULT_RATE_HZ         48000u
#define AUD_DEFAULT_CHANNELS        2u
#define AUD_QUAD_CHANNELS           4u
#define AUD_DEFAULT_BIT_DEPTH       16u
#define AUD_HAL_TIMESTAMP_PERIOD    16384u
#define AUD_HAL_TRANSPORT_BUILTIN   0x626c746eu     // 'bltn' kAudioDeviceTransportTypeBuiltIn
#define AUD_HAL_VOLUME_RANGE_DB     48u             // 48 dB linear-dB CoreAudio scale (16 steps x 3 dB)
#define AUD_HAL_VOLUME_MIN_DB_TENTH (-480)          // -48.0 dB in tenths of dB
#define AUD_HAL_VOLUME_MAX_DB_TENTH 0               // 0.0 dB relative to safe hardware cap
#define AUD_SILENCE_SAMPLE_THRESH   8               // |sample| <= 8 (16-bit PCM) treated as silence
#define AUD_SILENCE_MUTE_FRAMES     (AUD_DEFAULT_RATE_HZ / 2u) // 500 ms continuous silence before auto-mute guard

// Amplifier attenuation policy in 0.125 dB (eighth-dB) steps; shared by Tb371fcAudio.cpp and Tb371fcSound.cpp.
#define AUD_VOL_SAFE_CAP_STEPS      96u             // -12.0 dB safe default ceiling
#define AUD_VOL_MUTE_STEPS          720u            // -90.0 dB = muted
#define AUD_TFA_VOL_STEP_EIGHTHS    4u              // 0.5 dB per VOL code step

struct aud_pcm_guard_state {
    uint64_t total_frames;
    uint64_t sound_frames;
    uint64_t silent_streak_frames;
    uint32_t peak_abs;          // 0..32768 peak sample magnitude in current burst
    uint8_t  auto_muted;        // 1 when speaker protection guard muted idle silence
};

static inline void aud_pcm_guard_init(struct aud_pcm_guard_state *g) {
    if (!g) return;
    g->total_frames         = 0ULL;
    g->sound_frames         = 0ULL;
    g->silent_streak_frames = 0ULL;
    g->peak_abs             = 0u;
    g->auto_muted           = 1u;
}

// Inspect a 16-bit PCM buffer for non-silent audio, tracking peak magnitude and idle-silence auto-mute.
// Returns 1 if active sound was detected (amps should be unmuted), 0 if silent (auto_muted set after 500 ms).
static inline int aud_pcm_guard_observe(struct aud_pcm_guard_state *g, const int16_t *samples,
                                        size_t frames, unsigned channels) {
    if (!g || !samples || frames == 0u || channels == 0u) return 0;
    size_t count = frames * (size_t)channels;
    uint32_t local_peak = 0u;
    for (size_t i = 0; i < count; ++i) {
        int32_t s = (int32_t)samples[i];
        uint32_t mag = (s < 0) ? (uint32_t)(-s) : (uint32_t)s;
        if (mag > local_peak) local_peak = mag;
    }
    g->total_frames += (uint64_t)frames;
    if (local_peak > g->peak_abs) g->peak_abs = local_peak;
    if (local_peak > AUD_SILENCE_SAMPLE_THRESH) {
        g->sound_frames += (uint64_t)frames;
        g->silent_streak_frames = 0ULL;
        g->auto_muted = 0u;
        return 1;
    }
    g->silent_streak_frames += (uint64_t)frames;
    if (g->silent_streak_frames >= AUD_SILENCE_MUTE_FRAMES) {
        g->auto_muted = 1u;
    }
    return 0;
}

static inline uint32_t aud_tlmm_tile(unsigned gpio) {
    // Verified against Linux mainline pinctrl-sm8250.c PINGROUP tiles.
    switch (gpio) {
    case 32u: case 44u: case 45u: case 62u: case 129u:
        return AUD_TILE_SOUTH;                  // WCD9380 reset, i2c15 (qup15), ...
    case 133u: case 134u: case 135u: case 137u: case 138u: case 139u: case 140u: case 141u: case 144u:
        return AUD_TILE_WEST;                   // TDM lines
    default:
        return AUD_TILE_NORTH;                  // 4..7, 67, 78, 92, 115..120
    }
}

static inline uint32_t aud_tlmm_ctl(unsigned gpio) {
    return aud_tlmm_tile(gpio) + (uint32_t)gpio * AUD_GPIO_STRIDE;
}

static inline uint32_t aud_tlmm_io(unsigned gpio) {
    return aud_tlmm_ctl(gpio) + 4u;
}

static inline uint32_t aud_pin_cfg(unsigned func, unsigned drive_code, unsigned pull, unsigned oe) {
    return (pull & 3u) | ((func & 15u) << 2) | ((drive_code & 7u) << 6) | ((oe ? 1u : 0u) << 9);
}

// ---- TFA9894 0x51[15:8] VOL field: 0x00 = 0 dB, 0.5 dB per step, 0xFF = muted (tfa98xx.c). ----
// Convert attenuation in 0.125 dB steps (0 = 0 dB, 96 = -12 dB, 720 = -90 dB) to a VOL code.
static inline uint8_t tfa9894_vol_code(uint32_t atten_steps_eighth_db) {
    if (atten_steps_eighth_db >= (uint32_t)AUD_TFA_VOL_MUTE * AUD_TFA_VOL_STEP_EIGHTHS) return AUD_TFA_VOL_MUTE;
    uint32_t code = (atten_steps_eighth_db + (AUD_TFA_VOL_STEP_EIGHTHS / 2u)) / AUD_TFA_VOL_STEP_EIGHTHS;
    return (code >= AUD_TFA_VOL_MUTE) ? AUD_TFA_VOL_MUTE : (uint8_t)code;
}

// Convert a VOL code back to attenuation in 0.125 dB steps.
static inline uint32_t tfa9894_vol_code_to_steps(uint8_t code) {
    return (uint32_t)code * AUD_TFA_VOL_STEP_EIGHTHS;
}

// Map linear user volume percent (0..100, 100 = loudest) to attenuation with a minimum attenuation floor.
static inline uint32_t tfa9894_percent_to_atten_steps(unsigned percent, uint32_t min_atten_steps) {
    if (percent == 0u) return AUD_VOL_MUTE_STEPS;
    if (percent > 100u) percent = 100u;
    if (min_atten_steps >= AUD_VOL_MUTE_STEPS) return AUD_VOL_MUTE_STEPS;
    uint32_t span = AUD_VOL_MUTE_STEPS - min_atten_steps;
    return min_atten_steps + ((100u - percent) * span + 50u) / 100u;
}

// Convert CoreAudio linear-dB volume in tenths of dB ([-480..0], <= -480 = mute) to attenuation steps,
// strictly respecting min_atten_steps (e.g. AUD_VOL_SAFE_CAP_STEPS = -12.0 dB).
static inline uint32_t tfa9894_db_tenths_to_atten_steps(int32_t db_tenths, uint32_t min_atten_steps) {
    if (db_tenths <= AUD_HAL_VOLUME_MIN_DB_TENTH) return AUD_VOL_MUTE_STEPS;
    if (db_tenths > AUD_HAL_VOLUME_MAX_DB_TENTH) db_tenths = AUD_HAL_VOLUME_MAX_DB_TENTH;
    // Each dB = 8 eighth-dB steps -> (-db_tenths * 8 + 5) / 10
    uint32_t rel_steps = ((uint32_t)(-db_tenths) * 8u + 5u) / 10u;
    uint32_t total = min_atten_steps + rel_steps;
    return total > AUD_VOL_MUTE_STEPS ? AUD_VOL_MUTE_STEPS : total;
}

// Convert CoreAudio milli-scalar (0..1000; 0 = silence, 1000 = 0 dB) to tenths of dB over the 48 dB curve.
static inline int32_t aud_hal_milli_scalar_to_db_tenths(uint32_t milli_scalar) {
    if (milli_scalar == 0u) return AUD_HAL_VOLUME_MIN_DB_TENTH;
    if (milli_scalar >= 1000u) return AUD_HAL_VOLUME_MAX_DB_TENTH;
    int32_t drop = (int32_t)(((1000u - milli_scalar) * (AUD_HAL_VOLUME_RANGE_DB * 10u) + 500u) / 1000u);
    return -drop;
}

static inline uint32_t aud_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint16_t aud_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

#endif
