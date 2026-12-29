// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef TB371FC_RTC_POWER_H
#define TB371FC_RTC_POWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern char native_rtcpower_row[160];
extern volatile uint32_t native_rtcpower_epoch;
extern volatile int native_rtcpower_error;

void tb371fc_rtcpower_probe(void);
int tb371fc_rtc_read_epoch(uint32_t *out_sec);

#ifdef __cplusplus
}
#endif

#endif  // TB371FC_RTC_POWER_H
