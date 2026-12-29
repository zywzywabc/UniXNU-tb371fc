// SPDX-License-Identifier: BSD-2-Clause-Patent
// macOS CoreMediaIO (CMIOExtension) <-> Tb371fcCamera IOUserClient bridge scaffold.
// Probes IOKit service "Tb371fcCamera" (OV13B10 13MP rear + Hi-846 8MP front) when `tb371fc-extra=2` is active.
#include "tb371fc_media_abi.h"

#include <stdio.h>
#include <string.h>

#if defined(__APPLE__)
#include <IOKit/IOKitLib.h>
#endif

struct tb371fc_cmio_bridge {
    int connected;
    struct tb371fc_cam_sensor_info sensors[TB371FC_CAM_SENSOR_COUNT];
#if defined(__APPLE__)
    io_connect_t conn;
#endif
};

int tb371fc_cmio_bridge_open(struct tb371fc_cmio_bridge *br) {
    if (!br) return -1;
    memset(br, 0, sizeof(*br));
#if defined(__APPLE__)
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Tb371fcCamera"));
    if (!svc) return -2;
    kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &br->conn);
    IOObjectRelease(svc);
    if (kr != KERN_SUCCESS) return -3;

    size_t outSize = sizeof(br->sensors);
    kr = IOConnectCallStructMethod(br->conn, TB371FC_CAM_SEL_ENUM_SENSORS,
                                   NULL, 0, br->sensors, &outSize);
    if (kr != KERN_SUCCESS || outSize < sizeof(struct tb371fc_cam_sensor_info)) {
        IOServiceClose(br->conn);
        br->conn = 0;
        return -4;
    }
    br->connected = 1;
    return 0;
#else
    return -2;
#endif
}

void tb371fc_cmio_bridge_close(struct tb371fc_cmio_bridge *br) {
    if (!br) return;
#if defined(__APPLE__)
    if (br->connected && br->conn) {
        IOServiceClose(br->conn);
        br->conn = 0;
    }
#endif
    br->connected = 0;
}
