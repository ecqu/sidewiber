/* One to four GamePads in both transport modes, idle and with buttons held:
 * classified without an ID reply, decoded with each pad's own state. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "input_device.h"
#include "sidewinder_detect.h"

/* 15 report bits of one pad: d-pad bits 0-3 rest at 0, buttons 4-13 are
 * active low, bit 14 makes the number of ones even. */
static uint16_t pad_word(uint16_t pressed)
{
    uint16_t w = (uint16_t)((~pressed & 0x3ffu) << 4);
    unsigned ones = 0u;
    for (unsigned i = 0u; i < 14u; ++i)
        ones += (w >> i) & 1u;
    return (uint16_t)(w | ((ones & 1u) << 14));
}

int main(void)
{
    static const uint16_t held[4] = { 0x001u, 0x102u, 0x200u, 0x03cu };
    for (unsigned mode = 1u; mode <= 3u; mode += 2u) {
        for (unsigned pads = 1u; pads <= 4u; ++pads) {
            for (unsigned idle = 0u; idle < 2u; ++idle) {
                uint8_t s[60];
                size_t n = 0u;
                for (unsigned p = 0u; p < pads; ++p) {
                    const uint16_t w = pad_word(idle ? 0u : held[p]);
                    if (mode == 1u) {
                        /* D1/D2 rest high, as logged from the real pad */
                        for (unsigned i = 0u; i < 15u; ++i)
                            s[n++] = (uint8_t)(0x6u | ((w >> i) & 1u));
                    } else {
                        for (unsigned i = 0u; i < 5u; ++i)
                            s[n++] = (uint8_t)((w >> (i * 3u)) & 7u);
                    }
                }
                sidewinder_detection_t d;
                memset(&d, 0, sizeof d);
                assert(sidewinder_classify(s, n, NULL, 0u, &d));
                assert(d.profile == DEVICE_PROFILE_GAMEPAD);
                assert(d.gamepad_count == pads && d.sample_mode == mode);
                sidewiber_report_t reports[4];
                memset(reports, 0, sizeof reports);
                assert(input_device_decode_gamepad_chain_samples(s, n, d.sample_mode,
                                                                 d.gamepad_count, reports));
                for (unsigned p = 0u; p < pads; ++p)
                    assert(reports[p].buttons == (idle ? 0u : held[p]));
            }
        }
    }
    printf("GamePad chains: PASS (1-4 pads, one-bit and three-bit, idle and pressed, no ID needed)\n");
    return 0;
}
