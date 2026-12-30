// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "Tfa9894Core.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    /* Revision decoding: only the 0x94 low byte is a TFA9894. */
    assert(tfa9894_rev_supported(0x0a94u) == 1);
    assert(tfa9894_rev_supported(0x1a94u) == 1);
    assert(tfa9894_rev_supported(0x2a94u) == 1);
    assert(tfa9894_rev_supported(0x3a94u) == 1);
    assert(tfa9894_rev_supported(0x7240u) == 0);   /* low byte 0x40 != 0x94 */
    assert(tfa9894_rev_supported(0x7293u) == 0);   /* low byte 0x93 != 0x94 */
    assert(tfa9894_rev_supported(0x0000u) == 0);

    /* Optimal-settings plans, verbatim from tfa9894_specific(). */
    tfa_reg_pair plan[32];
    size_t n36 = tfa9894_optimal_regs(0x0a94u, plan, 32);
    assert(n36 == 12);
    assert(plan[0].reg == 0x00 && plan[0].val == 0xa245);
    assert(plan[n36 - 1].reg == 0x82 && plan[n36 - 1].val == 0x0104);

    size_t n17 = tfa9894_optimal_regs(0x1a94u, plan, 32);
    assert(n17 == 15);
    assert(plan[0].reg == 0x00 && plan[0].val == 0xa245);
    assert(plan[n17 - 1].reg == 0x82 && plan[n17 - 1].val == 0x0104);

    size_t n25 = tfa9894_optimal_regs(0x2a94u, plan, 32);
    assert(n25 == 14);
    assert(plan[0].reg == 0x01 && plan[0].val == 0x15da);
    assert(plan[n25 - 1].reg == 0x82 && plan[n25 - 1].val == 0x0104);
    /* 0x3a94 shares the v25 plan. */
    assert(tfa9894_optimal_regs(0x3a94u, plan, 32) == 14);

    /* Unknown revision yields no plan. */
    assert(tfa9894_optimal_regs(0x1234u, plan, 32) == 0);
    /* Capacity is honoured. */
    assert(tfa9894_optimal_regs(0x0a94u, plan, 2) == 2);
    assert(tfa9894_optimal_regs(0x0a94u, NULL, 32) == 0);

    /* MTP unlock key 3 = key2 XOR 0x005A. */
    assert(tfa9894_unlock_key3(0x1234u) == (uint16_t)(0x1234u ^ 0x005A));
    assert(tfa9894_unlock_key3(0x0000u) == 0x005Au);

    /* CFSM soft-mute bit (0x51[3]). */
    uint16_t reg = 0x0000u;
    reg = tfa9894_cfsm_apply(reg, 1);
    assert((reg & (1u << TFA9894_CFSM_BIT)) != 0);
    reg = tfa9894_cfsm_apply(reg, 0);
    assert((reg & (1u << TFA9894_CFSM_BIT)) == 0);

    /* Volume field is 0x51[15:8]. */
    uint16_t v = tfa9894_volume_set(0x0400u, 0x2Au);
    assert(tfa9894_volume_get(v) == 0x2A);
    assert((v & 0x00FFu) == 0x0000u);           /* low CFSM/other bits preserved */
    v = tfa9894_volume_set(tfa9894_cfsm_apply(0u, 1), 0x7F);
    assert(tfa9894_volume_get(v) == 0x7F);
    assert((v & (1u << TFA9894_CFSM_BIT)) != 0);

    /* STATUS.CLKS is bit 6. */
    assert(tfa9894_clocks_stable(0x0040u) == 1);
    assert(tfa9894_clocks_stable(0x0000u) == 0);
    assert(tfa9894_clocks_stable(0x1000u) == 0);

    /* .cnt container sanity: "PM3_01..." header. */
    uint8_t cnt[32];
    memset(cnt, 0, sizeof cnt);
    memcpy(cnt, "PM3_01", 6);
    assert(tfa9894_container_valid(cnt, sizeof cnt) == 1);
    assert(tfa9894_container_valid(cnt, 8) == 0);        /* too short */
    cnt[0] = 'X';
    assert(tfa9894_container_valid(cnt, sizeof cnt) == 0);
    cnt[0] = 'P';
    cnt[2] = 'Z';                                        /* version not a digit */
    assert(tfa9894_container_valid(cnt, sizeof cnt) == 0);
    assert(tfa9894_container_valid(NULL, 32) == 0);

    puts("PASS: Tfa9894CoreTests");
    return 0;
}
