// SPDX-License-Identifier: MIT OR BSD-2-Clause-Patent
// Adreno 650 Direct Metal Runtime (`Tb371fcHakiosMetal`) — C11 transport-agnostic device, BO,
// IOSurface (selector 0x7e), userptr (selector 0x7d), PM4 command buffer, GMEM/UBWC render pass,
// compute dispatch, and zero-copy scanout (selector 0x7f) runtime.
//
// Attribution:
//   - Ported from HakiOS `hakios-metal` (components/metal/plugin/, MIT, Copyright 2025-2026 HakiOS authors)
//     to Qualcomm Adreno 650 (a6xx_gen3, chip_id 0x06050002) for Xiaomi Pad 6 (tb371fc).
#ifndef TB371FC_HAKIOS_METAL_H
#define TB371FC_HAKIOS_METAL_H

#include <stddef.h>
#include <stdint.h>

#include "A650MetalBoard.h"

#ifdef __cplusplus
extern "C" {
#endif

// Wire selector constants (1:1 with package/HakiosMetalBridgeBoard.h):
#define TB371FC_HM_SEL_GEM_CLOSE           0x09u
#define TB371FC_HM_SEL_GET_PARAM           0x40u
#define TB371FC_HM_SEL_GEM_NEW             0x42u
#define TB371FC_HM_SEL_GEM_INFO            0x43u
#define TB371FC_HM_SEL_GEM_CPU_PREP        0x44u
#define TB371FC_HM_SEL_GEM_SUBMIT          0x46u
#define TB371FC_HM_SEL_WAIT_FENCE          0x47u
#define TB371FC_HM_SEL_SUBMITQUEUE_NEW     0x4au
#define TB371FC_HM_SEL_SUBMITQUEUE_CLOSE   0x4bu
#define TB371FC_HM_SEL_SHADER_CACHE_V3     0x79u
#define TB371FC_HM_SEL_GMEM_PLAN           0x7au
#define TB371FC_HM_SEL_USERPTR_IMPORT      0x7du
#define TB371FC_HM_SEL_IOSURFACE_IMPORT    0x7eu
#define TB371FC_HM_SEL_PRESENT_SCANOUT     0x7fu

#define TB371FC_HM_MAX_CMD_WORDS           16384u
#define TB371FC_HM_MAX_CMD_BOS             32u

typedef struct tb371fc_hm_transport {
    void *ctx;
    int (*call)(void *ctx, uint32_t selector, void *io_buf, size_t io_size);
} tb371fc_hm_transport_t;

typedef struct tb371fc_hm_device {
    tb371fc_hm_transport_t transport;
    uint32_t chip_id;
    uint32_t gpu_id;
    uint32_t gmem_size;
    uint32_t max_freq_hz;
    uint32_t highest_bank_bit;
    uint32_t ubwc_swizzle;
    uint32_t macrotile_mode;
    uint32_t queue_id;
    uint64_t baseline_faults;
    uint8_t  ready;
} tb371fc_hm_device_t;

typedef struct tb371fc_hm_bo {
    uint32_t handle;
    uint32_t flags;
    uint64_t size;
    uint64_t iova;
    uint32_t width;
    uint32_t height;
    uint32_t row_bytes;
    uint32_t pixel_format;
    uint8_t  is_iosurface;
    uint8_t  is_userptr;
} tb371fc_hm_bo_t;

typedef struct tb371fc_hm_cmdbuf {
    tb371fc_hm_device_t *dev;
    uint32_t words[TB371FC_HM_MAX_CMD_WORDS];
    a650_pm4_buf_t pm4;
    uint32_t bo_handles[TB371FC_HM_MAX_CMD_BOS];
    uint32_t bo_flags[TB371FC_HM_MAX_CMD_BOS];
    uint32_t bo_count;
    uint8_t blend_reads_dest_mask;
    uint32_t fence;
    int      gmem_mode;
    int      batch_started;
    int      blend_enable;
} tb371fc_hm_cmdbuf_t;

// Strict A650 PM4 stream validator (checks odd parity, packet boundaries, A650 gen3 constraints:
// forbids gen4-only SP_CS_CNTL_0/1 writes and TIMESTAMP bit 31 in CP_EVENT_WRITE).
typedef struct tb371fc_hm_pm4_stats {
    uint32_t packets_total;
    uint32_t type4_packets;
    uint32_t type7_packets;
    uint32_t magic_regs_written;
    uint32_t compute_dispatches;
    uint32_t memcpys;
    uint32_t mem_writes;
    uint32_t events_ts;
    uint32_t ccu_cntl_writes;
    uint32_t gen4_lpac_violations;
    uint32_t timestamp_bit_violations;
    uint32_t bad_header_offset;
} tb371fc_hm_pm4_stats_t;

int tb371fc_hm_validate_pm4(const uint32_t *words, uint32_t count, tb371fc_hm_pm4_stats_t *stats_out);

// Device & buffer lifecycle:
int  tb371fc_hm_device_open(tb371fc_hm_device_t *dev, const tb371fc_hm_transport_t *transport);
void tb371fc_hm_device_close(tb371fc_hm_device_t *dev);
int  tb371fc_hm_bo_alloc(tb371fc_hm_device_t *dev, uint64_t size, uint32_t flags, tb371fc_hm_bo_t *out);
int  tb371fc_hm_bo_import_iosurface(tb371fc_hm_device_t *dev, uint32_t surface_id, tb371fc_hm_bo_t *out);
int  tb371fc_hm_bo_import_userptr(tb371fc_hm_device_t *dev, uint64_t user_addr, uint64_t size,
                               uint32_t flags, tb371fc_hm_bo_t *out);
int  tb371fc_hm_bo_close(tb371fc_hm_device_t *dev, tb371fc_hm_bo_t *bo);

// Command buffer recording & submission:
void tb371fc_hm_cmd_begin(tb371fc_hm_cmdbuf_t *cb, tb371fc_hm_device_t *dev, int gmem_mode);
int  tb371fc_hm_cmd_use_bo(tb371fc_hm_cmdbuf_t *cb, const tb371fc_hm_bo_t *bo, int write);
int  tb371fc_hm_cmd_blit_copy(tb371fc_hm_cmdbuf_t *cb, const tb371fc_hm_bo_t *dst, uint64_t dst_off,
                           const tb371fc_hm_bo_t *src, uint64_t src_off, uint32_t bytes);
int  tb371fc_hm_cmd_blit_fill_u32(tb371fc_hm_cmdbuf_t *cb, const tb371fc_hm_bo_t *dst, uint64_t dst_off,
                               uint32_t value, uint32_t dwords);
int  tb371fc_hm_cmd_dispatch_compute(tb371fc_hm_cmdbuf_t *cb, const tb371fc_hm_bo_t *shader_bo,
                                  const a650_cs_dispatch_t *desc);
int  tb371fc_hm_cmd_render_pass_gmem(tb371fc_hm_cmdbuf_t *cb, const tb371fc_hm_bo_t *color_bo,
                                  uint32_t width, uint32_t height, uint32_t cpp,
                                  uint64_t ts_iova, uint32_t ts_seq, a650_gmem_grid_t *grid_out);
int  tb371fc_hm_cmd_commit(tb371fc_hm_cmdbuf_t *cb, const tb371fc_hm_bo_t *ib_bo, uint32_t *fence_out);
int  tb371fc_hm_wait_fence(tb371fc_hm_device_t *dev, uint32_t fence, uint64_t timeout_ns);
int  tb371fc_hm_present_iosurface(tb371fc_hm_device_t *dev, const tb371fc_hm_bo_t *surface_bo);
int  tb371fc_hm_validate_shader_cache_v3(tb371fc_hm_device_t *dev, const void *hdr_buf, size_t hdr_len);
int  tb371fc_hm_plan_gmem_tiles(tb371fc_hm_device_t *dev, uint32_t fb_w, uint32_t fb_h, uint32_t cpp,
                             uint32_t *tile_w_out, uint32_t *tile_h_out,
                             uint32_t *tiles_x_out, uint32_t *tiles_y_out,
                             uint32_t *gmem_bytes_out);


// Step 5: Adreno 650 (a6xx_gen3) graphics pipeline PM4 encoders & texture/sampler descriptors:
// Verified against Mesa `a6xx.xml` (strictly single-CP-thread A6xx; hbb=16, ubwc_swizzle=6,
// macrotile_mode=1; zero A7xx packets and zero CP_EVENT_WRITE bit 31).
typedef struct a650_tex_desc {
    uint32_t dwords[11];  // A6XX_TEX_CONST_0..10
} a650_tex_desc_t;

typedef struct a650_samp_desc {
    uint32_t dwords[4];   // A6XX_TEX_SAMP_0..3
} a650_samp_desc_t;

typedef struct a650_gmem_pass_desc {
    const tb371fc_hm_bo_t *color_bo;
    uint32_t width;
    uint32_t height;
    uint32_t cpp;
    uint32_t color_format;     // a6xx_format (e.g. 0x36 = FMT6_8_8_8_8_UNORM)
    uint8_t  ubwc;             // 1 = UBWC 4.0 surface (uses a650_layout_ubwc_2d flag buffer)
    uint8_t  clear_color;      // 1 = issue RB_RESOLVE_OPERATION BLIT_EVENT_CLEAR per tile
    uint32_t clear_rgba[4];    // Clear color DW0..DW3
    uint64_t vs_iova;          // Optional vertex shader IOVA (0 = skip SP_VS_* binding)
    uint32_t vs_instrlen;
    uint64_t fs_iova;          // Optional fragment shader IOVA (0 = skip SP_PS_* binding)
    uint32_t fs_instrlen;
    uint64_t fs_tex_iova;      // Optional SP_PS_TEXMEMOBJ_BASE (64B aligned)
    uint64_t fs_samp_iova;     // Optional SP_PS_SAMPLER_BASE (16B aligned)
    int    (*tile_draw_fn)(tb371fc_hm_cmdbuf_t *cb, uint32_t tx, uint32_t ty, void *ctx);
    void    *tile_draw_ctx;
    uint64_t ib2_iova;         // Optional pre-recorded IB2 (CP_INDIRECT_BUFFER 0x3f per tile)
    uint32_t ib2_dwords;       // Number of dwords in IB2 (0 = use tile_draw_fn)
    uint8_t  skip_store_color; // 1 = MTLStoreActionDontCare (skip per-tile RB_RESOLVE store)
    uint8_t  skip_load_color;  // 1 = MTLLoadActionDontCare
    uint64_t ts_iova;
    uint32_t ts_seq;
} a650_gmem_pass_desc_t;

void a650_encode_tex_const_ex(a650_tex_desc_t *out, uint64_t base_iova,
                              const a650_surface_layout_t *layout, uint32_t fmt_id);
void a650_encode_tex_const(a650_tex_desc_t *out, uint64_t iova, uint32_t width, uint32_t height,
                           uint32_t pitch, uint32_t fmt_id, int ubwc);
void a650_encode_tex_samp(a650_samp_desc_t *out, int linear_filter, int clamp_to_edge);

int tb371fc_hm_cmd_set_viewport(tb371fc_hm_cmdbuf_t *cb, float x, float y, float w, float h,
                             float znear, float zfar);
int tb371fc_hm_cmd_set_scissor(tb371fc_hm_cmdbuf_t *cb, uint32_t min_x, uint32_t min_y,
                            uint32_t max_x, uint32_t max_y);
int tb371fc_hm_cmd_set_blend_state(tb371fc_hm_cmdbuf_t *cb, uint32_t mrt_index, int enable_premul_alpha);
int tb371fc_hm_cmd_set_depth_stencil(tb371fc_hm_cmdbuf_t *cb, int depth_test, int depth_write);
int tb371fc_hm_cmd_draw_primitives(tb371fc_hm_cmdbuf_t *cb, uint32_t prim_type,
                                uint32_t vertex_start, uint32_t vertex_count,
                                uint32_t instance_count);
int tb371fc_hm_cmd_draw_indexed_ex(tb371fc_hm_cmdbuf_t *cb, uint32_t prim_type, uint64_t index_iova,
                                uint32_t index_count, uint32_t instance_count,
                                int index_is_u32, uint32_t first_index, uint32_t vertex_offset);
int tb371fc_hm_cmd_draw_indexed(tb371fc_hm_cmdbuf_t *cb, uint32_t prim_type, uint64_t index_iova,
                             uint32_t index_count, uint32_t instance_count);
int tb371fc_hm_cmd_render_pass_gmem_ex(tb371fc_hm_cmdbuf_t *cb, const a650_gmem_pass_desc_t *desc,
                                    a650_gmem_grid_t *grid_out);
int tb371fc_hm_cmd_flush_a6xx_caches(tb371fc_hm_cmdbuf_t *cb, uint64_t ts_iova, uint32_t ts_seq);
int tb371fc_hm_validate_shader_cache_v3_full(tb371fc_hm_device_t *dev, const void *hdr_buf,
                                          const void *payload, size_t payload_len);


// Step 6: Adreno 650 (a6xx_gen3) Hardware Performance Paths (verified against Mesa a6xx.xml):
//   - LRZ (Low-Resolution Z-Buffer): GRAS_LRZ_CNTL (0x8100), GRAS_LRZ_BUFFER_BASE (0x8103),
//     GRAS_LRZ_BUFFER_PITCH (0x8105), GRAS_LRZ_FAST_CLEAR_BUFFER_BASE (0x8106), RB_LRZ_CNTL (0x8898).
//   - HW Binning (VSC Visibility Stream): VSC_BIN_SIZE (0x0c02), VSC_SIZE_BASE (0x0c03),
//     VSC_PIPE_CONFIG[0..31] (0x0c10..0x0c2f), VSC_PIPE_DATA_PRIM/DRAW_BASE/STRIDE/LENGTH (0x0c30..0x0c37).
//   - GMEM vs Direct Sysmem heuristic (`a650_choose_render_mode`) + `tb371fc_hm_cmd_render_pass_sysmem`.
typedef enum a650_render_mode {
    A650_RENDER_GMEM   = 0,
    A650_RENDER_SYSMEM = 1,
} a650_render_mode_t;

typedef struct a650_lrz_desc {
    uint64_t lrz_iova;         // 256-byte aligned LRZ buffer IOVA (0 = disable LRZ)
    uint64_t fc_iova;          // Optional 64-byte aligned LRZ fast-clear buffer IOVA
    uint32_t pitch_bytes;      // 64-byte aligned LRZ pitch
    uint8_t  enable;           // GRAS_LRZ_CNTL.ENABLE & RB_LRZ_CNTL.ENABLE
    uint8_t  lrz_write;        // GRAS_LRZ_CNTL.LRZ_WRITE
    uint8_t  greater;          // 0 = LESS/LEQUAL, 1 = GREATER/GEQUAL
    uint8_t  fc_enable;        // GRAS_LRZ_CNTL.FC_ENABLE (requires fc_iova != 0)
    uint8_t  z_write_enable;   // GRAS_LRZ_CNTL.Z_WRITE_ENABLE
    uint8_t  dir_write;        // GRAS_LRZ_CNTL.DIR_WRITE
    uint8_t  disable_on_wrong_dir;
} a650_lrz_desc_t;

typedef struct a650_vsc_binning_desc {
    uint64_t size_base_iova;   // VSC_SIZE_BASE (32 * 4 bytes = 128B per pipe size writeback)
    uint64_t prim_base_iova;   // VSC_PIPE_DATA_PRIM_BASE
    uint32_t prim_stride;      // Bytes per pipe (LIMIT = stride - 64 per a6xx.xml)
    uint64_t draw_base_iova;   // VSC_PIPE_DATA_DRAW_BASE
    uint32_t draw_stride;      // Bytes per pipe (LIMIT = stride - 64 per a6xx.xml)
    uint32_t pipe_count;       // 1..32 VSC pipes
} a650_vsc_binning_desc_t;

int a650_lrz_calc_layout(uint32_t width, uint32_t height, uint32_t *pitch_out, uint32_t *size_out);
int tb371fc_hm_cmd_set_lrz(tb371fc_hm_cmdbuf_t *cb, const a650_lrz_desc_t *lrz);
int tb371fc_hm_cmd_emit_vsc_binning(tb371fc_hm_cmdbuf_t *cb, const a650_gmem_grid_t *grid,
                                 const a650_vsc_binning_desc_t *vsc);

a650_render_mode_t a650_choose_render_mode(uint32_t draw_count, int has_depth_stencil,
                                           int enable_blend, int clear_color, int enable_lrz);
int tb371fc_hm_cmd_render_pass_sysmem(tb371fc_hm_cmdbuf_t *cb, const a650_gmem_pass_desc_t *desc);
int tb371fc_hm_cmd_render_pass_auto(tb371fc_hm_cmdbuf_t *cb, const a650_gmem_pass_desc_t *desc,
                                 uint32_t draw_count, int has_depth_stencil, int enable_blend,
                                 const a650_lrz_desc_t *lrz, const a650_vsc_binning_desc_t *vsc,
                                 a650_gmem_grid_t *grid_out, a650_render_mode_t *mode_out);


// Step 7: IB2 Reuse (CP_INDIRECT_BUFFER 0x3f), Dirty-Bit State Cache, and WFI-Free Color Flush:
typedef struct a650_state_cache {
    uint32_t valid_mask;       // bit0=vp, bit1=scissor, bit2=blend0, bit3=depth
    float    vp[6];
    uint32_t scissor[4];
    int      blend0_premul;
    int      depth_test;
    int      depth_write;
    uint32_t emitted_writes;
    uint32_t skipped_writes;
} a650_state_cache_t;

void a650_state_cache_reset(a650_state_cache_t *sc);
int  tb371fc_hm_cmd_set_viewport_cached(tb371fc_hm_cmdbuf_t *cb, a650_state_cache_t *sc,
                                     float x, float y, float w, float h, float znear, float zfar);
int  tb371fc_hm_cmd_set_scissor_cached(tb371fc_hm_cmdbuf_t *cb, a650_state_cache_t *sc,
                                    uint32_t min_x, uint32_t min_y, uint32_t max_x, uint32_t max_y);
int  tb371fc_hm_cmd_set_blend_cached(tb371fc_hm_cmdbuf_t *cb, a650_state_cache_t *sc,
                                  uint32_t mrt_index, int enable_premul_alpha);
int  tb371fc_hm_cmd_set_depth_cached(tb371fc_hm_cmdbuf_t *cb, a650_state_cache_t *sc,
                                  int depth_test, int depth_write);
int  tb371fc_hm_cmd_call_ib2(tb371fc_hm_cmdbuf_t *cb, uint64_t ib2_iova, uint32_t ib2_dwords);
int  tb371fc_hm_cmd_flush_color_only(tb371fc_hm_cmdbuf_t *cb, uint64_t ts_iova, uint32_t ts_seq);

#ifdef __cplusplus
}
#endif

#endif  // TB371FC_HAKIOS_METAL_H
