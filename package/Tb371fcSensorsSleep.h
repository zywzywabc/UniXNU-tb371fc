// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public interface for tb371fc's Sensors (SLPI/SSC + Hall Lid) and PSCI 1.0 Deep Sleep / Idle driver.
#ifndef TB371FC_SENSORS_SLEEP_H
#define TB371FC_SENSORS_SLEEP_H

#include <stdint.h>
#include "SensorsSleepBoard.h"

#ifdef __cplusplus
extern "C" {
#endif

// Boot-log status rows and telemetry counters (consumed by BootRamoops.c or diagnostics).
extern char tb371fc_sensors_row[128];
extern char tb371fc_sleep_row[128];
extern volatile uint32_t tb371fc_sensors_stage_req;
extern volatile uint32_t tb371fc_sensors_stage_done;
extern volatile uint32_t tb371fc_hall_lid_closed;
extern volatile uint32_t tb371fc_hall_folio_closed;
extern volatile int tb371fc_sensors_error;

extern volatile uint32_t tb371fc_sleep_stage_req;
extern volatile uint32_t tb371fc_sleep_stage_done;
extern volatile uint32_t tb371fc_psci_version;
extern volatile uint32_t tb371fc_psci_features_mask;
extern volatile uint32_t tb371fc_sleep_idle_entries;
extern volatile uint32_t tb371fc_sleep_perf_mode;
extern volatile uint32_t tb371fc_sleep_shallow_picks;
extern volatile uint32_t tb371fc_sleep_cluster_picks;
extern volatile uint32_t tb371fc_sleep_cluster_suppressed;
extern volatile int tb371fc_sleep_error;

// Staged entry points invoked from LegacyDisplayProbe.cpp's late probe:
//   tb371fc-sensors=<0..3>
//   tb371fc-sleep=<0..3>
//   tb371fc-sleep-perf=<0|1> (opt-in low-latency idle governor; also enabled by tb371fc-perf=1 unless overridden)
void tb371fc_sensors_probe(void);
int tb371fc_sensors_feed_qmi_ind(const uint8_t *pkt, size_t len);
void tb371fc_sleep_probe(void);

// Safe PSCI 1.0 CPU idle helper (respects tb371fc-sleep stage & tb371fc-sleep-perf governor profile).
int tb371fc_sleep_enter_cpu_idle(unsigned cpu_id, uint32_t expected_idle_us, int allow_cluster);

// Optional interactive-activity hint (holds perf governor in fast shallow sleep for `hold_entries` wakeups).
void tb371fc_sleep_notify_interactive(uint32_t hold_entries);

#ifdef __cplusplus
}

#ifdef KERNEL
#include <IOKit/IOService.h>

class Tb371fcSensors : public IOService {
    OSDeclareDefaultStructors(Tb371fcSensors)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    void publishTelemetry(void);
};

class Tb371fcSleep : public IOService {
    OSDeclareDefaultStructors(Tb371fcSleep)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    void publishTelemetry(void);
};
#endif
#endif

#endif
