// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure C11 host tests for package/Tb371fcAlsHidCore.h (macOS 27.3 Auto-Brightness ALS HID helpers).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Tb371fcAlsHidCore.h"

int main(void) {
    assert(tb371fc_als_mlux_to_lux(0u) == 0u);
    assert(tb371fc_als_mlux_to_lux(499u) == 0u);
    assert(tb371fc_als_mlux_to_lux(500u) == 1u);
    assert(tb371fc_als_mlux_to_lux(250000u) == 250u);
    assert(tb371fc_als_mlux_to_lux(200000000u) == TB371FC_ALS_HID_MAX_LUX);
    assert(tb371fc_als_lux_to_mlux(0u) == 0u);
    assert(tb371fc_als_lux_to_mlux(250u) == 250000u);
    assert(tb371fc_als_lux_to_mlux(420u) == 420000u);
    assert(tb371fc_als_lux_to_mlux(TB371FC_ALS_HID_MAX_LUX + 1000u) == TB371FC_ALS_HID_MAX_LUX * 1000u);

    assert(tb371fc_als_clamp_report_interval_us(0u) == TB371FC_ALS_HID_DEFAULT_INTERVAL_US);
    assert(tb371fc_als_clamp_report_interval_us(1000u) == TB371FC_ALS_HID_MIN_INTERVAL_US);
    assert(tb371fc_als_clamp_report_interval_us(99999999u) == TB371FC_ALS_HID_MAX_INTERVAL_US);
    assert(tb371fc_als_clamp_report_interval_us(500000u) == 500000u);

    Tb371fcAlsHidFilter f;
    tb371fc_als_hid_filter_init(&f, 250000u);
    assert(tb371fc_als_hid_filter_accept(&f, 250u, 1000ull) == 1);
    assert(tb371fc_als_hid_filter_accept(&f, 250u, 1100ull) == 0);
    assert(tb371fc_als_hid_filter_accept(&f, 260u, 1100ull) == 1);
    assert(tb371fc_als_hid_filter_accept(&f, 260u, 1350ull) == 1);

    char u1[37], u2[37];
    tb371fc_als_format_container_uuid(0x0123456789abcdefULL, u1);
    tb371fc_als_format_container_uuid(0x0123456789abcdefULL, u2);
    assert(strlen(u1) == 36);
    assert(strcmp(u1, u2) == 0);
    assert(u1[8] == '-' && u1[13] == '-' && u1[18] == '-' && u1[23] == '-');
    assert(u1[14] == '5');

    puts("PASS: tb371fc ALS HID core (mlux->lux, interval clamp, dispatch filter, container UUID)");
    return 0;
}
