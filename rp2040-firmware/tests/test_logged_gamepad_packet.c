/* Regression: the packet a GamePad actually sent after power-up on the
 * AUTO serial-diagnostic log (15 samples, data on D0 only, D1/D2 static):
 * raw3 = 111111111111110. It must classify as a single one-bit GamePad without
 * an ID packet, and validate (even parity) as an idle pad. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "input_device.h"
#include "sidewinder_detect.h"

int main(void)
{
    static const char *raw3 = "111111111111110";
    uint8_t samples[15];
    for (size_t i = 0u; i < 15u; ++i)
        samples[i] = (uint8_t)(raw3[i] - '0');

    /* D1/D2 never move, so the mode guess is one bit per clock. */
    assert(sidewinder_guess_sample_mode(samples, 15u) == 1u);

    sidewinder_detection_t d;
    memset(&d, 0, sizeof d);
    assert(sidewinder_classify(samples, 15u, NULL, 0u, &d));
    assert(d.profile == DEVICE_PROFILE_GAMEPAD);
    assert(d.sample_mode == 1u && d.gamepad_count == 1u && d.normal_bits == 15u);

    sidewiber_report_t reports[4];
    memset(reports, 0, sizeof reports);
    assert(input_device_decode_gamepad_chain_samples(samples, 15u, d.sample_mode,
                                                     d.gamepad_count, reports));
    assert(reports[0].buttons == 0u);         /* nothing pressed */
    assert(reports[0].x == 511u && reports[0].y == 511u);

    /* Two idle pads back to back are a two-pad chain, still without an ID. */
    uint8_t chain[30];
    memcpy(chain, samples, 15u);
    memcpy(chain + 15u, samples, 15u);
    assert(sidewinder_guess_sample_mode(chain, 30u) == 1u);
    memset(&d, 0, sizeof d);
    assert(sidewinder_classify(chain, 30u, NULL, 0u, &d));
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 2u && d.sample_mode == 1u);

    /* Second logged form: D1 drops together with D0 on the last clock
     * (raw3 = 777777777777774). Still one one-bit GamePad. */
    {
        static const char *raw = "777777777777774";
        uint8_t s[15];
        for (size_t i = 0u; i < 15u; ++i)
            s[i] = (uint8_t)(raw[i] - '0');
        assert(sidewinder_is_one_bit_gamepad_packet(s, 15u));
        memset(&d, 0, sizeof d);
        assert(sidewinder_classify(s, 15u, NULL, 0u, &d));
        assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.sample_mode == 1u && d.gamepad_count == 1u);
        memset(reports, 0, sizeof reports);
        assert(input_device_decode_gamepad_chain_samples(s, 15u, 1u, 1u, reports));
        assert(reports[0].buttons == 0u && reports[0].x == 511u && reports[0].y == 511u);
        s[5] ^= 2u;                          /* independent D1 data: not one-bit */
        assert(!sidewinder_is_one_bit_gamepad_packet(s, 15u));
    }

    printf("logged one-bit GamePad packet: PASS (classified without ID, valid idle, 1 and 2 pads)\n");
    return 0;
}
