/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/*
 * NXP TFA9894 (tb371fc speaker amplifier) core logic: revision decoding, the
 * per-revision "optimal settings" register plan, the MTP unlock sequence and the
 * mute/volume bitfields.  Pure C, no IOKit/MMIO, so it builds as a host unit test
 * and links into the kernel driver unchanged.
 *
 * Grounded in the vendor BSP driver imported by
 *   tb371fc-port/.../0001-13-ASoC-codecs-import-the-TFA98xx-downstream-driver.patch
 * (sound/soc/codecs/tfa98xx-downstream/tfa_init.c  -> tfa9894_specific(),
 *  tfa9894_tfafieldnames*.h -> register/bitfield encodings).
 *
 * tb371fc hardware: four TFA9894 on i2c15 (i2c@884000, QUPV3_2 SE2), 0x34..0x37,
 * reset GPIOs 115/117/118/116, shared primary TDM.  Tuning container is the
 * device's own tfa98xx_QS.cnt / tfa98xx_YC.cnt (/firmware).
 */
#ifndef TB371FC_TFA9894_CORE_H
#define TB371FC_TFA9894_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t  reg;
    uint16_t val;
} tfa_reg_pair;

/* Register / protocol constants (tfa98xx downstream). */
#define TFA9894_REV_REG        0x03u   /* REVISIONNUMBER; low byte 0x94 = TFA9894 */
#define TFA9894_REV_ID         0x94u
#define TFA9894_UNLOCK_REG     0x0Fu   /* MTP key register 1 */
#define TFA9894_UNLOCK_KEY     0x5A6Bu
#define TFA9894_KEY2_REG       0xFBu   /* read-back that seeds key 3 */
#define TFA9894_KEY2_MASK      0x005Au /* key3 = key2 ^ 0x005A */
#define TFA9894_KEY3_REG       0xA0u

#define TFA9894_STATUS_REG     0x10u   /* STATUS: CLKS bit6 = clocks stable */
#define TFA9894_STATUS_CLKS_BIT 6u
#define TFA9894_CFSM_REG       0x51u   /* 0x51[3] CFSM soft mute (1 = muted) */
#define TFA9894_CFSM_BIT       3u
#define TFA9894_VOL_REG        0x51u   /* 0x51[15:8] CF firmware volume */
#define TFA9894_VOL_SHIFT      8u

/* True when a 16-bit read of TFA9894_REV_REG identifies a TFA9894 (low byte 0x94). */
int tfa9894_rev_supported(uint16_t rev);

/*
 * Per-revision optimal register plan (the tfa9894_specific() "generated code").
 * Writes `out` (up to `cap` entries) and returns the number of entries produced.
 * Unknown revisions return 0.  Caller must already have applied the unlock.
 */
size_t tfa9894_optimal_regs(uint16_t rev, tfa_reg_pair *out, size_t cap);

/* key3 = key2_read ^ TFA9894_KEY2_MASK. */
uint16_t tfa9894_unlock_key3(uint16_t key2_read);

/* Set or clear the CFSM soft-mute bit in a 0x51 register image. */
uint16_t tfa9894_cfsm_apply(uint16_t reg51, int mute);

/* Extract the 8-bit volume field (0x51[15:8]) from a 0x51 register image. */
uint8_t tfa9894_volume_get(uint16_t reg51);

/* Replace the volume field (0x51[15:8]) of a 0x51 register image. */
uint16_t tfa9894_volume_set(uint16_t reg51, uint8_t vol);

/* STATUS.CLKS: non-zero when the DSP clocks are stable. */
int tfa9894_clocks_stable(uint16_t status);

/*
 * Sanity-check a .cnt tuning container: at least a header, id bytes "PM",
 * and the documented version/subversion digits.  Returns 1 if plausible.
 */
int tfa9894_container_valid(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* TB371FC_TFA9894_CORE_H */
