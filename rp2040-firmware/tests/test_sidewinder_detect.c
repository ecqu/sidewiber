#include "sidewinder_detect.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void fill_mode3(uint8_t *samples, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        samples[i] = (uint8_t)((i & 1u) ? 0x06u : 0x00u);
}

static void fill_mode1(uint8_t *samples, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        samples[i] = (uint8_t)(i & 1u);
}

static sidewinder_detection_t classify(uint8_t *normal, size_t n,
                                       uint8_t *ident, size_t m)
{
    sidewinder_detection_t result;
    memset(&result, 0, sizeof(result));
    assert(sidewinder_classify(normal, n, ident, m, &result));
    return result;
}

int main(void)
{
    uint8_t normal[80];
    uint8_t ident[64];
    sidewinder_detection_t d;

    fill_mode1(normal, 16u);
    fill_mode3(ident, 14u);
    d = classify(normal, 16u, ident, 14u);
    assert(d.profile == DEVICE_PROFILE_SIDEWINDER_FFP);
    assert(d.sample_mode == 3u && d.normal_bits == 48u);

    fill_mode1(ident, 12u); /* Static ID D1/D2 must not change normal mode. */
    d = classify(normal, 16u, ident, 12u);
    assert(d.profile == DEVICE_PROFILE_PRECISION_PRO);
    assert(d.sample_mode == 3u && d.normal_bits == 48u);
    assert(!sidewinder_classify(normal, 16u, NULL, 0u, &d));

    /* The alternate Precision Pro transport mode is 48 one-bit clocks. The
     * selected reader must follow this packet length, not ID-line transitions. */
    fill_mode1(normal, 48u);
    fill_mode1(ident, 10u);
    d = classify(normal, 48u, ident, 10u);
    assert(d.profile == DEVICE_PROFILE_PRECISION_PRO);
    assert(d.sample_mode == 1u && d.normal_bits == 48u);

    /* Necroware identifies Wheel directly by normal packet length. It does
     * not issue readID(): 11 samples mean 3-bit mode, 33 mean 1-bit mode. */
    fill_mode3(normal, 11u);
    d = classify(normal, 11u, NULL, 0u);
    assert(d.profile == DEVICE_PROFILE_SIDEWINDER_WHEEL);
    assert(d.sample_mode == 3u && d.normal_bits == 33u);
    assert(d.identification_samples == 0u);

    fill_mode1(normal, 33u);
    d = classify(normal, 33u, NULL, 0u);
    assert(d.profile == DEVICE_PROFILE_SIDEWINDER_WHEEL);
    assert(d.sample_mode == 1u && d.normal_bits == 33u);
    assert(d.identification_samples == 0u);

    fill_mode3(normal, 43u);
    fill_mode1(ident, 20u);
    d = classify(normal, 43u, ident, 20u);
    assert(d.profile == DEVICE_PROFILE_FREESTYLE_PRO);

    /* One GamePad is recognized directly from its five 3-bit triplets. Larger
     * packets require the ID exchange to infer transport mode and distinguish
     * the 45-bit three-pad chain from FreeStyle Pro. */
    fill_mode3(normal, 5u);
    d = classify(normal, 5u, NULL, 0u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 1u);
    assert(d.sample_mode == 3u && d.normal_bits == 15u);

    fill_mode1(normal, 15u);
    d = classify(normal, 15u, NULL, 0u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 1u);
    assert(d.sample_mode == 1u && d.normal_bits == 15u);

    /* If readID() returns no data, match Linux and infer bit width from the
     * normal packet. Non-ambiguous 30-bit chains can still be recognized.
     * This is the exact 10-triplet idle packet captured from two physical pads. */
    const uint8_t observed_two_pad_idle[10] = {
        7u, 7u, 7u, 7u, 3u, 7u, 7u, 7u, 7u, 3u
    };
    d = classify((uint8_t *)observed_two_pad_idle, 10u, NULL, 0u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 2u);
    assert(d.sample_mode == 3u && d.normal_bits == 30u);

    fill_mode1(normal, 30u);
    d = classify(normal, 30u, NULL, 0u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 2u);
    assert(d.sample_mode == 1u && d.normal_bits == 30u);

    /* Three/four three-bit pads without an ID reply: accepted when every pad's
     * parity holds, otherwise the length stays a FreeStyle Pro. */
    {
        static const uint8_t pad[5] = { 7u, 7u, 7u, 7u, 3u };
        for (unsigned pads = 3u; pads <= 4u; ++pads) {
            for (unsigned i = 0u; i < pads * 5u; ++i)
                normal[i] = pad[i % 5u];
            d = classify(normal, pads * 5u, NULL, 0u);
            assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == pads);
            assert(d.sample_mode == 3u && d.normal_bits == pads * 15u);
            normal[7] ^= 1u; /* break the second pad's parity */
            d = classify(normal, pads * 5u, NULL, 0u);
            assert(d.profile == DEVICE_PROFILE_FREESTYLE_PRO);
        }
    }

    fill_mode1(ident, 64u);
    d = classify(normal, 15u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 1u);

    fill_mode1(normal, 30u);
    fill_mode1(ident, 64u);
    d = classify(normal, 30u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 2u);

    fill_mode1(normal, 15u);
    fill_mode3(ident, 64u);
    d = classify(normal, 15u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 3u);
    fill_mode1(normal, 45u);
    fill_mode1(ident, 20u);
    d = classify(normal, 45u, ident, 20u);
    assert(d.profile == DEVICE_PROFILE_FREESTYLE_PRO);

    fill_mode1(normal, 20u);
    fill_mode3(ident, 64u);
    d = classify(normal, 20u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 4u);
    fill_mode1(normal, 60u);
    fill_mode1(ident, 20u);
    d = classify(normal, 60u, ident, 20u);
    assert(d.profile == DEVICE_PROFILE_FREESTYLE_PRO);

    /* Three-bit chain framing: each pad contributes five triplets. */
    fill_mode3(normal, 10u);
    fill_mode3(ident, 64u);
    d = classify(normal, 10u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 2u);
    assert(d.sample_mode == 3u && d.normal_bits == 30u);

    fill_mode3(normal, 15u);
    fill_mode3(ident, 64u);
    d = classify(normal, 15u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 3u);
    assert(d.sample_mode == 3u && d.normal_bits == 45u);

    fill_mode3(normal, 15u);
    fill_mode3(ident, 20u);
    d = classify(normal, 15u, ident, 20u);
    assert(d.profile == DEVICE_PROFILE_FREESTYLE_PRO);

    fill_mode3(normal, 20u);
    fill_mode3(ident, 64u);
    d = classify(normal, 20u, ident, 50u);
    assert(d.profile == DEVICE_PROFILE_GAMEPAD && d.gamepad_count == 4u);
    assert(d.sample_mode == 3u && d.normal_bits == 60u);

    assert(!sidewinder_classify(NULL, 0u, NULL, 0u, &d));
    assert(!sidewinder_classify(normal, 0u, NULL, 0u, &d));

    puts("SideWinder identification tests: PASS (profiles, chained GamePads and observed FFP/PP packet modes)");
    return 0;
}
