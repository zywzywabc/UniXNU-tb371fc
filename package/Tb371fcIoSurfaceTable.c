// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure C11 O(1) IOSurface registry, Adreno 650 64B-pitch shadow planner, and seed cache-clean logic.
#include "Tb371fcIoSurfaceTable.h"
#include <string.h>

static inline uint32_t hash_sid(uint32_t sid) {
    sid ^= sid >> 16;
    sid *= 0x45d9f3bu;
    sid ^= sid >> 16;
    return sid & TB371FC_IOSURFACE_MASK;
}

static inline uint32_t align_up_u32(uint32_t v, uint32_t a) {
    return (v + a - 1u) & ~(a - 1u);
}

static inline uint64_t align_up_u64(uint64_t v, uint64_t a) {
    return (v + a - 1ULL) & ~(a - 1ULL);
}

void tb371fc_iosurface_table_init(tb371fc_iosurface_table_t *tbl) {
    if (!tbl) return;
    memset(tbl, 0, sizeof(*tbl));
}

uint8_t tb371fc_iosurface_fourcc_bpp(uint32_t fourcc) {
    switch (fourcc) {
    case TB371FC_FOURCC_BGRA:
    case TB371FC_FOURCC_RGBA:
    case TB371FC_FOURCC_XR10:
    case TB371FC_FOURCC_XR10_B3A8:
        return 4u;
    case TB371FC_FOURCC_RGHA:
        return 8u;
    default:
        return 0u;
    }
}

static tb371fc_iosurface_entry_t *find_slot(tb371fc_iosurface_table_t *tbl, uint32_t surface_id) {
    uint32_t idx = hash_sid(surface_id);
    for (uint32_t step = 0; step < TB371FC_IOSURFACE_SLOTS; ++step) {
        tb371fc_iosurface_entry_t *e = &tbl->slots[(idx + step) & TB371FC_IOSURFACE_MASK];
        if (!e->occupied) return NULL;
        if (e->surface_id == surface_id) return e;
    }
    return NULL;
}

int tb371fc_iosurface_table_register(tb371fc_iosurface_table_t *tbl,
                                  uint32_t surface_id,
                                  uint64_t phys_addr,
                                  uint64_t size,
                                  uint32_t width,
                                  uint32_t height,
                                  uint32_t pitch,
                                  uint32_t fourcc,
                                  uint32_t seed,
                                  uint8_t is_contiguous,
                                  void *backing) {
    if (!tbl || surface_id == 0u || surface_id == 0xffffffffu) return -22;
    if (phys_addr == 0u || size == 0u || width == 0u || height == 0u) return -22;
    if (width > 16384u || height > 16384u) return -22;
    uint8_t bpp = tb371fc_iosurface_fourcc_bpp(fourcc);
    if (bpp == 0u) return -22;
    if (pitch < (uint64_t)width * bpp) return -22;
    if (size < (uint64_t)pitch * height) return -22;

    uint32_t idx = hash_sid(surface_id);
    tb371fc_iosurface_entry_t *slot = NULL;
    for (uint32_t step = 0; step < TB371FC_IOSURFACE_SLOTS; ++step) {
        tb371fc_iosurface_entry_t *e = &tbl->slots[(idx + step) & TB371FC_IOSURFACE_MASK];
        if (e->occupied && e->surface_id == surface_id) {
            slot = e;
            break;
        }
        if (!e->occupied) {
            slot = e;
            tbl->active_count++;
            break;
        }
    }
    if (!slot) return -28; /* -ENOSPC */

    uint32_t prev_cleaned = (slot->occupied && slot->surface_id == surface_id) ? slot->last_cleaned_seed : 0u;
    slot->surface_id = surface_id;
    slot->phys_addr = phys_addr;
    slot->size = size;
    slot->width = width;
    slot->height = height;
    slot->pitch = pitch;
    slot->fourcc = fourcc;
    slot->seed = seed;
    slot->last_cleaned_seed = prev_cleaned;
    slot->is_contiguous = is_contiguous ? 1u : 0u;
    slot->backing = backing;
    slot->occupied = 1u;
    return 0;
}

int tb371fc_iosurface_table_lookup(tb371fc_iosurface_table_t *tbl,
                                uint32_t surface_id,
                                tb371fc_iosurface_entry_t *out) {
    if (!tbl || !out || surface_id == 0u || surface_id == 0xffffffffu) return -22;
    tb371fc_iosurface_entry_t *e = find_slot(tbl, surface_id);
    if (!e) {
        tbl->lookup_misses++;
        return -2; /* -ENOENT */
    }
    tbl->lookup_hits++;
    *out = *e;
    return 0;
}

int tb371fc_iosurface_table_unregister(tb371fc_iosurface_table_t *tbl, uint32_t surface_id) {
    if (!tbl || surface_id == 0u) return -22;
    tb371fc_iosurface_entry_t *e = find_slot(tbl, surface_id);
    if (!e) return -2;
    memset(e, 0, sizeof(*e));
    if (tbl->active_count > 0u) tbl->active_count--;
    return 0;
}

int tb371fc_iosurface_plan_shadow(const tb371fc_iosurface_entry_t *entry,
                               tb371fc_iosurface_shadow_plan_t *plan_out) {
    if (!entry || !plan_out || !entry->occupied) return -22;
    uint8_t bpp = tb371fc_iosurface_fourcc_bpp(entry->fourcc);
    if (bpp == 0u) return -22;

    memset(plan_out, 0, sizeof(*plan_out));
    plan_out->bpp_bytes = bpp;
    plan_out->src_pitch = entry->pitch;

    const int pitch_ok = (entry->pitch % TB371FC_A650_TEX_PITCH_ALIGN) == 0u;
    const int phys_ok  = (entry->phys_addr % TB371FC_A650_PAGE_ALIGN) == 0u;
    if (pitch_ok && phys_ok && entry->is_contiguous) {
        plan_out->needs_shadow = 0u;
        plan_out->gpu_pitch = entry->pitch;
        plan_out->gpu_size = align_up_u64(entry->size, TB371FC_A650_PAGE_ALIGN);
    } else {
        plan_out->needs_shadow = 1u;
        uint32_t min_pitch = entry->width * (uint32_t)bpp;
        uint32_t base_pitch = entry->pitch > min_pitch ? entry->pitch : min_pitch;
        plan_out->gpu_pitch = align_up_u32(base_pitch, TB371FC_A650_TEX_PITCH_ALIGN);
        plan_out->gpu_size = align_up_u64((uint64_t)plan_out->gpu_pitch * (uint64_t)entry->height,
                                          TB371FC_A650_PAGE_ALIGN);
    }
    return 0;
}

int tb371fc_iosurface_needs_cache_clean(tb371fc_iosurface_table_t *tbl,
                                     uint32_t surface_id,
                                     uint32_t current_seed) {
    if (!tbl) return 1;
    tb371fc_iosurface_entry_t *e = find_slot(tbl, surface_id);
    if (!e) return 1;
    if (current_seed != 0u && e->last_cleaned_seed == current_seed) {
        tbl->cache_cleans_skipped++;
        return 0;
    }
    e->seed = current_seed;
    return 1;
}

void tb371fc_iosurface_mark_cleaned(tb371fc_iosurface_table_t *tbl,
                                 uint32_t surface_id,
                                 uint32_t cleaned_seed) {
    if (!tbl) return;
    tb371fc_iosurface_entry_t *e = find_slot(tbl, surface_id);
    if (!e) return;
    e->last_cleaned_seed = cleaned_seed;
}
