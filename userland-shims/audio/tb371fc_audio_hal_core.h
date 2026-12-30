// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure-C11 CoreAudio AudioServerPlugIn HAL object model & DSP helpers for Lenovo Pad Pro 12.7 (TB371FC).
//
// Wires Darwin 26/27 CoreAudio / VirtualAudio.plugin HAL routes directly to tb371fc's kernel drivers:
//   - "Speaker" -> Tb371fcAudioDevice (quad TFA9894 smart amps on i2c15, safe-capped volume + mute)
//   - "Hawking" -> silent 1-channel companion input required by Darwin VirtualAudio speaker routing
//   - "Codec"   -> Tb371fcWcd9380 (quad AMIC1..4 capture, 'MCCs' MaxInputChannelCount = 4,
//                  data sources 'imic'/'smic'/'fmic'/'lmic' mapped to WCD9380 MICBIAS1..4 @ 2750 mV)
//
// Attribution:
//   Darwin 26/27 CoreAudio AudioServerPlugIn COM layout, VirtualAudio UIDs ("Speaker"/"Hawking"/"Codec"),
//   'MCCs' 4-mic custom property, and 48 dB NaN-safe volume curve informed by oosexgang/hakios-xnu-kernel
//   (components/audio/audio_plugin.c, APSL-2.0; see userland-shims/README.md).
//   Clean-room BSD-2-Clause-Patent implementation targeting TB371FC's TFA9894 + WCD9380 IOKit services.
#ifndef TB371FC_USERLAND_AUDIO_HAL_CORE_H
#define TB371FC_USERLAND_AUDIO_HAL_CORE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// Kernel IOKit service & property keys (matching package/Tb371fcAudio.cpp & package/Tb371fcWcd9380.cpp).
#define TB371FC_AUD_IOKIT_DEVICE        "Tb371fcAudioDevice"
#define TB371FC_AUD_IOKIT_CODEC         "Tb371fcWcd9380"
#define TB371FC_AUD_PROP_VOL_PCT        "volume-percent"
#define TB371FC_AUD_PROP_VOL_DB_TENTHS  "volume-db-tenths"
#define TB371FC_AUD_PROP_MUTE           "mute"
#define TB371FC_WCD_PROP_MICBIAS_MASK   "micbias-mask"
#define TB371FC_WCD_PROP_CAPTURE_ACTIVE "capture-active"
#define TB371FC_WCD_PROP_USBC_MODE      "usbc-audio-mode"

// CoreAudio AudioServerPlugIn object IDs.
enum tb371fc_hal_object_id {
    TB371FC_HAL_OBJ_PLUGIN         = 1u,
    TB371FC_HAL_OBJ_SPEAKER        = 2u,
    TB371FC_HAL_OBJ_SPEAKER_OUT    = 3u,
    TB371FC_HAL_OBJ_SPEAKER_IN     = 4u,
    TB371FC_HAL_OBJ_SPEAKER_VOL    = 5u,
    TB371FC_HAL_OBJ_HAWKING        = 6u,
    TB371FC_HAL_OBJ_HAWKING_IN     = 7u,
    TB371FC_HAL_OBJ_CODEC          = 8u,
    TB371FC_HAL_OBJ_CODEC_IN       = 9u,
    TB371FC_HAL_OBJ_CODEC_SRC      = 10u,
    TB371FC_HAL_OBJ_LAST           = TB371FC_HAL_OBJ_CODEC_SRC,
};

// Standard CoreAudio FourCCs.
#define TB371FC_HAL_SAMPLE_RATE_HZ      48000u
#define TB371FC_HAL_TIMESTAMP_PERIOD    16384u
#define TB371FC_HAL_SPEAKER_OUT_CH      2u
#define TB371FC_HAL_CODEC_IN_CH         4u
#define TB371FC_HAL_VOL_RANGE_DB        48.0f
#define TB371FC_HAL_VOL_MIN_DB          (-48.0f)
#define TB371FC_HAL_VOL_MAX_DB          0.0f
#define TB371FC_HAL_TRANSPORT_BUILTIN   0x626C746Eu // 'bltn'
#define TB371FC_HAL_CUSTOM_MCCS         0x4D434373u // 'MCCs'
#define TB371FC_HAL_MIC_IMIC            0x696D6963u // 'imic'
#define TB371FC_HAL_MIC_SMIC            0x736D6963u // 'smic'
#define TB371FC_HAL_MIC_FMIC            0x666D6963u // 'fmic'
#define TB371FC_HAL_MIC_LMIC            0x6C6D6963u // 'lmic'

struct tb371fc_hal_device_desc {
    uint32_t    object_id;
    const char *uid;
    uint32_t    out_stream_id;
    uint32_t    in_stream_id;
    uint32_t    control_id;
    uint32_t    out_channels;
    uint32_t    in_channels;
};

static const struct tb371fc_hal_device_desc kTb371fcHalDevices[3] = {
    { TB371FC_HAL_OBJ_SPEAKER, "Speaker", TB371FC_HAL_OBJ_SPEAKER_OUT, TB371FC_HAL_OBJ_SPEAKER_IN,
      TB371FC_HAL_OBJ_SPEAKER_VOL, TB371FC_HAL_SPEAKER_OUT_CH, 2u },
    { TB371FC_HAL_OBJ_HAWKING, "Hawking", 0u, TB371FC_HAL_OBJ_HAWKING_IN,
      0u, 0u, 1u },
    { TB371FC_HAL_OBJ_CODEC,   "Codec",   0u, TB371FC_HAL_OBJ_CODEC_IN,
      TB371FC_HAL_OBJ_CODEC_SRC,   0u, TB371FC_HAL_CODEC_IN_CH },
};

static const uint32_t kTb371fcHalMicSources[4] = {
    TB371FC_HAL_MIC_IMIC, TB371FC_HAL_MIC_SMIC, TB371FC_HAL_MIC_FMIC, TB371FC_HAL_MIC_LMIC,
};

// Look up HAL device descriptor by object ID (returns NULL if not a device).
static inline const struct tb371fc_hal_device_desc *tb371fc_hal_find_device_by_id(uint32_t obj_id) {
    for (size_t i = 0; i < 3u; ++i) {
        if (kTb371fcHalDevices[i].object_id == obj_id) return &kTb371fcHalDevices[i];
    }
    return NULL;
}

// Translate Darwin VirtualAudio UID ("Speaker", "Hawking", "Codec") to HAL object ID (0 if unknown).
static inline uint32_t tb371fc_hal_translate_uid(const char *uid) {
    if (!uid) return 0u;
    for (size_t i = 0; i < 3u; ++i) {
        if (strcmp(kTb371fcHalDevices[i].uid, uid) == 0) return kTb371fcHalDevices[i].object_id;
    }
    return 0u;
}

// NaN-safe conversion: CoreAudio scalar [0.0..1.0] -> dB [-48.0..0.0] (NaN -> -48.0 dB silence!).
static inline float tb371fc_hal_scalar_to_db(float scalar) {
    if (!(scalar == scalar) || scalar <= 0.0f) return TB371FC_HAL_VOL_MIN_DB;
    if (scalar >= 1.0f) return TB371FC_HAL_VOL_MAX_DB;
    return TB371FC_HAL_VOL_MIN_DB + scalar * TB371FC_HAL_VOL_RANGE_DB;
}

// NaN-safe conversion: CoreAudio dB [-48.0..0.0] -> scalar [0.0..1.0].
static inline float tb371fc_hal_db_to_scalar(float db) {
    if (!(db == db) || db <= TB371FC_HAL_VOL_MIN_DB) return 0.0f;
    if (db >= TB371FC_HAL_VOL_MAX_DB) return 1.0f;
    return (db - TB371FC_HAL_VOL_MIN_DB) / TB371FC_HAL_VOL_RANGE_DB;
}

// NaN-safe conversion: CoreAudio scalar [0.0..1.0] -> Tb371fcAudioDevice volume-db-tenths [-480..0].
static inline int32_t tb371fc_hal_scalar_to_db_tenths(float scalar) {
    float db = tb371fc_hal_scalar_to_db(scalar);
    float scaled = db * 10.0f;
    return (scaled <= -480.0f) ? -480 : (scaled >= 0.0f ? 0 : (int32_t)(scaled - 0.5f));
}

// NaN-safe conversion: CoreAudio scalar [0.0..1.0] -> Tb371fcAudioDevice volume-percent [0..100].
static inline uint32_t tb371fc_hal_scalar_to_percent(float scalar) {
    if (!(scalar == scalar) || scalar <= 0.0f) return 0u;
    if (scalar >= 1.0f) return 100u;
    return (uint32_t)(scalar * 100.0f + 0.5f);
}

// Convert selected Darwin 'Codec' microphone FourCC array into WCD9380 MICBIAS1..4 bitmask.
static inline uint32_t tb371fc_hal_mics_to_wcd_mask(const uint32_t *sources, size_t count) {
    if (!sources || count == 0u) return 0u;
    if (count > 4u) count = 4u;
    uint32_t mask = 0u;
    for (size_t i = 0; i < count; ++i) {
        if (sources[i] == TB371FC_HAL_MIC_IMIC) mask |= (1u << 0);
        else if (sources[i] == TB371FC_HAL_MIC_SMIC) mask |= (1u << 1);
        else if (sources[i] == TB371FC_HAL_MIC_FMIC) mask |= (1u << 2);
        else if (sources[i] == TB371FC_HAL_MIC_LMIC) mask |= (1u << 3);
    }
    return mask;
}

// Compute CoreAudio GetZeroTimeStamp cycle values from monotonic host clock ticks.
// Returns 0 on success, -1 on invalid inputs (ticks_per_frame <= 0).
static inline int tb371fc_hal_compute_zero_timestamp(uint64_t now_ticks, uint64_t anchor_ticks,
                                                  double ticks_per_frame, uint32_t period_frames,
                                                  double *out_sample_time, uint64_t *out_host_time) {
    if (ticks_per_frame <= 0.0 || period_frames == 0u || !out_sample_time || !out_host_time) return -1;
    if (now_ticks <= anchor_ticks) {
        *out_sample_time = 0.0;
        *out_host_time   = anchor_ticks;
        return 0;
    }
    double period_ticks = ticks_per_frame * (double)period_frames;
    uint64_t elapsed = now_ticks - anchor_ticks;
    uint64_t cycles = (uint64_t)((double)elapsed / period_ticks);
    *out_sample_time = (double)(cycles * (uint64_t)period_frames);
    *out_host_time   = anchor_ticks + (uint64_t)((double)cycles * period_ticks);
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif // TB371FC_USERLAND_AUDIO_HAL_CORE_H
