/* X/Y hysteresis must not shrink the reachable range. */
#include <stdio.h>
#include <string.h>
#include "input_filter.h"

static uint16_t ax(const uint8_t *o) { return (uint16_t)(o[2] | (o[3] << 8)); }
static uint16_t ay(const uint8_t *o) { return (uint16_t)(o[4] | (o[5] << 8)); }

int main(void)
{
    sidewiber_report_t r;
    uint8_t o[SIDEWIBER_REPORT_SIZE];
    device_profile_t profiles[] = { DEVICE_PROFILE_SIDEWINDER_FFP,
                                    DEVICE_PROFILE_PRECISION_PRO,
                                    DEVICE_PROFILE_SIDEWINDER_WHEEL };
    for (unsigned i = 0u; i < 3u; ++i) {
        memset(&r, 0, sizeof r);
        input_filter_reset();
        r.x = 512u; r.y = 512u;
        input_filter_make_snapshot_for_profile(&r, o, profiles[i]);
        r.x = 1023u; r.y = 0u;
        for (int k = 0; k < 8; ++k)
            input_filter_make_snapshot_for_profile(&r, o, profiles[i]);
        if (ax(o) != 1023u || ay(o) != 0u) {
            printf("FAIL profile %u: x=%u y=%u (want 1023/0)\n", i, ax(o), ay(o));
            return 1;
        }
        r.x = 0u; r.y = 1023u;
        for (int k = 0; k < 8; ++k)
            input_filter_make_snapshot_for_profile(&r, o, profiles[i]);
        if (ax(o) != 0u || ay(o) != 1023u) {
            printf("FAIL profile %u reverse: x=%u y=%u\n", i, ax(o), ay(o));
            return 1;
        }
        /* Jitter rejection near centre must still work: once settled, raw
         * wobble inside the hysteresis band must not change the output. */
        r.x = 512u; r.y = 512u;
        for (int k = 0; k < 8; ++k)
            input_filter_make_snapshot_for_profile(&r, o, profiles[i]);
        uint16_t cx = ax(o);
        static const uint16_t wobble[] = { 511u, 510u, 512u, 511u, 510u };
        for (unsigned w = 0u; w < 5u; ++w) {
            r.x = wobble[w];
            input_filter_make_snapshot_for_profile(&r, o, profiles[i]);
            if (ax(o) != cx) {
                printf("FAIL profile %u: in-band jitter changed output\n", i);
                return 1;
            }
        }
    }
    puts("input-filter range tests: PASS (full 0..1023 reachable, centre jitter still rejected)");
    return 0;
}
