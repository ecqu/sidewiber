#include "sidewinder_detect.h"

#include <string.h>

uint8_t sidewinder_guess_sample_mode(const uint8_t *samples, size_t count)
{
    uint8_t transitions = 0u;

    if (!samples || count < 2u)
        return 1u;

    for (size_t i = 1u; i < count; ++i)
        transitions |= (uint8_t)((samples[i - 1u] ^ samples[i]) & 0x06u);

    return transitions ? 3u : 1u;
}

bool sidewinder_is_one_bit_gamepad_packet(const uint8_t *samples, size_t count)
{
    if (!samples || (count != 15u && count != 30u && count != 45u && count != 60u))
        return false;

    /* A one-bit packet carries data on D0 only. D1 and D2 may rest at either
     * level, and have been seen to drop together with D0 on the last clock; what
     * they cannot do is carry bits of their own. */
    for (unsigned line = 1u; line <= 2u; ++line) {
        bool constant = true;
        bool follows_d0 = true;
        for (size_t i = 0u; i < count; ++i) {
            const uint8_t bit = (uint8_t)((samples[i] >> line) & 1u);
            if (bit != ((samples[0] >> line) & 1u))
                constant = false;
            if (bit != (samples[i] & 1u))
                follows_d0 = false;
        }
        if (!constant && !follows_d0)
            return false;
    }
    return true;
}

bool sidewinder_is_three_bit_gamepad_chain(const uint8_t *samples, size_t count)
{
    /* Three or four pads in three-bit mode: five triplets per pad. */
    if (!samples || (count != 15u && count != 20u) ||
        sidewinder_is_one_bit_gamepad_packet(samples, count))
        return false;

    /* Every pad's 15 bits carry their own parity (even number of ones). */
    for (size_t pad = 0u; pad < count / 5u; ++pad) {
        unsigned ones = 0u;
        for (size_t i = 0u; i < 5u; ++i) {
            const uint8_t triplet = samples[pad * 5u + i];
            ones += (triplet & 1u) + ((triplet >> 1) & 1u) + ((triplet >> 2) & 1u);
        }
        if (ones & 1u)
            return false;
    }
    return true;
}

bool sidewinder_classify(const uint8_t *normal_samples,
                         size_t normal_count,
                         const uint8_t *ident_samples,
                         size_t ident_count,
                         sidewinder_detection_t *result)
{
    uint8_t mode;
    uint16_t data_bits;
    device_profile_t profile = DEVICE_PROFILE_UNKNOWN;
    uint8_t gamepads = 0u;

    if (!normal_samples || !result || normal_count == 0u || normal_count > 255u)
        return false;

    /* Necroware's Sidewinder::guessModel() identifies the FFB Wheel directly
     * from the normal packet length. Unlike FFP/Precision Pro, the Wheel does
     * not perform readID(): 11 samples are 3-bit mode and 33 samples are
     * 1-bit mode. Do this before consulting identification samples so a Wheel
     * is never sent into an ID query that it does not answer. */
    if (normal_count == 11u || normal_count == 33u) {
        result->profile = DEVICE_PROFILE_SIDEWINDER_WHEEL;
        result->sample_mode = (normal_count == 11u) ? 3u : 1u;
        result->gamepad_count = 0u;
        result->normal_bits = 33u;
        result->identification_samples = 0u;
        return true;
    }

    /* GamePad chains that identify themselves without an ID packet: one to four
     * pads in one-bit mode (data on D0 only; no other SideWinder sends such a
     * packet of these lengths), and three or four pads in three-bit mode (every
     * pad's parity must hold; a FreeStyle Pro also sends 15 samples, but it is
     * not supported here). Linux tells these apart with the ID reply, which a
     * one-bit GamePad does not give. */
    if (!ident_samples || ident_count == 0u) {
        const bool one_bit =
            sidewinder_is_one_bit_gamepad_packet(normal_samples, normal_count);
        if (one_bit || sidewinder_is_three_bit_gamepad_chain(normal_samples, normal_count)) {
            result->profile = DEVICE_PROFILE_GAMEPAD;
            result->sample_mode = one_bit ? 1u : 3u;
            result->gamepad_count = (uint8_t)(normal_count / (one_bit ? 15u : 5u));
            result->normal_bits = (uint16_t)(result->gamepad_count * 15u);
            result->identification_samples = 0u;
            return true;
        }
    }

    /* The original GamePad's 15-bit report is five 3-line triplets in
     * Necroware/Linux capture format. A 15-sample one-bit capture is also
     * accepted for compatibility with existing synthetic/alternate captures.
     * This must precede the ambiguous 45-sample FreeStyle/GamePad cases. */
    if (normal_count == 5u) {
        result->profile = DEVICE_PROFILE_GAMEPAD;
        result->sample_mode = 3u;
        result->gamepad_count = 1u;
        result->normal_bits = 15u;
        result->identification_samples = (uint16_t)ident_count;
        return true;
    }

    /* Precision Pro and FFB Pro expose their transport mode directly in the
     * normal packet length, exactly as Necroware's guessModel()/decoder does:
     * 16 samples are three data bits per clock; 48 samples are one bit per
     * clock. Do not infer this from transitions in the ID reply: those data
     * bits can be static on a valid controller and selecting the wrong mode
     * would start a 48-sample reader against a 16-sample device (or vice versa).
     * Use ID-line transitions when available and Linux's normal-packet
     * fallback when the ID transaction yields no samples. */
    if (normal_count == 16u)
        mode = 3u;
    else if (normal_count == 48u)
        mode = 1u;
    else {
        mode = 1u;
        if (ident_samples && ident_count) {
            /* Linux sw_connect() normally determines transport width from
             * readID()'s D1/D2 transitions. */
            mode = (uint8_t)(mode | sidewinder_guess_sample_mode(ident_samples,
                                                                  ident_count));
        } else {
            /* Match Linux's readID-failed fallback: retry/inspect the normal
             * packet for D1/D2 transitions. GamePad chains were handled above. */
            mode = (uint8_t)(mode | sidewinder_guess_sample_mode(normal_samples,
                                                                 normal_count));
        }
    }

    data_bits = (uint16_t)(normal_count * mode);

    switch (data_bits) {
        case 31u:
        case 33u:
            profile = DEVICE_PROFILE_SIDEWINDER_WHEEL;
            break;

        case 43u:
            profile = DEVICE_PROFILE_FREESTYLE_PRO;
            break;

        case 48u:
            /* SideWinder FFB Pro and Precision Pro share a 48-bit report.
             * A non-empty ID packet is required; a missing ID response must
             * not silently turn an FFP into a Precision Pro. */
            if (ident_count == 0u)
                return false;
            profile = (ident_count == 14u) ?
                DEVICE_PROFILE_SIDEWINDER_FFP : DEVICE_PROFILE_PRECISION_PRO;
            break;

        case 15u:
            profile = DEVICE_PROFILE_GAMEPAD;
            gamepads = 1u;
            break;

        case 30u:
            profile = DEVICE_PROFILE_GAMEPAD;
            gamepads = 2u;
            break;

        case 45u:
            if (ident_count <= 40u) {
                profile = DEVICE_PROFILE_FREESTYLE_PRO;
            } else {
                profile = DEVICE_PROFILE_GAMEPAD;
                gamepads = 3u;
            }
            break;

        case 60u:
            if (ident_count <= 40u) {
                profile = DEVICE_PROFILE_FREESTYLE_PRO;
            } else {
                profile = DEVICE_PROFILE_GAMEPAD;
                gamepads = 4u;
            }
            break;

        default:
            return false;
    }

    result->profile = profile;
    result->sample_mode = mode;
    result->gamepad_count = gamepads;
    result->normal_bits = data_bits;
    result->identification_samples = (uint16_t)ident_count;
    return true;
}
