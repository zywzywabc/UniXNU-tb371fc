// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public interface for Xiaomi Pad 6 (tb371fc, SM8250) Cameras driver (`Tb371fcCamera`):
//   - Rear Wide 13 MP OV13B10 (`cci0_i2c0` @ 0x10, CSIPHY1 -> CSID0 -> VFE0)
//   - Front 8 MP Hi-846 (`cci1_i2c1` @ 0x20/0x21, CSIPHY4 -> CSID2 -> VFE_LITE0)
#ifndef TB371FC_CAMERA_H
#define TB371FC_CAMERA_H

#include <stdint.h>
#include "CameraBoard.h"

#ifdef __cplusplus
extern "C" {
#endif

// Boot-log status row and telemetry counters (consumed by BootRamoops.c or diagnostics).
extern char tb371fc_camera_row[160];
extern volatile uint32_t tb371fc_camera_stage_req;
extern volatile uint32_t tb371fc_camera_stage_done;
extern volatile uint32_t tb371fc_camera_rear_chip_id;
extern volatile uint32_t tb371fc_camera_front_chip_id;
extern volatile uint32_t tb371fc_camera_csiphy1_ver;
extern volatile uint32_t tb371fc_camera_csiphy4_ver;
extern volatile uint32_t tb371fc_camera_csid0_ver;
extern volatile uint32_t tb371fc_camera_vfe0_ver;
extern volatile uint32_t tb371fc_camera_frames_rx;
extern volatile int tb371fc_camera_error;

// Staged entry point invoked from LegacyDisplayProbe.cpp (`tb371fc-camera=<0..4>`).
void tb371fc_camera_probe(void);

// Runtime frame-ring / sensor-control helpers (safe when stage < 4: returns negative error).
int tb371fc_camera_select_sensor(uint32_t sensor_id);
int tb371fc_camera_submit_frame_buf(uint32_t sensor_id, uint64_t phys_addr, uint32_t size_bytes);
int tb371fc_camera_dequeue_frame(uint32_t sensor_id, struct cam_frame_desc *out_desc);

// Shared C ABI for streaming, in-kernel RAW10->YUY2 capture, and sensor controls.
int  tb371fc_camera_start_stream(uint32_t idx);   // idx 0 = rear OV13B10, 1 = front HI846
void tb371fc_camera_stop_stream(uint32_t idx);
void tb371fc_camera_idle(void);
int  tb371fc_camera_grab_yuy2(uint32_t idx, uint8_t *yuy2_dst, uint32_t dst_w, uint32_t dst_h,
                           uint32_t *last_seq, uint32_t timeout_ms);
int  tb371fc_camera_set_exposure(uint32_t idx, uint32_t lines);
int  tb371fc_camera_set_gain(uint32_t idx, uint16_t gain_reg);

// External method selectors for Tb371fcCameraUserClient (macOS CoreMediaIO / HAL bridge).
enum tb371fc_camera_uc_method {
    TB371FC_CAM_UC_GET_INFO     = 0,
    TB371FC_CAM_UC_SELECT       = 1,
    TB371FC_CAM_UC_SET_STREAM   = 2,
    TB371FC_CAM_UC_ENQUEUE_BUF  = 3,
    TB371FC_CAM_UC_DEQUEUE_BUF  = 4,
    TB371FC_CAM_UC_GET_STATS    = 5,
    TB371FC_CAM_UC_METHOD_COUNT = 6,
};

#ifdef __cplusplus
}

#ifdef KERNEL
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

class Tb371fcCamera : public IOService {
    OSDeclareDefaultStructors(Tb371fcCamera)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                           OSDictionary *properties, IOUserClient **handler) override;
    void publishTelemetry(void);
};

class Tb371fcCameraUserClient : public IOUserClient {
    OSDeclareDefaultStructors(Tb371fcCameraUserClient)

private:
    Tb371fcCamera *fOwner;
    task_t fTask;

public:
    bool initWithTask(task_t owningTask, void *securityToken, UInt32 type,
                      OSDictionary *properties) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn clientClose(void) override;
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                            IOExternalMethodDispatch *dispatch, OSObject *target,
                            void *reference) override;
};
#endif
#endif

#endif
