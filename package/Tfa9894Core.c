/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* NXP TFA9894 core logic; see Tfa9894Core.h.  Pure C11, host-testable. */
#include "Tfa9894Core.h"

int tfa9894_rev_supported(uint16_t rev)
{
    return (rev & 0xFFu) == TFA9894_REV_ID;
}

uint16_t tfa9894_unlock_key3(uint16_t key2_read)
{
    return (uint16_t)(key2_read ^ TFA9894_KEY2_MASK);
}

uint16_t tfa9894_cfsm_apply(uint16_t reg51, int mute)
{
    if (mute)
        return (uint16_t)(reg51 | (uint16_t)(1u << TFA9894_CFSM_BIT));
    return (uint16_t)(reg51 & (uint16_t)~(1u << TFA9894_CFSM_BIT));
}

uint8_t tfa9894_volume_get(uint16_t reg51)
{
    return (uint8_t)((reg51 >> TFA9894_VOL_SHIFT) & 0xFFu);
}

uint16_t tfa9894_volume_set(uint16_t reg51, uint8_t vol)
{
    return (uint16_t)((reg51 & 0x00FFu) | ((uint16_t)vol << TFA9894_VOL_SHIFT));
}

int tfa9894_clocks_stable(uint16_t status)
{
    return (status >> TFA9894_STATUS_CLKS_BIT) & 1u;
}

/*
 * Optimal settings copied verbatim from tfa_init.c tfa9894_specific().
 * These are the vendor-recommended register images applied right after the
 * MTP unlock, per silicon revision.
 */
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

static size_t copy_plan(const tfa_reg_pair *src, size_t n, tfa_reg_pair *out, size_t cap)
{
    size_t i;
    if (out == NULL)
        return 0;
    if (n > cap)
        n = cap;
    for (i = 0; i < n; ++i)
        out[i] = src[i];
    return n;
}

size_t tfa9894_optimal_regs(uint16_t rev, tfa_reg_pair *out, size_t cap)
{
    switch (rev) {
    case 0x0a94:
        return copy_plan(kV36, sizeof(kV36) / sizeof(kV36[0]), out, cap);
    case 0x1a94:
        return copy_plan(kV17, sizeof(kV17) / sizeof(kV17[0]), out, cap);
    case 0x2a94:
    case 0x3a94:
        return copy_plan(kV25, sizeof(kV25) / sizeof(kV25[0]), out, cap);
    default:
        return 0;
    }
}

int tfa9894_container_valid(const uint8_t *buf, size_t len)
{
    /* TfaHeader_t: uint16 id ("PM"), char version[2], char subversion[2] ... */
    if (buf == NULL || len < 16)
        return 0;
    if (buf[0] != (uint8_t)'P' || buf[1] != (uint8_t)'M')
        return 0;
    /* version[0]/subversion digits are ASCII in the vendor containers. */
    if (buf[2] < (uint8_t)'0' || buf[2] > (uint8_t)'9')
        return 0;
    if (buf[4] < (uint8_t)'0' || buf[4] > (uint8_t)'9')
        return 0;
    return 1;
}
