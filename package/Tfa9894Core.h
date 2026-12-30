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
static inline int tfa9894_rev_supported(uint16_t rev)
{
    return (rev & 0xFFu) == TFA9894_REV_ID;
}

/* key3 = key2_read ^ TFA9894_KEY2_MASK. */
static inline uint16_t tfa9894_unlock_key3(uint16_t key2_read)
{
    return (uint16_t)(key2_read ^ TFA9894_KEY2_MASK);
}

/* Set or clear the CFSM soft-mute bit in a 0x51 register image. */
static inline uint16_t tfa9894_cfsm_apply(uint16_t reg51, int mute)
{
    if (mute)
        return (uint16_t)(reg51 | (uint16_t)(1u << TFA9894_CFSM_BIT));
    return (uint16_t)(reg51 & (uint16_t)~(1u << TFA9894_CFSM_BIT));
}

/* Extract the 8-bit volume field (0x51[15:8]) from a 0x51 register image. */
static inline uint8_t tfa9894_volume_get(uint16_t reg51)
{
    return (uint8_t)((reg51 >> TFA9894_VOL_SHIFT) & 0xFFu);
}

/* Replace the volume field (0x51[15:8]) of a 0x51 register image. */
static inline uint16_t tfa9894_volume_set(uint16_t reg51, uint8_t vol)
{
    return (uint16_t)((reg51 & 0x00FFu) | ((uint16_t)vol << TFA9894_VOL_SHIFT));
}

/* STATUS.CLKS: non-zero when the DSP clocks are stable. */
static inline int tfa9894_clocks_stable(uint16_t status)
{
    return (status >> TFA9894_STATUS_CLKS_BIT) & 1u;
}

/*
 * Per-revision optimal register plan (the tfa9894_specific() "generated code"),
 * copied verbatim from the vendor BSP tfa_init.c.  Fills `out` (up to `cap`)
 * and returns the entry count; unknown revisions return 0.  Apply after unlock.
 */
static inline size_t tfa9894_optimal_regs(uint16_t rev, tfa_reg_pair *out, size_t cap)
{
    static const tfa_reg_pair kV36[] = {          /* rev 0x0a94 */
        { 0x00, 0xa245 }, { 0x02, 0x51e8 }, { 0x52, 0xbe17 }, { 0x57, 0x0344 },
        { 0x61, 0x0033 }, { 0x71, 0x00cf }, { 0x72, 0x34a9 }, { 0x73, 0x3808 },
        { 0x76, 0x0067 }, { 0x80, 0x0000 }, { 0x81, 0x5715 }, { 0x82, 0x0104 },
    };
    static const tfa_reg_pair kV17[] = {          /* rev 0x1a94 */
        { 0x00, 0xa245 }, { 0x01, 0x15da }, { 0x02, 0x5288 }, { 0x52, 0xbe17 },
        { 0x53, 0x0dbe }, { 0x56, 0x05c3 }, { 0x57, 0x0344 }, { 0x61, 0x0032 },
        { 0x71, 0x00cf }, { 0x72, 0x34a9 }, { 0x73, 0x38c8 }, { 0x76, 0x0067 },
        { 0x80, 0x0000 }, { 0x81, 0x5799 }, { 0x82, 0x0104 },
    };
    static const tfa_reg_pair kV25[] = {          /* rev 0x2a94 / 0x3a94 */
        { 0x01, 0x15da }, { 0x02, 0x51e8 }, { 0x04, 0x0200 }, { 0x52, 0xbe17 },
        { 0x53, 0x0dbe }, { 0x57, 0x0344 }, { 0x61, 0x0032 }, { 0x71, 0x6ecf },
        { 0x72, 0xb4a9 }, { 0x73, 0x38c8 }, { 0x76, 0x0067 }, { 0x80, 0x0000 },
        { 0x81, 0x5799 }, { 0x82, 0x0104 },
    };
    const tfa_reg_pair *src;
    size_t n, i;
    switch (rev) {
    case 0x0a94: src = kV36; n = sizeof(kV36) / sizeof(kV36[0]); break;
    case 0x1a94: src = kV17; n = sizeof(kV17) / sizeof(kV17[0]); break;
    case 0x2a94:
    case 0x3a94: src = kV25; n = sizeof(kV25) / sizeof(kV25[0]); break;
    default: return 0;
    }
    if (out == NULL)
        return 0;
    if (n > cap)
        n = cap;
    for (i = 0; i < n; ++i)
        out[i] = src[i];
    return n;
}

/*
 * Sanity-check a .cnt tuning container: at least a header, id bytes "PM",
 * and the documented ASCII version/subversion digits.  Returns 1 if plausible.
 */
static inline int tfa9894_container_valid(const uint8_t *buf, size_t len)
{
    if (buf == NULL || len < 16)
        return 0;
    if (buf[0] != (uint8_t)'P' || buf[1] != (uint8_t)'M')
        return 0;
    if (buf[2] < (uint8_t)'0' || buf[2] > (uint8_t)'9')
        return 0;
    if (buf[4] < (uint8_t)'0' || buf[4] > (uint8_t)'9')
        return 0;
    return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* TB371FC_TFA9894_CORE_H */
