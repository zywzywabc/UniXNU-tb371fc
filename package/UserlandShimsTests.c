// SPDX-License-Identifier: BSD-2-Clause-Patent
// Exhaustive pure-C11 host unit tests for tb371fc's Darwin userland shims:
//   - userland-shims/brightness/tb371fc_brightness_core.h (CoreBrightness + BLSHOSDisplayInterface + KTZ8866)
//   - userland-shims/statusbar/tb371fc_statusbar_core.h   (NativeBattery IOPMPowerSource + StatusKitUI layout)
//   - userland-shims/audio/tb371fc_audio_hal_core.h       (CoreAudio VirtualAudio Speaker/Hawking/Codec 'MCCs'=4)
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../userland-shims/brightness/tb371fc_brightness_core.h"
#include "../userland-shims/statusbar/tb371fc_statusbar_core.h"
#include "../userland-shims/audio/tb371fc_audio_hal_core.h"

static void test_brightness_shim_core(void) {
    // 1. ObjC type-encoding offset stripping & BLSHOSDisplayInterface validation (64-bit & 32-bit mode arg).
    char norm[32];
    assert(tb371fc_objc_strip_type_offsets("v40@0:8q16d24@?32", norm, sizeof(norm)) == 1);
    assert(strcmp(norm, "v@:qd@?") == 0);
    assert(tb371fc_objc_strip_type_offsets(NULL, norm, sizeof(norm)) == 0);

    int is32 = -1;
    assert(tb371fc_bl_validate_transition_sigs("v40@0:8q16d24@?32", "v32@0:8q16@24", &is32) == 1 && is32 == 0);
    assert(tb371fc_bl_validate_transition_sigs("v36@0:8i16d20@?28", "v28@0:8i16@20", &is32) == 1 && is32 == 1);
    assert(tb371fc_bl_validate_transition_sigs("v40@0:8q16d24@?32", "v28@0:8i16@20", &is32) == 0); // width mismatch
    assert(tb371fc_bl_validate_transition_sigs("B32@0:8@16@24", "v32@0:8q16@24", &is32) == 0);

    // 2. KTZ8866 11-bit scalar conversion & strict NaN guard (NaN must NEVER blank panel!).
    assert(tb371fc_bl_scalar_to_ktz_raw(0.0) == 0);
    assert(tb371fc_bl_scalar_to_ktz_raw(-0.25) == 0);
    assert(tb371fc_bl_scalar_to_ktz_raw(1.0) == 2047);
    assert(tb371fc_bl_scalar_to_ktz_raw(1.5) == 2047);
    assert(tb371fc_bl_scalar_to_ktz_raw(0.5) == 1024);
    assert(tb371fc_bl_scalar_to_ktz_raw(NAN) == -1);
    assert(tb371fc_bl_scalar_to_percent(NAN) == -1);
    assert(tb371fc_bl_scalar_to_percent(0.75) == 75);
    assert(tb371fc_bl_ktz_raw_to_scalar(0u) == 0.0);
    assert(tb371fc_bl_ktz_raw_to_scalar(2047u) == 1.0);
    assert(tb371fc_bl_ktz_raw_to_scalar(5000u) == 1.0);

    // 3. Darwin BLS mode name classification & ordered transition queue (stale Off never blanks newer On).
    assert(tb371fc_bl_classify_mode_name("Off") == TB371FC_BL_POWER_OFF);
    assert(tb371fc_bl_classify_mode_name("AlwaysOnDim") == TB371FC_BL_POWER_DIM);
    assert(tb371fc_bl_classify_mode_name("ActiveOn") == TB371FC_BL_POWER_ON);
    assert(tb371fc_bl_classify_mode_name("") == TB371FC_BL_POWER_UNKNOWN);
    assert(tb371fc_bl_classify_mode_name(NULL) == TB371FC_BL_POWER_UNKNOWN);

    struct tb371fc_bl_transition_tracker tr;
    tb371fc_bl_tracker_init(&tr);
    int flush_prev = 0, apply_off = 0;
    int64_t prev_mode = -1, done_mode = -1;

    uint64_t s1 = tb371fc_bl_tracker_begin(&tr, 1, TB371FC_BL_POWER_OFF, &flush_prev, &prev_mode);
    assert(s1 == 1ULL && flush_prev == 0);
    // Newer ActiveOn replaces pending Off before Off's ramp timer fires:
    uint64_t s2 = tb371fc_bl_tracker_begin(&tr, 3, TB371FC_BL_POWER_ON, &flush_prev, &prev_mode);
    assert(s2 == 2ULL && flush_prev == 1 && prev_mode == 1);
    // Stale s1 timer fires -> ignored (must NOT turn panel off!).
    assert(tb371fc_bl_tracker_finish(&tr, s1, &apply_off, &done_mode) == 0 && apply_off == 0);
    // Active s2 timer fires -> completes mode 3 without blanking.
    assert(tb371fc_bl_tracker_finish(&tr, s2, &apply_off, &done_mode) == 1 && apply_off == 0 && done_mode == 3);
    // Clean Off transition with no replacement -> apply_off == 1 on completion.
    uint64_t s3 = tb371fc_bl_tracker_begin(&tr, 0, TB371FC_BL_POWER_OFF, &flush_prev, &prev_mode);
    assert(s3 == 3ULL && flush_prev == 0);
    assert(tb371fc_bl_tracker_finish(&tr, s3, &apply_off, &done_mode) == 1 && apply_off == 1 && done_mode == 0);
}

static void test_statusbar_shim_core(void) {
    struct tb371fc_sb_battery_info bat;
    memset(&bat, 0, sizeof(bat));
    bat.battery_installed  = 1u;
    bat.current_capacity   = 87u;
    bat.max_capacity       = 100u;
    bat.voltage_mv         = 4185;
    bat.current_ma         = 1450;
    bat.external_connected = 1u;
    bat.is_charging        = 1u;
    bat.time_remaining_min = 42u;

    assert(tb371fc_sb_battery_pct(&bat) == 87u);
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_CHARGING);
    char summary[64];
    assert(tb371fc_sb_format_summary(&bat, summary, sizeof(summary)) > 0);
    assert(strcmp(summary, "87% CHG 4.18V") == 0);

    // Full / AC-not-charging / Low / Critical / Discharging transitions
    bat.is_charging = 0u;
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_AC_NOT_CHG);
    bat.current_capacity = 100u;
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_FULL);
    bat.external_connected = 0u;
    bat.current_capacity = 18u;
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_LOW);
    bat.current_capacity = 4u;
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_CRITICAL);
    bat.current_capacity = 65u;
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_DISCHARGING);
    bat.battery_installed = 0u;
    assert(tb371fc_sb_classify_battery(&bat) == TB371FC_SB_BATT_UNKNOWN);

    // USB charger family codes
    assert(tb371fc_sb_usb_family_code(1) == TB371FC_IOPS_FAMILY_USB_HOST);
    assert(tb371fc_sb_usb_family_code(2) == TB371FC_IOPS_FAMILY_USB_DCP);
    assert(tb371fc_sb_usb_family_code(5) == TB371FC_IOPS_FAMILY_USB_TYPEC);
    assert(tb371fc_sb_usb_family_code(6) == TB371FC_IOPS_FAMILY_USB_PD);
    assert(tb371fc_sb_usb_family_code(99) == TB371FC_IOPS_FAMILY_USB_UNKNOWN);

    // tb371fc bezel camera default 0 pt shift, NaN/bounds clamp, and superclass depth-once guard
    assert(TB371FC_SB_DEFAULT_LEADING_SHIFT_PT == 0.0);
    assert(tb371fc_sb_clamp_leading_shift(NAN) == 0.0);
    assert(tb371fc_sb_clamp_leading_shift(-10.0) == 0.0);
    assert(tb371fc_sb_clamp_leading_shift(200.0) == TB371FC_SB_MAX_LEADING_SHIFT_PT);
    assert(tb371fc_sb_apply_offset_once(12.0, 24.0, 1) == 12.0); // inner super call untouched
    assert(tb371fc_sb_apply_offset_once(12.0, 24.0, 0) == 36.0); // outermost call shifted once
    assert(TB371FC_SB_PROVIDER_COUNT >= 10u);
}

static void test_audio_hal_shim_core(void) {
    // 1. VirtualAudio device UIDs ("Speaker", "Hawking", "Codec") and 'MCCs' 4-mic layout.
    assert(tb371fc_hal_translate_uid("Speaker") == TB371FC_HAL_OBJ_SPEAKER);
    assert(tb371fc_hal_translate_uid("Hawking") == TB371FC_HAL_OBJ_HAWKING);
    assert(tb371fc_hal_translate_uid("Codec")   == TB371FC_HAL_OBJ_CODEC);
    assert(tb371fc_hal_translate_uid("Unknown") == 0u);
    const struct tb371fc_hal_device_desc *codec = tb371fc_hal_find_device_by_id(TB371FC_HAL_OBJ_CODEC);
    assert(codec != NULL && codec->in_channels == 4u && codec->out_channels == 0u);
    const struct tb371fc_hal_device_desc *spk = tb371fc_hal_find_device_by_id(TB371FC_HAL_OBJ_SPEAKER);
    assert(spk != NULL && spk->out_channels == 2u && spk->control_id == TB371FC_HAL_OBJ_SPEAKER_VOL);

    // 2. 48 dB NaN-safe volume curve
    assert(tb371fc_hal_scalar_to_db(0.0f) == -48.0f);
    assert(tb371fc_hal_scalar_to_db(1.0f) == 0.0f);
    assert(tb371fc_hal_scalar_to_db(0.5f) == -24.0f);
    assert(tb371fc_hal_scalar_to_db(NAN) == -48.0f);
    assert(tb371fc_hal_db_to_scalar(NAN) == 0.0f);
    assert(tb371fc_hal_db_to_scalar(-24.0f) == 0.5f);
    assert(tb371fc_hal_scalar_to_db_tenths(NAN) == -480);
    assert(tb371fc_hal_scalar_to_db_tenths(1.0f) == 0);
    assert(tb371fc_hal_scalar_to_percent(NAN) == 0u);
    assert(tb371fc_hal_scalar_to_percent(0.5f) == 50u);
    assert(tb371fc_hal_scalar_to_percent(1.0f) == 100u);

    // 3. Quad-mic FourCC -> WCD9380 MICBIAS1..4 mask
    assert(tb371fc_hal_mics_to_wcd_mask(kTb371fcHalMicSources, 4u) == 0x0Fu);
    const uint32_t pair[2] = { TB371FC_HAL_MIC_IMIC, TB371FC_HAL_MIC_FMIC };
    assert(tb371fc_hal_mics_to_wcd_mask(pair, 2u) == 0x05u);
    assert(tb371fc_hal_mics_to_wcd_mask(NULL, 4u) == 0u);

    // 4. CoreAudio GetZeroTimeStamp clock math (24 MHz timebase -> 500 ticks/frame @ 48 kHz)
    double sample_time = -1.0;
    uint64_t host_time = 0ULL;
    assert(tb371fc_hal_compute_zero_timestamp(1000ULL, 1000ULL, 500.0, 16384u, &sample_time, &host_time) == 0);
    assert(sample_time == 0.0 && host_time == 1000ULL);
    uint64_t two_periods = 2ULL * 16384ULL * 500ULL;
    assert(tb371fc_hal_compute_zero_timestamp(1000ULL + two_periods + 12345ULL, 1000ULL, 500.0, 16384u,
                                           &sample_time, &host_time) == 0);
    assert(sample_time == 32768.0 && host_time == (1000ULL + two_periods));
    assert(tb371fc_hal_compute_zero_timestamp(1000ULL, 1000ULL, 0.0, 16384u, &sample_time, &host_time) == -1);
}

int main(void) {
    test_brightness_shim_core();
    test_statusbar_shim_core();
    test_audio_hal_shim_core();
    puts("PASS: tb371fc userland shims (brightness KTZ8866/BLS, statusbar NativeBattery/StatusKitUI, audio HAL Speaker/Hawking/Codec MCCs=4)");
    return 0;
}
