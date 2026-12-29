// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure C11 master boot-arg stage resolver (`tb371fc-extra=<0|1|2>`) for Xiaomi Pad 6 (tb371fc) opt-in drivers.
//
// Motivation:
//   DarwinBoot enforces a 1000-byte kernel command line budget (`board.toml` macOS 27.3 is 970 B + 13 B
//   `data-reset=1` = 983 B). Adding 7 separate `tb371fc-<driver>=<stage>` flags would exceed 1000 bytes.
//   A single compact `tb371fc-extra=<0|1|2>` flag (13 bytes) activates all 6 opt-in drivers cleanly while
//   preserving strict per-driver override precedence:
//     - Explicit `tb371fc-<driver>=<N>` ALWAYS wins (including `=0` to disable one driver individually).
//     - `tb371fc-extra=0` (or omitted): all opt-in drivers stay disabled (stage 0) unless explicitly enabled.
//     - `tb371fc-extra=1` (safe bring-up default for macOS 27.3):
//         * Tb371fcSensors     -> stage 3 (Hall lid GPIOs 110/121 + debounced thread + IOService)
//         * Tb371fcSleep       -> stage 2 (PSCI 1.0 probe + rpmh-stats + WFI standby + IOService; no deep cluster collapse)
//         * Tb371fcFastCharge  -> stage 3 (i2c16 0x66 probe + protection thresholds + continuous ADC, CHG_EN=0 safe)
//         * Tb371fcPenCharger  -> stage 4 (i2c8 RX1665 + Tb371fcPenCharger IOService + WGP stylus HID bridge)
//         * Tb371fcDisplayPort -> stage 0 (disabled by default; Tb371fcDisplayPort.cpp calls preModLoad only at stage>=4; tb371fc-dp=<1..4> opt-in)
//         * Tb371fcVenus       -> stage 1 (prerequisite-gated read-only GCC/videocc/Iris2 snapshot)
//         * Tb371fcCamera      -> stage 0 (disabled by default under tb371fc-extra=1; tb371fc-camera=<1..4> opt-in)
//     - `tb371fc-extra=2` (full active bring-up, opt-in): promotes all drivers to their maximum active stage.
#ifndef TB371FC_EXTRA_DRIVERS_POLICY_H
#define TB371FC_EXTRA_DRIVERS_POLICY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum tb371fc_extra_driver {
    TB371FC_EXTRA_SENSORS = 0,
    TB371FC_EXTRA_SLEEP = 1,
    TB371FC_EXTRA_FASTCHARGE = 2,
    TB371FC_EXTRA_PEN = 3,
    TB371FC_EXTRA_DISPLAYPORT = 4,
    TB371FC_EXTRA_VENUS = 5,
    TB371FC_EXTRA_CAMERA = 6,
    TB371FC_EXTRA_COUNT = 7,
};

static inline uint32_t tb371fc_extra_max_stage(enum tb371fc_extra_driver drv) {
    switch (drv) {
        case TB371FC_EXTRA_SENSORS:     return 3u;
        case TB371FC_EXTRA_SLEEP:       return 3u;
        case TB371FC_EXTRA_FASTCHARGE:  return 4u;
        case TB371FC_EXTRA_PEN:         return 4u;
        case TB371FC_EXTRA_DISPLAYPORT: return 4u;
        case TB371FC_EXTRA_VENUS:       return 4u;
        case TB371FC_EXTRA_CAMERA:      return 4u;
        default:                     return 0u;
    }
}

static inline uint32_t tb371fc_extra_safe_stage(enum tb371fc_extra_driver drv) {
    switch (drv) {
        case TB371FC_EXTRA_SENSORS:     return 3u;  // Hall lid GPIOs + debounced thread + IOService
        case TB371FC_EXTRA_SLEEP:       return 2u;  // PSCI 1.0 + rpmh-stats + WFI standby (stage 3 opt-in)
        case TB371FC_EXTRA_FASTCHARGE:  return 3u;  // i2c16 0x66 + thresholds + ADC, CHG_EN=0 (stage 4 opt-in)
        case TB371FC_EXTRA_PEN:         return 4u;  // RX1665 + WGP stylus HID + Hall dock supervisor
        case TB371FC_EXTRA_DISPLAYPORT: return 0u;  // Disabled by default under tb371fc-extra=1 (tb371fc-dp=<1..4> opt-in)
        case TB371FC_EXTRA_VENUS:       return 1u;  // Read-only GCC/videocc/Iris2 snapshot (stage 3/4 opt-in)
        case TB371FC_EXTRA_CAMERA:      return 0u;  // Disabled by default under tb371fc-extra=1 (tb371fc-camera=<1..4> opt-in)
        default:                     return 0u;
    }
}

// Resolve effective stage for an opt-in driver:
//   - If `has_explicit != 0`, uses `explicit_stage` (clamped to [0, max_stage]).
//   - Otherwise, uses `extra_level`: 0 -> 0 (off), 1 -> safe_stage, >=2 -> max_stage.
static inline uint32_t tb371fc_extra_resolve_stage(enum tb371fc_extra_driver drv,
                                                int has_explicit,
                                                uint32_t explicit_stage,
                                                uint32_t extra_level) {
    const uint32_t max_s = tb371fc_extra_max_stage(drv);
    if (max_s == 0u) return 0u;
    uint32_t stage = 0u;
    if (has_explicit) {
        stage = explicit_stage;
    } else if (extra_level == 1u) {
        stage = tb371fc_extra_safe_stage(drv);
    } else if (extra_level >= 2u) {
        stage = max_s;
    }
    if (stage > max_s) stage = max_s;
    return stage;
}

#ifdef __cplusplus
}
#endif

#endif  // TB371FC_EXTRA_DRIVERS_POLICY_H
