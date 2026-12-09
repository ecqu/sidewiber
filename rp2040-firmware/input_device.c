#include "input_device.h"

static bool decode_ffp(uint64_t raw, volatile sidewiber_report_t *out)
{
    uint16_t buttons;

    if (!out) return false;

#ifdef FIRMWARE_SHIFT
    {
        bool shift = ((~raw) & 0x100u) != 0u;
        uint16_t low_buttons = (uint16_t)((~raw) & 0xffu);
        buttons = shift ? (uint16_t)(low_buttons << 8) : low_buttons;
    }
#else
    buttons = (uint16_t)(~(raw & 0x1ffu));
#endif

    out->buttons = buttons;
    out->x = (uint16_t)((raw >> 9) & 0x3ffu);
    out->y = (uint16_t)((raw >> 19) & 0x3ffu);
    out->throttle = (uint8_t)((raw >> 29) & 0x7fu);
    out->twist = (uint8_t)((raw >> 36) & 0x3fu);
    out->hat = (uint8_t)((raw >> 42) & 0x0fu);
    return true;
}

/* Reproduce the exact per-clock packing in adapt-ffb-joy's AVR
 * 3DProasm.S INT0_vect. This is NOT a contiguous 33-bit stream: each
 * triplet is deposited into a 7/8-bit-spaced position, with clocks 2 and 5
 * crossing a byte boundary. The original ISR starts with its write pointer
 * at ffp_packet[6] and works backwards through bytes 5..1.
 *
 * `samples` stores the chronological PIO triplets in bits [2:0], [5:3], ...
 * Each triplet is represented with the same bit significance as the AVR's
 * PINB[7:5] sample: triplet bit 2 is the first/highest data line.
 */
static void pack_wheel_samples(uint64_t samples, uint8_t packet[6])
{
    int ptr = 6;

    for (unsigned clock = 0; clock < 11u; ++clock) {
        uint8_t triplet = (uint8_t)((samples >> (clock * 3u)) & 0x07u);
        uint8_t value;

        switch (clock & 0x07u) {
        case 0:
            /* AVR I0case0: SWAP then LSR; store -X. */
            value = triplet;
            packet[--ptr] = value;
            break;

        case 1:
            /* AVR I0case1: two LSRs; OR into current byte. */
            packet[ptr] |= (uint8_t)(triplet << 3);
            break;

        case 2:
            /* AVR I0case2: two high bits in current byte, bit 2
             * crosses into bit 0 of the preceding byte. */
            packet[ptr] |= (uint8_t)((triplet & 0x03u) << 6);
            packet[--ptr] |= (uint8_t)(triplet >> 2);
            break;

        case 3:
            /* AVR I0case3 falls through four LSRs. */
            packet[ptr] |= (uint8_t)(triplet << 1);
            break;

        case 4:
            /* AVR I0case4: one LSR. */
            packet[ptr] |= (uint8_t)(triplet << 4);
            break;

        case 5:
            /* AVR I0case5: bit 0 goes to current bit 7; bits 2:1
             * cross into bits 1:0 of the preceding byte. */
            packet[ptr] |= (uint8_t)((triplet & 0x01u) << 7);
            packet[--ptr] |= (uint8_t)((triplet >> 1) & 0x03u);
            break;

        case 6:
            /* AVR I0case6 falls through three LSRs. */
            packet[ptr] |= (uint8_t)(triplet << 2);
            break;

        case 7:
            /* AVR I0case7: no LSR. */
            packet[ptr] |= (uint8_t)(triplet << 5);
            break;
        }
    }
}

static bool wheel_packet_parity_ok(const uint8_t packet[6])
{
    /* This is CheckFFPPkt(..., 11) from adapt-ffb-joy's 3DPro.c. */
    uint8_t x = (uint8_t)(packet[2] ^ packet[3] ^ packet[4] ^
                          packet[5] ^ packet[1]);
    x ^= (uint8_t)(x >> 4);
    x ^= (uint8_t)(x >> 2);
    x ^= (uint8_t)(x >> 1);
    return (x & 1u) != 0u;
}

bool input_device_decode_wheel_samples(uint64_t samples,
                                       volatile sidewiber_report_t *out)
{
    uint8_t packet[6] = {0};

    if (!out)
        return false;

    /* A disconnected or unpowered Wheel leaves the data lines idle: every
     * sample reads the same level. The all-ones frame has odd parity (33
     * bits), so the parity check alone accepts it and reports phantom
     * buttons/axes. No real Wheel state is all ones or all zeros. */
    if ((samples & 0x1ffffffffull) == 0x1ffffffffull ||
        (samples & 0x1ffffffffull) == 0u)
        return false;

    pack_wheel_samples(samples, packet);
    if (!wheel_packet_parity_ok(packet))
        return false;

    /* Wheel-specific mapping from the user's adapt-ffb-joy v6 source.
     * Y is the accelerator pedal and Rz carries the independent brake pedal.
     * The current Sidewiber HID descriptor already exposes Y and Rz. */
    /* Keep all ten bits produced by the original v6 mapping. The upper two
     * bits are part of the controller's packed button/status field. */
    out->buttons = (uint16_t)((((uint16_t)packet[2] << 2) |
                               (uint16_t)(packet[3] >> 6)) ^ 0x00ffu);
    out->x = (uint16_t)(((uint16_t)(packet[4] & 0x03u) << 8) | packet[5]);
    out->y = (uint16_t)((uint16_t)(packet[4] & 0xfcu) << 2);
    /* Brake polarity must match the accelerator axis. The AVR v6 mapping
     * inverted this 6-bit field (63 - raw), which made the pedals move in
     * opposite directions. Preserve the native Wheel value instead. */
    out->twist = (uint8_t)(packet[3] & 0x3fu);
    out->throttle = 0u;
    out->hat = 0u;
    return true;
}


bool input_device_decode_ffp_samples(const uint8_t *samples,
                                     size_t sample_count,
                                     volatile sidewiber_report_t *out)
{
    uint64_t raw = 0u;

    if (!samples || sample_count != 16u || !out)
        return false;

    /* The existing read_joystick.pio shifts each 3-bit sample into a
     * 24-bit word from MSB toward LSB. The two FIFO words are subsequently
     * combined as (second << 16) | (first >> 8), which places chronological
     * sample 0 in raw bits 0..2 and sample 15 in bits 45..47. */
    for (size_t i = 0u; i < 16u; ++i)
        raw |= (uint64_t)(samples[i] & 0x07u) << (i * 3u);

    return decode_ffp(raw, out);
}


bool input_device_validate_ffp_raw(uint64_t raw)
{
    uint8_t parity = 0u;
    for (unsigned bit = 0u; bit < 48u; ++bit)
        parity ^= (uint8_t)((raw >> bit) & 1u);
    /* Linux sidewinder.c accepts FFP/Precision Pro reports only when the
     * 48-bit parity is odd and the four-bit hat code is at most eight. */
    return parity == 1u && ((raw >> 42u) & 0x0fu) <= 8u;
}

bool input_device_validate_ffp_samples(const uint8_t *samples,
                                       size_t sample_count)
{
    uint64_t raw = 0u;

    if (!samples || sample_count != 16u)
        return false;

    for (size_t i = 0u; i < 16u; ++i)
        raw |= (uint64_t)(samples[i] & 0x07u) << (i * 3u);

    return input_device_validate_ffp_raw(raw);
}


static uint8_t parity48(uint64_t value)
{
    uint8_t parity = 0u;
    for (unsigned bit = 0u; bit < 48u; ++bit)
        parity ^= (uint8_t)((value >> bit) & 1u);
    return parity;
}

bool input_device_decode_precision_samples(const uint8_t *samples,
                                           size_t sample_count,
                                           volatile sidewiber_report_t *out)
{
    uint64_t raw = 0u;

    if (!samples || !out || (sample_count != 16u && sample_count != 48u))
        return false;

    if (sample_count == 16u) {
        for (size_t i = 0u; i < 16u; ++i)
            raw |= (uint64_t)(samples[i] & 0x07u) << (i * 3u);
    } else {
        for (size_t i = 0u; i < 48u; ++i)
            raw |= (uint64_t)(samples[i] & 0x01u) << i;
    }

    /* Necroware's Precision Pro decoder shares the FFP state bit layout and
     * accepts the packet when the 48-bit parity is odd. */
    if (parity48(raw) != 1u || ((raw >> 42u) & 0x0fu) > 8u)
        return false;

    return decode_ffp(raw, out);
}

static uint8_t gamepad_get_bit(const uint8_t *samples, size_t bit,
                               uint8_t sample_mode)
{
    const size_t sample = bit / sample_mode;
    const uint8_t lane = (uint8_t)(bit % sample_mode);
    return (uint8_t)((samples[sample] >> lane) & 1u);
}

bool input_device_decode_gamepad_samples(const uint8_t *samples,
                                         size_t sample_count,
                                         volatile sidewiber_report_t *out)
{
    uint8_t checksum = 0u;
    uint16_t buttons = 0u;
    uint8_t sample_mode;
    int32_t x_code;
    int32_t y_code;

    if (!samples || !out)
        return false;

    /* Linux sidewinder.c stores one three-bit triplet per clock. The classic
     * GamePad is 15 data bits: normally five triplets, not fifteen clocks.
     * Retain the old 15x1 representation as a compatibility path. */
    if (sample_count == 5u)
        sample_mode = 3u;
    else if (sample_count == 15u)
        sample_mode = 1u;
    else
        return false;

    for (size_t bit = 0u; bit < 15u; ++bit)
        checksum ^= gamepad_get_bit(samples, bit, sample_mode);
    if (checksum != 0u)
        return false;

    for (unsigned button = 0u; button < 10u; ++button)
        buttons |= (uint16_t)((~gamepad_get_bit(samples, button + 4u,
                                                sample_mode)) & 1u) << button;

    x_code = 1 + (int32_t)gamepad_get_bit(samples, 3u, sample_mode) -
                 (int32_t)gamepad_get_bit(samples, 2u, sample_mode);
    y_code = 1 + (int32_t)gamepad_get_bit(samples, 0u, sample_mode) -
                 (int32_t)gamepad_get_bit(samples, 1u, sample_mode);

    out->buttons = buttons;
    out->x = (uint16_t)((x_code * 1023) / 2);
    out->y = (uint16_t)((y_code * 1023) / 2);
    out->twist = 0u;
    out->throttle = 0u;
    out->hat = 0u;
    return true;
}

bool input_device_decode_gamepad_chain_samples(
    const uint8_t *samples, size_t sample_count, uint8_t sample_mode,
    uint8_t gamepad_count, volatile sidewiber_report_t *out_reports)
{
    sidewiber_report_t decoded[4] = {{0}};
    size_t samples_per_gamepad;

    if (!samples || !out_reports || gamepad_count < 1u || gamepad_count > 4u)
        return false;
    if (sample_mode == 3u)
        samples_per_gamepad = 5u;
    else if (sample_mode == 1u)
        samples_per_gamepad = 15u;
    else
        return false;
    if (sample_count != samples_per_gamepad * gamepad_count)
        return false;

    /* Linux sidewinder.c validates parity separately for each 15-bit pad
     * slice, then reports that slice to its own input_dev. Do the same here. */
    for (uint8_t pad = 0u; pad < gamepad_count; ++pad) {
        if (!input_device_decode_gamepad_samples(
                samples + ((size_t)pad * samples_per_gamepad),
                samples_per_gamepad, &decoded[pad]))
            return false;
    }

    /* Avoid publishing a partly updated chain when one pad has bad parity. */
    for (uint8_t pad = 0u; pad < gamepad_count; ++pad) {
        out_reports[pad].buttons = decoded[pad].buttons;
        out_reports[pad].x = decoded[pad].x;
        out_reports[pad].y = decoded[pad].y;
        out_reports[pad].twist = decoded[pad].twist;
        out_reports[pad].throttle = decoded[pad].throttle;
        out_reports[pad].hat = decoded[pad].hat;
    }
    return true;
}

bool input_device_decode_raw(device_profile_t profile,
                             uint64_t raw,
                             volatile sidewiber_report_t *out)
{
    if (!out) return false;

    switch (profile) {
        case DEVICE_PROFILE_SIDEWINDER_FFP:
        case DEVICE_PROFILE_PRECISION_PRO:
            return decode_ffp(raw, out);

        case DEVICE_PROFILE_UNKNOWN:
        case DEVICE_PROFILE_SIDEWINDER_WHEEL:
        case DEVICE_PROFILE_GAMEPAD:
        default:
            /* Never interpret another device's packet as an FFP packet. */
            return false;
    }
}


bool input_device_decode_wheel_fifo_words(uint32_t first_word,
                                          uint32_t tail_word,
                                          volatile sidewiber_report_t *out)
{
    uint64_t samples = (uint64_t)(first_word >> 8) |
                       ((uint64_t)(tail_word >> 23) << 24);
    return input_device_decode_wheel_samples(samples, out);
}
