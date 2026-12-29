// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public kernel entry point and ramoops/diagnostic exports for Xiaomi Pad 6 (tb371fc, SM8250) USB Host driver.
// Started from LegacyDisplayProbe.cpp's late probe; controlled by boot argument `tb371fc-usb=<stage>` (0 = off,
// 1 = read-only snapshot, 2 = clocks/GDSC/SMMU, 3 = QUSB2+QMP PHYs, 4 = DWC3 Host + xHCI verify, 5 = publish
// IOPlatformDevice / AppleUSBXHCI nub for macOS IOUSBHostFamily).
#ifndef TB371FC_USB_HOST_H
#define TB371FC_USB_HOST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Kernel entry point (idempotent; checks PE_parse_boot_argn("tb371fc-usb", ...)).
void tb371fc_usb_host_probe(void);

// Optional callback from NativeBattery/Type-C poller when external VBUS state changes.
void tb371fc_usb_host_notify_vbus(int vbus_present);

// Diagnostic log line and counters consumed by BootRamoops.c (weak_import).
extern char native_usb_row[160];
extern volatile uint32_t native_usb_stats[16];
extern volatile int native_usb_error;
extern volatile uint32_t native_usb_stage_done;

#ifdef __cplusplus
}
#endif

#endif  // TB371FC_USB_HOST_H
