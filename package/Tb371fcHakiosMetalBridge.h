// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public kernel entry point and diagnostic telemetry exports for the opt-in Direct Adreno 650
// Metal kernel user-client bridge (`Tb371fcHakiosMetalBridge`) on Xiaomi Pad 6 (tb371fc, SM8250).
//
// Boot argument gating:
//   tb371fc-metal=turnip   Default: Mesa Turnip / AdrenoMetal remains active; this bridge stays inert.
//   tb371fc-metal=hakios   Opt-in: publishes `HakiosGPU` / `Tb371fcHakiosMetal` IOService & IOUserClient
//                       handling selector 0x7e (IOSurface import), selector 0x7d (userptr import,
//                       plus 0x7b compat alias), selector 0x7f (zero-copy Tb371fcDisplay scanout via
//                       weak-imported `tb371fc_display_present_phys()`), and msm DRM 0x09/0x40..0x4b.
#ifndef TB371FC_HAKIOS_METAL_BRIDGE_H
#define TB371FC_HAKIOS_METAL_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Kernel entry point (idempotent; opt-in behind `tb371fc-metal=hakios`).
void tb371fc_hakios_metal_probe(void);

// Returns 1 when `tb371fc-metal=hakios` is active, 0 when default `tb371fc-metal=turnip` is selected.
int tb371fc_hakios_metal_active(void);

// Diagnostic telemetry consumed by BootRamoops.c (weak_import).
extern char native_hakios_metal_row[160];
extern volatile uint32_t native_hakios_metal_stats[16];
extern volatile int native_hakios_metal_error;

#ifdef __cplusplus
}
#endif

#endif  // TB371FC_HAKIOS_METAL_BRIDGE_H
