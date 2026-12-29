// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "Tb371fcVenus.h"
#include "VenusBoard.h"
#include "../userland-shims/media/Tb371fcVenusVTShim.c"

#include <assert.h>
#include <stdio.h>

int main(void) {
    // 1. Unified selector enum check (shared between Tb371fcVenus.h and tb371fc_media_abi.h)
    assert(TB371FC_MEDIA_ABI_VERSION == 2u);
    assert(TB371FC_VENUS_UC_GET_CAPS == 0);
    assert(TB371FC_VENUS_UC_CREATE_SESSION == 1);
    assert(TB371FC_VENUS_UC_CONFIGURE_SESSION == 2);
    assert(TB371FC_VENUS_UC_SUBMIT_INPUT == 3);
    assert(TB371FC_VENUS_UC_SUBMIT_OUTPUT == 4);
    assert(TB371FC_VENUS_UC_POLL_COMPLETION == 5);
    assert(TB371FC_VENUS_UC_FLUSH_SESSION == 6);
    assert(TB371FC_VENUS_UC_DESTROY_SESSION == 7);
    assert(TB371FC_VENUS_UC_SELECTOR_COUNT == 8);

    // 2. Constants match VenusBoard.h SM8250 Iris2 hardware limits
    assert(TB371FC_VENUS_DMA_ADDR_LIMIT == VENUS_DMA_ADDR_LIMIT);
    assert(TB371FC_VENUS_CP_SIZE == VENUS_CP_SIZE);
    assert(TB371FC_VENUS_CP_SIZE == 0x25800000ULL);
    assert(TB371FC_VENUS_DOMAIN_ENC == HFI_SESSION_TYPE_ENC);
    assert(TB371FC_VENUS_DOMAIN_DEC == HFI_SESSION_TYPE_DEC);

    // 3. Caps validation (linear NV12/P010 only, no UBWC 4.0)
    struct tb371fc_venus_caps caps = {
        .abi_version = TB371FC_MEDIA_ABI_VERSION,
        .hw_version = 0x60010000u,
        .hfi_ready = 1u,
        .codec_mask_dec = TB371FC_VENUS_CODEC_H264 | TB371FC_VENUS_CODEC_HEVC | TB371FC_VENUS_CODEC_VP9 | TB371FC_VENUS_CODEC_VP8,
        .codec_mask_enc = TB371FC_VENUS_CODEC_H264 | TB371FC_VENUS_CODEC_HEVC | TB371FC_VENUS_CODEC_VP8,
        .max_width = TB371FC_VENUS_MAX_WIDTH,
        .max_height = TB371FC_VENUS_MAX_HEIGHT,
        .max_sessions = TB371FC_VENUS_MAX_SESSIONS,
        .max_load_mbps = VENUS_MAX_LOAD_MBPS,
        .flags = TB371FC_VENUS_CAP_LINEAR_ONLY | TB371FC_VENUS_CAP_P010_LINEAR,
        .dma_limit = TB371FC_VENUS_DMA_ADDR_LIMIT,
        .cp_size = TB371FC_VENUS_CP_SIZE,
    };
    assert(tb371fc_venus_validate_caps(&caps) == 0);

    // Reject missing LINEAR_ONLY flag or mismatched cp_size / dma_limit
    struct tb371fc_venus_caps bad = caps;
    bad.flags = 0u;
    assert(tb371fc_venus_validate_caps(&bad) == -3);
    bad = caps;
    bad.cp_size = 0x10000000ULL;
    assert(tb371fc_venus_validate_caps(&bad) == -4);
    bad = caps;
    bad.dma_limit = 0x100000000ULL;
    assert(tb371fc_venus_validate_caps(&bad) == -4);

    // 4. CREATE_SESSION validation
    struct tb371fc_venus_create_req cr = { TB371FC_VENUS_DOMAIN_DEC, TB371FC_VENUS_CODEC_VP9 };
    assert(tb371fc_venus_validate_create(&cr, &caps) == 0);
    cr.domain = TB371FC_VENUS_DOMAIN_ENC;
    assert(tb371fc_venus_validate_create(&cr, &caps) == -5); // VP9 encode unsupported on SM8250
    cr.codec_bit = TB371FC_VENUS_CODEC_H264 | TB371FC_VENUS_CODEC_HEVC;
    assert(tb371fc_venus_validate_create(&cr, &caps) == -5); // must be single codec bit

    // 5. CONFIGURE_SESSION validation (linear NV12/P010 allowed, UBWC rejected)
    struct tb371fc_venus_config_req cfg = {
        .session_id = 1u,
        .width = 1920u,
        .height = 1080u,
        .fps = 60u,
        .pixel_format = TB371FC_VENUS_PIXFMT_NV12,
    };
    assert(tb371fc_venus_validate_config(&cfg, &caps) == 0);
    cfg.pixel_format = TB371FC_VENUS_PIXFMT_P010;
    assert(tb371fc_venus_validate_config(&cfg, &caps) == 0);
    cfg.pixel_format = 0x51433038u; // 'QC08' / UBWC rejected
    assert(tb371fc_venus_validate_config(&cfg, &caps) == -7);
    cfg.pixel_format = TB371FC_VENUS_PIXFMT_NV12;
    cfg.width = 8192u;
    assert(tb371fc_venus_validate_config(&cfg, &caps) == -5);

    // 6. SUBMIT_INPUT validation (DMA < 0xe0000000, filled <= alloc)
    struct tb371fc_venus_submit_req vreq = {
        .session_id = 1u,
        .alloc_len = 65536u,
        .filled_len = 32768u,
        .flags = TB371FC_VENUS_FLAG_ENDOFFRAME,
        .tag = 42u,
        .dma_addr = 0x90000000ULL,
        .pts_us = 33333ULL,
    };
    assert(tb371fc_venus_validate_submit(&vreq, &caps) == 0);
    vreq.dma_addr = 0xe0000000ULL;
    assert(tb371fc_venus_validate_submit(&vreq, &caps) == -6);
    vreq.dma_addr = 0xdfff8000ULL;
    assert(tb371fc_venus_validate_submit(&vreq, &caps) == -6); // crosses 0xe0000000
    vreq.dma_addr = 0x90000000ULL;
    vreq.filled_len = 70000u;
    assert(tb371fc_venus_validate_submit(&vreq, &caps) == -5);

    // 7. SUBMIT_OUTPUT validation (4 KiB aligned, DMA < 0xe0000000)
    struct tb371fc_venus_output_req oreq = {
        .session_id = 1u,
        .alloc_len = 3133440u, // 4K aligned
        .tag = 7u,
        .dma_addr = 0x94000000ULL,
    };
    assert((oreq.alloc_len & 4095u) == 0u);
    assert(tb371fc_venus_validate_output(&oreq, &caps) == 0);
    oreq.alloc_len = 3133441u;
    assert(tb371fc_venus_validate_output(&oreq, &caps) == -5);
    oreq.alloc_len = 3133440u;
    oreq.dma_addr = 0xe0000000ULL;
    assert(tb371fc_venus_validate_output(&oreq, &caps) == -6);

    // 8. Inactive HFI cleanly fails validation
    caps.hfi_ready = 0u;
    assert(tb371fc_venus_validate_submit(&vreq, &caps) == -2);

    // 9. Camera ABI sanity (unchanged)
    struct tb371fc_cam_sensor_info rear = {
        .sensor_id = TB371FC_CAM_SENSOR_REAR_OV13B10,
        .max_width = 4208u,
        .max_height = 3120u,
        .max_fps = 30u,
        .active = 1u,
    };
    struct tb371fc_cam_stream_req creq = {
        .sensor_id = TB371FC_CAM_SENSOR_REAR_OV13B10,
        .width = 1920u,
        .height = 1080u,
        .fps = 30u,
        .pixel_format = 0x34323076u,
    };
    assert(tb371fc_cam_validate_stream(&creq, &rear) == 0);
    creq.fps = 60u;
    assert(tb371fc_cam_validate_stream(&creq, &rear) == -4);

    // 10. VTShim software fallback, display-delay (0194), P010/NV12 layout (0201), and error-PTS (0196)
    struct tb371fc_vt_bridge br = { 0 };
    assert(tb371fc_vt_should_fallback_sw(&br) == 1);
    br.connected = 1;
    br.caps = caps;
    br.caps.hfi_ready = 0u;
    assert(tb371fc_vt_should_fallback_sw(&br) == 1);
    br.caps.hfi_ready = 1u;
    assert(tb371fc_vt_should_fallback_sw(&br) == 0);

    int decode_order = -1;
    assert(tb371fc_vt_validate_display_delay(0, 1, 0u, &decode_order) == 0 && decode_order == 0);
    assert(tb371fc_vt_validate_display_delay(1, 1, 0u, &decode_order) == 1 && decode_order == 1);
    assert(tb371fc_vt_validate_display_delay(1, 0, 0u, &decode_order) == 1 && decode_order == 0);
    assert(tb371fc_vt_validate_display_delay(1, 1, 2u, &decode_order) == -22);

    uint32_t ys = 0u, ysl = 0u, uvo = 0u, tot = 0u;
    assert(tb371fc_vt_calc_linear_plane_layout(TB371FC_VENUS_PIXFMT_NV12, 1920u, 1080u, &ys, &ysl, &uvo, &tot) == 0);
    assert(ys == 1920u && ysl == 1088u && uvo == 1920u * 1088u && (tot & 4095u) == 0u);
    assert(tb371fc_vt_calc_linear_plane_layout(TB371FC_VENUS_PIXFMT_P010, 1920u, 1080u, &ys, &ysl, &uvo, &tot) == 0);
    assert(ys == 3840u && ysl == 1088u && uvo == 3840u * 1088u && (tot & 4095u) == 0u);
    assert(tb371fc_vt_calc_linear_plane_layout(0x51433130u, 1920u, 1080u, &ys, &ysl, &uvo, &tot) == -7); // reject QC10

    struct tb371fc_venus_completion comp = {
        .pkt_type = HFI_MSG_SESSION_FILL_BUFFER,
        .session_id = 1u,
        .tag = 77u,
        .filled_len = 8192u,
        .error_type = 5u,
        .flags = 0u,
        .pts_us = 456789ULL,
    };
    tb371fc_vt_normalize_completion(&comp);
    assert(comp.filled_len == 0u && comp.pts_us == 456789ULL);

    puts("PASS: MediaShimsTests");
    return 0;
}
