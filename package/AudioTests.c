// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host unit tests for AudioBoard.h (Lenovo TB371FC: quad NXP TFA9894 on i2c15 + primary TDM on MI2S0 + LPASS/ADSP/WCD9380).
// Build & run: cc -std=c11 -Wall -Wextra -Werror package/AudioTests.c -o /tmp/audio_tests && /tmp/audio_tests
#include "AprWindow.h"
#include "AudioBoard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

int main(void) {
    // 1. QUPV3_2 / i2c15 physical base and IRQ (sm8250.dtsi: i2c15 = i2c@884000 under geniqup@8c0000, GIC_SPI 583).
    CHECK(AUD_QUP2_WRAPPER_BASE == 0x008c0000ULL && AUD_QUP2_SMMU_SID == 0x63u);
    CHECK(AUD_I2C15_BASE == 0x00884000ULL && AUD_I2C15_GIC_SPI == 583u && AUD_I2C15_INTID == 615u);
    // GCC wrapper 2 votes (gcc-sm8250.c: enable_reg 0x52010, bits 0 core, 1 s_ahb, 2 m_ahb, 3 core_2x, 5 s1) and halts.
    CHECK(AUD_GCC_VOTE_WRAP2 == 0x52010u);
    CHECK(AUD_VOTE_WRAP2_ALL == ((1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 5)));
    CHECK(AUD_HALT_WRAP2_M_AHB == 0x1e004u && AUD_HALT_WRAP2_S_AHB == 0x1e008u);
    CHECK(AUD_HALT_WRAP2_S1 == 0x1e13cu && AUD_S1_WRAP2_RCG == 0x1e140u);
    CHECK(AUD_HALT_WRAP2_CORE == 0x23270u && AUD_HALT_WRAP2_CORE_2X == 0x23278u);
    CHECK(AUD_RCG_SRC_TCXO == 0u && AUD_RCG_DIV_1 == 1u);

    // 2. LPASS / ADSP / SoundWire / IPCC blocks (sm8250.dtsi & board DTS).
    CHECK(AUD_ADSP_BASE == 0x17300000ULL && AUD_ADSP_MEM_BASE == 0x8bb00000ULL && AUD_ADSP_MEM_SIZE == 0x02500000ULL);
    CHECK(AUD_IPCC_BASE == 0x00408000ULL && AUD_IPCC_GIC_SPI == 229u);
    CHECK(AUD_RXMACRO_BASE == 0x03200000ULL && AUD_SWR1_BASE == 0x03210000ULL && AUD_SWR1_GIC_SPI == 298u);
    CHECK(AUD_TXMACRO_BASE == 0x03220000ULL && AUD_SWR2_BASE == 0x03230000ULL && AUD_SWR2_GIC_SPI == 297u);
    CHECK(AUD_VAMACRO_BASE == 0x03370000ULL && AUD_LPASS_TLMM_BASE == 0x033c0000ULL);

    // 3. Quad TFA9894 amp descriptor table (&i2c15 amplifier@34..37 in the board DTS).
    CHECK(AUD_AMP_COUNT == 4u);
    CHECK(kTb371fcAmps[0].i2c_addr == 0x34u && kTb371fcAmps[0].reset_gpio == 115u);  // pri_l
    CHECK(kTb371fcAmps[1].i2c_addr == 0x35u && kTb371fcAmps[1].reset_gpio == 117u);  // pri_r
    CHECK(kTb371fcAmps[2].i2c_addr == 0x36u && kTb371fcAmps[2].reset_gpio == 118u);  // sec_l
    CHECK(kTb371fcAmps[3].i2c_addr == 0x37u && kTb371fcAmps[3].reset_gpio == 116u);  // sec_r
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) CHECK(kTb371fcAmps[i].index == i && kTb371fcAmps[i].label != NULL);

    // 4. TLMM tile addresses (pinctrl-sm8250.c): i2c15 GPIO 44/45 SOUTH, primary TDM GPIO 138..141 WEST, resets NORTH.
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_I2C15_SDA) == 0x0f52c000ULL);  // GPIO 44 SOUTH
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_I2C15_SCL) == 0x0f52d000ULL);  // GPIO 45 SOUTH
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_TDM_SCK)    == 0x0f18a000ULL);  // GPIO 138 WEST mi2s0_sck
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_TDM_DIN)    == 0x0f18b000ULL);  // GPIO 139 WEST mi2s0_data0
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_TDM_DOUT)   == 0x0f18c000ULL);  // GPIO 140 WEST mi2s0_data1
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_TDM_WS)     == 0x0f18d000ULL);  // GPIO 141 WEST mi2s0_ws
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(115u)                == 0x0f973000ULL);  // pri_l reset NORTH
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(116u)                == 0x0f974000ULL);  // sec_r reset NORTH
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(117u)                == 0x0f975000ULL);  // pri_r reset NORTH
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(118u)                == 0x0f976000ULL);  // sec_l reset NORTH
    CHECK(AUD_TLMM_BASE + aud_tlmm_ctl(AUD_GPIO_WCD9380_RST) == 0x0f520000ULL); // WCD9380 reset SOUTH
    CHECK(aud_pin_cfg(AUD_FUNC_QUP15, AUD_DRIVE_2MA, 0u, 0u) == (1u << 2));
    CHECK(aud_pin_cfg(AUD_FUNC_MI2S0, AUD_DRIVE_8MA, 0u, 0u) == ((1u << 2) | (3u << 6)));

    // 5. Primary TDM routing identifiers and line format (board DTS sound / q6afedai dai@18).
    CHECK(AUD_DAI_PRI_TDM_RX_0 == 24u);
    CHECK(AUD_AFE_PORT_PRI_TDM_RX == 0x9000u);
    CHECK(AUD_AFE_CLK_PRI_TDM_IBIT == 0x200u);
    CHECK(AUD_TDM_SYNC_MODE == 1u && AUD_TDM_SYNC_SRC == 1u && AUD_TDM_DATA_OUT == 0u);
    CHECK(AUD_TDM_INVERT_SYNC == 1u && AUD_TDM_DATA_DELAY == 1u && AUD_TDM_DATA_ALIGN == 0u);

    // 6. TFA9894 0x51[15:8] VOL math: 0x00 = 0 dB, 0.5 dB per step, 0xFF = mute.
    CHECK(AUD_TFA_VOL_MUTE == 0xFFu && AUD_TFA_VOL_STEP_EIGHTHS == 4u);
    CHECK(tfa9894_vol_code(0u) == 0x00u);
    CHECK(tfa9894_vol_code(4u) == 0x01u);          // -0.5 dB
    CHECK(tfa9894_vol_code(48u) == 12u);           // -6.0 dB
    CHECK(tfa9894_vol_code(96u) == 24u);           // -12.0 dB safe cap
    CHECK(tfa9894_vol_code(720u) == 180u);         // -90.0 dB
    CHECK(tfa9894_vol_code(1020u) == 0xFFu);       // saturates at the mute code
    CHECK(tfa9894_vol_code(0xFFFFFFFFu) == 0xFFu);
    CHECK(tfa9894_vol_code_to_steps(0x00u) == 0u);
    CHECK(tfa9894_vol_code_to_steps(24u) == 96u);
    CHECK(tfa9894_vol_code_to_steps(0xFFu) == 1020u);

    CHECK(tfa9894_percent_to_atten_steps(0u, AUD_VOL_SAFE_CAP_STEPS) == AUD_VOL_MUTE_STEPS);
    CHECK(tfa9894_percent_to_atten_steps(100u, AUD_VOL_SAFE_CAP_STEPS) == AUD_VOL_SAFE_CAP_STEPS);
    CHECK(tfa9894_percent_to_atten_steps(50u, AUD_VOL_SAFE_CAP_STEPS) == 96u + 312u);
    CHECK(tfa9894_percent_to_atten_steps(100u, AUD_VOL_MUTE_STEPS) == AUD_VOL_MUTE_STEPS);
    CHECK(tfa9894_vol_code(tfa9894_percent_to_atten_steps(100u, AUD_VOL_SAFE_CAP_STEPS)) == 24u);
    CHECK(tfa9894_vol_code(tfa9894_percent_to_atten_steps(50u, AUD_VOL_SAFE_CAP_STEPS)) == 102u);

    CHECK(tfa9894_db_tenths_to_atten_steps(AUD_HAL_VOLUME_MIN_DB_TENTH, AUD_VOL_SAFE_CAP_STEPS) == AUD_VOL_MUTE_STEPS);
    CHECK(tfa9894_db_tenths_to_atten_steps(0, AUD_VOL_SAFE_CAP_STEPS) == AUD_VOL_SAFE_CAP_STEPS);
    CHECK(tfa9894_db_tenths_to_atten_steps(-60, AUD_VOL_SAFE_CAP_STEPS) == AUD_VOL_SAFE_CAP_STEPS + 48u);
    CHECK(tfa9894_db_tenths_to_atten_steps(-120, AUD_VOL_SAFE_CAP_STEPS) == AUD_VOL_SAFE_CAP_STEPS + 96u);
    CHECK(tfa9894_vol_code(tfa9894_db_tenths_to_atten_steps(0, AUD_VOL_SAFE_CAP_STEPS)) == 24u);
    CHECK(tfa9894_vol_code(tfa9894_db_tenths_to_atten_steps(-60, AUD_VOL_SAFE_CAP_STEPS)) == 36u);

    // 7. Verify HakiOS-informed CoreAudio 48 dB linear-dB volume curve and PCM silence/peak speaker guard.
    CHECK(AUD_HAL_TRANSPORT_BUILTIN == 0x626c746eu && AUD_HAL_TIMESTAMP_PERIOD == 16384u);
    CHECK(aud_hal_milli_scalar_to_db_tenths(0u) == AUD_HAL_VOLUME_MIN_DB_TENTH);
    CHECK(aud_hal_milli_scalar_to_db_tenths(500u) == -240);
    CHECK(aud_hal_milli_scalar_to_db_tenths(1000u) == 0);
    CHECK(aud_hal_milli_scalar_to_db_tenths(1500u) == 0);

    struct aud_pcm_guard_state guard;
    aud_pcm_guard_init(&guard);
    CHECK(guard.auto_muted == 1u && guard.peak_abs == 0u);
    int16_t loud_pcm[8] = { 0, 4, -8, 1200, -32768, 500, 0, 0 };
    CHECK(aud_pcm_guard_observe(&guard, loud_pcm, 4u, 2u) == 1);
    CHECK(guard.auto_muted == 0u && guard.peak_abs == 32768u && guard.sound_frames == 4u);
    int16_t quiet_pcm[16] = { 0, 1, -2, 8, -8, 0, 3, -4, 0, 0, 5, -5, 1, -1, 0, 0 };
    for (unsigned i = 0; i < (AUD_SILENCE_MUTE_FRAMES / 8u); ++i) {
        CHECK(aud_pcm_guard_observe(&guard, quiet_pcm, 8u, 2u) == 0);
    }
    CHECK(guard.auto_muted == 1u && guard.silent_streak_frames >= AUD_SILENCE_MUTE_FRAMES);

    {   // 8. The DSP's window: only the buffer is mapped, and packet headers of both lengths are found.
        static uint64_t t[APR_WINDOW_TABLES / 8u];
        const uint64_t tpa = 0x1a0000000ull, bpa = 0x234560000ull;
        CHECK(apr_window_fill(t, tpa, bpa, 256u * 1024u) == 0);
        CHECK(t[1] == (tpa + 0x1003u) && t[512] == (tpa + 0x2003u));
        unsigned used = 0;
        for (unsigned i = 0; i < APR_WINDOW_TABLES / 8u; ++i) used += t[i] != 0;
        CHECK(used == 2u + 64u && (t[1024 + 63] & 0xffffff000ull) == bpa + 63u * 4096u && !t[1024 + 64]);
        CHECK((t[1024] & 0xfffu) == 0x647u);
        CHECK(apr_window_fill(t, tpa, bpa + 512u, 4096u) && apr_window_fill(t, tpa, bpa, 4u << 20));
        const uint8_t ours[20] = {0x50, 2}, dsp[52] = {0x80, 2};
        CHECK(apr_header_bytes(ours, 20) == 20u && apr_header_bytes(dsp, 52) == 32u && !apr_header_bytes(dsp, 20));
    }

    puts("PASS: tb371fc audio board (i2c15 QUPV3_2 quad TFA9894, primary TDM MI2S0, LPASS/ADSP, VOL math, 48dB HAL & silence guard)");
    return 0;
}
