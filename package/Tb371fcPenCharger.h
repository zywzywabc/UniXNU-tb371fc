// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public kernel interface for Xiaomi Pad 6 (tb371fc, SM8250) Smart Pen Wireless Charger (nuvolta,rx1665 on i2c8 @ 0x41)
// and NT36532 WGP Stylus HID bridge.
// Boot argument: `tb371fc-pen=<stage>` (1..4):
//   1  read-only GCC/TLMM/Hall3/Hall4/WPC snapshot
//   2  GCC wrap1/s0 clocks + TLMM pinmux + GENI I2C init on i2c8@a80000
//   3  probe nuvolta,rx1665@41 FW status (0x0063 <- 0x02, read 7B at 0x0028)
//   4  active magnetic dock reverse-TX charging supervisor + Tb371fcStylusHid IOHIDDevice for NT36532 stylus frames
#ifndef TB371FC_PEN_CHARGER_H
#define TB371FC_PEN_CHARGER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Diagnostic telemetry rows for BootRamoops.c / kernel log.
extern char native_pen_rows[4][120];
extern volatile uint32_t native_pen_stage_req;
extern volatile uint32_t native_pen_stage_done;
extern volatile int native_pen_error;
extern volatile uint32_t native_pen_attached;
extern volatile uint32_t native_pen_charging;
extern volatile uint32_t native_pen_soc;
extern volatile uint32_t native_stylus_reports;

// Entry point invoked from board late boot when `tb371fc-pen=<1..4>` is present.
void tb371fc_pen_charger_probe(void);

// Minimal 1-line hook for TouchProbe.cpp (called with the 108-byte `data` buffer from nvt_read_points).
// Parses data[65..78] (NT36532 WGP pen report) and dispatches a normalized HID Stylus report when active.
// Safe no-op if tb371fc-pen < 4 or no pen packet is present.
void tb371fc_pen_handle_touch_frame(const uint8_t *touch_data, size_t len, uint32_t abs_x_max, uint32_t abs_y_max);

// Shared TLMM summary IRQ (INTID 240) fan-out hook invoked by TouchProbe when sharing the interrupt line.
// Returns 1 if PEN_GPIO_RX_IRQ (GPIO 113 NORTH) was latched and cleared, 0 otherwise.
int tb371fc_pen_on_tlmm_irq(void);

#ifdef __cplusplus
}
#endif
#endif // TB371FC_PEN_CHARGER_H
