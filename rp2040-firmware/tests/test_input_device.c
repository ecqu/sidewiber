#include "device_profile.h"
#include "input_device.h"
#include "input_filter.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t next_pattern(uint64_t *state)
{
    /* Deterministic xorshift64* test data; no platform RNG dependency. */
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * UINT64_C(2685821657736338717);
}

static void check_one(uint64_t raw)
{
    volatile sidewiber_report_t got = {0};
    uint16_t expected_buttons;

#ifdef FIRMWARE_SHIFT
    {
        bool shift = ((~raw) & UINT64_C(0x100)) != 0u;
        uint16_t low = (uint16_t)((~raw) & UINT64_C(0xff));
        expected_buttons = shift ? (uint16_t)(low << 8) : low;
    }
#else
    expected_buttons = (uint16_t)(~(raw & UINT64_C(0x1ff)));
#endif

    assert(input_device_decode_raw(DEVICE_PROFILE_SIDEWINDER_FFP, raw, &got));
    assert(got.buttons == expected_buttons);
    assert(got.x == (uint16_t)((raw >> 9) & 0x3ffu));
    assert(got.y == (uint16_t)((raw >> 19) & 0x3ffu));
    assert(got.throttle == (uint8_t)((raw >> 29) & 0x7fu));
    assert(got.twist == (uint8_t)((raw >> 36) & 0x3fu));
    assert(got.hat == (uint8_t)((raw >> 42) & 0x0fu));
}


static uint8_t parity8(uint8_t v)
{
    v ^= (uint8_t)(v >> 4);
    v ^= (uint8_t)(v >> 2);
    v ^= (uint8_t)(v >> 1);
    return (uint8_t)(v & 1u);
}

/* Inverse of the original AVR 3DProasm.S 11-clock packet packing.
 * The table deliberately reflects its 8-clock repeating branch pattern. */
static uint64_t wheel_packet_to_samples(const uint8_t packet[6])
{
    uint8_t triplets[11];

    triplets[0]  = (uint8_t)(packet[5] & 0x07u);
    triplets[1]  = (uint8_t)((packet[5] >> 3) & 0x07u);
    triplets[2]  = (uint8_t)(((packet[5] >> 6) & 0x03u) |
                             ((packet[4] & 0x01u) << 2));
    triplets[3]  = (uint8_t)((packet[4] >> 1) & 0x07u);
    triplets[4]  = (uint8_t)((packet[4] >> 4) & 0x07u);
    triplets[5]  = (uint8_t)(((packet[4] >> 7) & 0x01u) |
                             ((packet[3] & 0x03u) << 1));
    triplets[6]  = (uint8_t)((packet[3] >> 2) & 0x07u);
    triplets[7]  = (uint8_t)((packet[3] >> 5) & 0x07u);
    triplets[8]  = (uint8_t)(packet[2] & 0x07u);
    triplets[9]  = (uint8_t)((packet[2] >> 3) & 0x07u);
    triplets[10] = (uint8_t)(((packet[2] >> 6) & 0x03u) |
                             ((packet[1] & 0x01u) << 2));

    uint64_t samples = 0u;
    for (unsigned clock = 0; clock < 11u; ++clock)
        samples |= (uint64_t)triplets[clock] << (clock * 3u);
    return samples;
}

static void check_wheel_decoder(void)
{
    {
        /* Idle/floating data lines: all-ones passes parity but is not a frame. */
        sidewiber_report_t idle;
        assert(!input_device_decode_wheel_samples(0x1ffffffffull, &idle));
        assert(!input_device_decode_wheel_samples(0u, &idle));
        assert(!input_device_decode_wheel_fifo_words(0xffffff00u, 0xff800000u, &idle));
    }
    uint64_t state = UINT64_C(0xd1b54a32d192ed03);

    /* Brake is reported in native polarity, not inverted as in adapt-ffb-joy
     * v6: raw 0 stays 0, and raw 63 stays 63. */
    for (uint8_t brake_raw = 0u; brake_raw <= 63u; brake_raw += 63u) {
        uint8_t packet[6] = {0};
        packet[2] = 0x00u;
        packet[3] = brake_raw;
        packet[1] = (uint8_t)(1u ^ parity8((uint8_t)(packet[2] ^ packet[3] ^ packet[4] ^ packet[5])));
        volatile sidewiber_report_t got = {0};
        uint64_t samples = wheel_packet_to_samples(packet);
        assert(input_device_decode_wheel_samples(samples, &got));
        assert(got.twist == brake_raw);
    }

    for (unsigned i = 0; i < 100000u; ++i) {
        uint8_t packet[6] = {0};
        packet[2] = (uint8_t)next_pattern(&state);
        packet[3] = (uint8_t)next_pattern(&state);
        packet[4] = (uint8_t)next_pattern(&state);
        packet[5] = (uint8_t)next_pattern(&state);
        packet[1] = (parity8((uint8_t)(packet[2] ^ packet[3] ^
                                       packet[4] ^ packet[5])) == 0u) ? 1u : 0u;

        volatile sidewiber_report_t got = {0};
        uint64_t samples = wheel_packet_to_samples(packet);
        uint32_t fifo_first = (uint32_t)(samples & UINT64_C(0x00ffffff)) << 8;
        uint32_t fifo_tail = (uint32_t)((samples >> 24) & UINT64_C(0x1ff)) << 23;
        assert(input_device_decode_wheel_samples(samples, &got));
        assert(input_device_decode_wheel_fifo_words(fifo_first, fifo_tail, &got));
        assert(got.buttons == (uint16_t)((((uint16_t)packet[2] << 2) |
                                             (uint16_t)(packet[3] >> 6)) ^ 0x00ffu));
        assert(got.x == (uint16_t)(((uint16_t)(packet[4] & 0x03u) << 8) | packet[5]));
        assert(got.y == (uint16_t)((uint16_t)(packet[4] & 0xfcu) << 2));
        assert(got.twist == (uint8_t)(packet[3] & 0x3fu));
        assert(got.throttle == 0u);
        assert(got.hat == 0u);

        /* One flipped payload bit must fail parity and leave output untouched. */
        packet[2] ^= 0x01u;
        got.x = 0x155u;
        uint64_t bad_samples = wheel_packet_to_samples(packet);
        uint32_t bad_first = (uint32_t)(bad_samples & UINT64_C(0x00ffffff)) << 8;
        uint32_t bad_tail = (uint32_t)((bad_samples >> 24) & UINT64_C(0x1ff)) << 23;
        assert(!input_device_decode_wheel_fifo_words(bad_first, bad_tail, &got));
        assert(got.x == 0x155u);
    }
}


static void check_precision_decoder(void)
{
    uint8_t samples3[16] = {0};
    uint8_t samples1[48] = {0};
    uint64_t raw = 0u; /* legal centred hat; parity bit is added below */
    volatile sidewiber_report_t got3 = {0};
    volatile sidewiber_report_t got1 = {0};

    raw |= UINT64_C(512) << 9;       /* X */
    raw |= UINT64_C(700) << 19;      /* Y */
    raw |= UINT64_C(21) << 29;       /* Slider */
    raw |= UINT64_C(37) << 36;       /* Z */
    raw |= UINT64_C(3) << 42;        /* Hat */
    /* Restore odd parity after adding test axes/buttons. */
    unsigned parity = 0u;
    for (unsigned bit = 0u; bit < 48u; ++bit)
        parity ^= (unsigned)((raw >> bit) & 1u);
    if (!parity)
        raw |= UINT64_C(1) << 47;

    for (unsigned i = 0u; i < 16u; ++i)
        samples3[i] = (uint8_t)((raw >> (i * 3u)) & 0x07u);
    for (unsigned i = 0u; i < 48u; ++i)
        samples1[i] = (uint8_t)((raw >> i) & 0x01u);

    assert(input_device_decode_precision_samples(samples3, 16u, &got3));
    assert(input_device_decode_precision_samples(samples1, 48u, &got1));
    assert(got3.x == 512u && got1.x == got3.x);
    assert(got3.y == 700u && got1.y == got3.y);
    assert(got3.throttle == 21u && got1.throttle == got3.throttle);
    assert(got3.twist == 37u && got1.twist == got3.twist);
    assert(got3.hat == 3u && got1.hat == got3.hat);

    samples1[0] ^= 1u;
    assert(!input_device_decode_precision_samples(samples1, 48u, &got1));
    assert(!input_device_decode_precision_samples(samples3, 15u, &got3));
}

static size_t make_gamepad_samples(uint16_t buttons, uint16_t x, uint16_t y,
                                   uint8_t sample_mode, uint8_t *samples)
{
    uint8_t bits[15];
    unsigned parity = 0u;

    /* Linux SideWinder layout: Y pair, X pair, ten active-low buttons,
     * then the even-parity bit. Axis directions are digital endpoints. */
    bits[0] = 1u;
    bits[1] = 1u;
    if (y == 0u) {
        bits[0] = 0u;
        bits[1] = 1u;
    } else if (y == 1023u) {
        bits[0] = 1u;
        bits[1] = 0u;
    }

    if (x == 0u) bits[2] = 1u, bits[3] = 0u;
    else if (x == 1023u) bits[2] = 0u, bits[3] = 1u;
    else bits[2] = 1u, bits[3] = 1u;

    for (unsigned button = 0u; button < 10u; ++button)
        bits[4u + button] = (uint8_t)(((buttons >> button) & 1u) ? 0u : 1u);
    for (unsigned bit = 0u; bit < 14u; ++bit)
        parity ^= bits[bit];
    bits[14] = (uint8_t)parity;

    if (sample_mode == 3u) {
        memset(samples, 0, 5u);
        for (unsigned bit = 0u; bit < 15u; ++bit)
            samples[bit / 3u] |= (uint8_t)(bits[bit] << (bit % 3u));
        return 5u;
    }

    for (unsigned bit = 0u; bit < 15u; ++bit)
        samples[bit] = bits[bit];
    return 15u;
}

static void check_gamepad_decoder(void)
{
    uint8_t samples[5] = {0};
    volatile sidewiber_report_t got = {0};
    make_gamepad_samples(1u << 1, 511u, 511u, 3u, samples);

    assert(input_device_decode_gamepad_samples(samples, 5u, &got));
    assert(got.buttons == (1u << 1));
    assert(got.x == 511u && got.y == 511u);
    assert(got.twist == 0u && got.throttle == 0u && got.hat == 0u);

    samples[4] ^= 0x04u;
    assert(!input_device_decode_gamepad_samples(samples, 5u, &got));
    assert(!input_device_decode_gamepad_samples(samples, 30u, &got));
}

static void check_gamepad_chain_decoder(void)
{
    /* Real two-controller idle capture from the two-GamePad chain serial log:
     * each five-triplet slice is 77773 and has valid even parity. */
    const uint8_t observed_two_pad_idle[10] = {
        7u, 7u, 7u, 7u, 3u, 7u, 7u, 7u, 7u, 3u
    };
    sidewiber_report_t observed_reports[4] = {{0}};
    assert(input_device_decode_gamepad_chain_samples(
        observed_two_pad_idle, 10u, 3u, 2u, observed_reports));
    assert(observed_reports[0].buttons == 0u && observed_reports[1].buttons == 0u);
    assert(observed_reports[0].x == 511u && observed_reports[0].y == 511u);
    assert(observed_reports[1].x == 511u && observed_reports[1].y == 511u);

    uint8_t chain3[20] = {0};
    const uint16_t buttons[4] = {0x007u, 0x200u, 0x080u, 0x155u};
    const uint16_t xs[4] = {511u, 0u, 1023u, 511u};
    const uint16_t ys[4] = {511u, 1023u, 0u, 511u};
    sidewiber_report_t reports3[4] = {{0}};

    for (unsigned pad = 0u; pad < 4u; ++pad)
        assert(make_gamepad_samples(buttons[pad], xs[pad], ys[pad], 3u,
                                    chain3 + pad * 5u) == 5u);

    assert(input_device_decode_gamepad_chain_samples(chain3, 20u, 3u, 4u,
                                                      reports3));
    for (unsigned pad = 0u; pad < 4u; ++pad) {
        assert(reports3[pad].buttons == buttons[pad]);
        assert(reports3[pad].x == xs[pad]);
        assert(reports3[pad].y == ys[pad]);
    }

    /* The alternate 1-bit representation must also split on 15-bit bounds. */
    {
        uint8_t chain1[30] = {0};
        sidewiber_report_t reports1[4] = {{0}};
        make_gamepad_samples(0x000u, 1023u, 511u, 1u, chain1);
        make_gamepad_samples(0x155u, 0u, 1023u, 1u, chain1 + 15u);
        assert(input_device_decode_gamepad_chain_samples(chain1, 30u, 1u, 2u,
                                                          reports1));
        assert(reports1[0].buttons == 0u && reports1[0].x == 1023u &&
               reports1[0].y == 511u);
        assert(reports1[1].buttons == 0x155u && reports1[1].x == 0u &&
               reports1[1].y == 1023u);
    }

    /* One pad's bad parity rejects the entire chain without partially
     * overwriting any of the four previously published reports. */
    for (unsigned pad = 0u; pad < 4u; ++pad) {
        reports3[pad].buttons = (uint16_t)(0xa500u + pad);
        reports3[pad].x = (uint16_t)(0x100u + pad);
        reports3[pad].y = (uint16_t)(0x200u + pad);
    }
    chain3[10] ^= 0x01u; /* first bit of pad 3: parity error in that slice */
    assert(!input_device_decode_gamepad_chain_samples(chain3, 20u, 3u, 4u,
                                                       reports3));
    for (unsigned pad = 0u; pad < 4u; ++pad) {
        assert(reports3[pad].buttons == (uint16_t)(0xa500u + pad));
        assert(reports3[pad].x == (uint16_t)(0x100u + pad));
        assert(reports3[pad].y == (uint16_t)(0x200u + pad));
    }

    assert(!input_device_decode_gamepad_chain_samples(chain3, 19u, 3u, 4u,
                                                       reports3));
    assert(!input_device_decode_gamepad_chain_samples(chain3, 20u, 3u, 0u,
                                                       reports3));
}

int main(void)
{
    volatile sidewiber_report_t report = {0};
    uint64_t state = UINT64_C(0x9e3779b97f4a7c15);

    device_profile_init();
    assert(device_profile_get() == DEVICE_PROFILE_UNKNOWN);
    assert(device_profile_set(DEVICE_PROFILE_SIDEWINDER_FFP));

    for (unsigned i = 0; i < 100000u; ++i)
        check_one(next_pattern(&state));

    /* Identification must not select the FFB Pro backend from a 48-bit
     * candidate unless the native parity and hat fields are valid. */
    {
        uint8_t samples[16] = {0};
        samples[15] = 0x04u; /* bit 47 makes total parity odd */
        assert(input_device_validate_ffp_samples(samples, 16u));
        samples[15] = 0u;
        assert(!input_device_validate_ffp_samples(samples, 16u));
        samples[14] = 0x01u; /* hat bit 42 */
        samples[15] = 0x05u; /* bits 45 and 47: odd parity, hat value 9 */
        assert(!input_device_validate_ffp_samples(samples, 16u));
        assert(!input_device_validate_ffp_samples(samples, 15u));
    }

    /* Generic PIO capture samples must reconstruct the same 48-bit window
     * as the known-good fixed FFP reader. */
    for (unsigned i = 0u; i < 10000u; ++i) {
        uint64_t raw = next_pattern(&state) & UINT64_C(0x0000ffffffffffff);
        uint8_t samples[16];
        volatile sidewiber_report_t from_raw = {0};
        volatile sidewiber_report_t from_samples = {0};
        for (unsigned n = 0u; n < 16u; ++n)
            samples[n] = (uint8_t)((raw >> (n * 3u)) & 0x07u);
        assert(input_device_decode_raw(DEVICE_PROFILE_SIDEWINDER_FFP, raw, &from_raw));
        assert(input_device_decode_ffp_samples(samples, 16u, &from_samples));
        assert(from_samples.buttons == from_raw.buttons);
        assert(from_samples.x == from_raw.x);
        assert(from_samples.y == from_raw.y);
        assert(from_samples.throttle == from_raw.throttle);
        assert(from_samples.twist == from_raw.twist);
        assert(from_samples.hat == from_raw.hat);
    }
    check_wheel_decoder();
    check_precision_decoder();
    check_gamepad_decoder();
    check_gamepad_chain_decoder();

    {
        sidewiber_report_t wheel_report = { .buttons = 0u, .x = 512u,
            .y = 700u, .twist = 37u, .throttle = 0u, .hat = 0u };
        uint8_t snapshot[SIDEWIBER_REPORT_SIZE] = {0};
        input_filter_reset();
        input_filter_make_snapshot_for_profile(&wheel_report, snapshot,
                                                 DEVICE_PROFILE_SIDEWINDER_WHEEL);
        assert(snapshot[6] == 37u); /* Wheel brake remains linear 0..63. */
        input_filter_make_snapshot_for_profile(&wheel_report, snapshot,
                                                 DEVICE_PROFILE_SIDEWINDER_FFP);
        assert(snapshot[6] == 32u); /* FFP's existing Z LUT remains in place. */
    }

    report.x = 0x1234u;
    assert(device_profile_set(DEVICE_PROFILE_SIDEWINDER_WHEEL));
    assert(!input_device_decode_raw(device_profile_get(), UINT64_C(0x123456789abc), &report));
    assert(report.x == 0x1234u); /* unsupported input cannot corrupt snapshot */

    assert(device_profile_set(DEVICE_PROFILE_PRECISION_PRO));
    assert(input_device_decode_raw(device_profile_get(), UINT64_C(1) << 47u,
                                   &report));
    assert(device_profile_set(DEVICE_PROFILE_GAMEPAD));
    assert(!input_device_decode_raw(device_profile_get(), 0u, &report));
    assert(device_profile_set(DEVICE_PROFILE_FREESTYLE_PRO));
    assert(!input_device_decode_raw(device_profile_get(), 0u, &report));

    puts("input-device tests: PASS (FFP, Precision Pro 1/3-bit, GamePad chains 1-4 pads, 100000 Wheel packets)");
    return 0;
}
