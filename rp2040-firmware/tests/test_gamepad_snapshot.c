/* GamePad report serialisation for both d-pad presentations (hat / X-Y axes).
 * Built twice by run-host-tests.sh with -DSIDEWIBER_GAMEPAD_DPAD_HAT=1 and =0. */
#include <stdio.h>
#include <string.h>
#include "input_filter.h"
#include "gamepad_options.h"

static int fail(const char *what, unsigned a, unsigned b)
{
    printf("FAIL %s: %u vs %u\n", what, a, b);
    return 1;
}

int main(void)
{
    sidewiber_report_t r;
    uint8_t o[SIDEWIBER_REPORT_SIZE];

    /* buttons pass straight through, little endian, in report-bit order */
    memset(&r, 0, sizeof r);
    r.buttons = 0x0a5u;               /* bits 0,2,5,7 */
    r.x = 511u; r.y = 511u;
    input_filter_make_gamepad_snapshot(&r, o);
    if (o[0] != 0xa5u || o[1] != 0x00u) return fail("buttons", o[0] | (o[1] << 8), 0x0a5u);
    /* bits 8-9: reader order is Start (8), Mode (9). Report: Start, Mode with
     * BTN_MODE, or Select, Start (bits swapped) with BTN_SELECT. */
    r.buttons = 0x100u;               /* Start */
    input_filter_make_gamepad_snapshot(&r, o);
    {
        const unsigned want = SIDEWIBER_GAMEPAD_BUTTON10_SELECT ? 0x200u : 0x100u;
        if ((unsigned)(o[0] | (o[1] << 8)) != want) return fail("start", o[0] | (o[1] << 8), want);
    }
    r.buttons = 0x200u;               /* Mode */
    input_filter_make_gamepad_snapshot(&r, o);
    {
        const unsigned want = SIDEWIBER_GAMEPAD_BUTTON10_SELECT ? 0x100u : 0x200u;
        if ((unsigned)(o[0] | (o[1] << 8)) != want) return fail("mode", o[0] | (o[1] << 8), want);
    }
    r.buttons = 0x3ffu;               /* everything pressed stays everything */
    input_filter_make_gamepad_snapshot(&r, o);
    if ((o[0] | (o[1] << 8)) != 0x3ff) return fail("all buttons", o[0] | (o[1] << 8), 0x3ffu);
    if (o[6] != 0u || o[7] != 0u) return fail("unused bytes", o[6], o[7]);

#if SIDEWIBER_GAMEPAD_DPAD_HAT
    /* hat: 1 = up, clockwise to 8, 0 = centred; X/Y bytes constant zero */
    static const struct { uint16_t x, y; uint8_t hat; } cases[] = {
        { 511u, 511u, 0u }, { 511u, 0u, 1u }, { 1023u, 0u, 2u }, { 1023u, 511u, 3u },
        { 1023u, 1023u, 4u }, { 511u, 1023u, 5u }, { 0u, 1023u, 6u }, { 0u, 511u, 7u },
        { 0u, 0u, 8u },
    };
    for (unsigned i = 0u; i < sizeof cases / sizeof cases[0]; ++i) {
        r.x = cases[i].x; r.y = cases[i].y;
        input_filter_make_gamepad_snapshot(&r, o);
        if (o[8] != cases[i].hat) return fail("hat", o[8], cases[i].hat);
        if (o[2] | o[3] | o[4] | o[5]) return fail("X/Y bytes must be zero", o[2], o[4]);
    }
    printf("GamePad snapshot tests: PASS (hat mode: 9 directions, buttons, constant padding)\n");
#else
    /* axes: X/Y as 10-bit values, hat byte zero */
    static const uint16_t v[] = { 0u, 511u, 1023u };
    for (unsigned xi = 0u; xi < 3u; ++xi) {
        for (unsigned yi = 0u; yi < 3u; ++yi) {
            r.x = v[xi]; r.y = v[yi];
            input_filter_make_gamepad_snapshot(&r, o);
            if ((uint16_t)(o[2] | (o[3] << 8)) != v[xi]) return fail("x", o[2] | (o[3] << 8), v[xi]);
            if ((uint16_t)(o[4] | (o[5] << 8)) != v[yi]) return fail("y", o[4] | (o[5] << 8), v[yi]);
            if (o[8] != 0u) return fail("hat byte must be zero", o[8], 0u);
        }
    }
    printf("GamePad snapshot tests: PASS (axes mode: X/Y values, buttons, zero hat)\n");
#endif
    return 0;
}
