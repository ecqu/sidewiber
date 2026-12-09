/*
 * Copyright 2013 Saku Kekkonen
 * Copyright 2023 Ed Wilkinson
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

/* SideWinder Force Feedback Wheel MIDI backend.
 *
 * Periodic waveform handling is ported from the user's adapt-ffb-joy Wheel
 * v6 work. Constant-force packet layout and signed magnitude/direction mapping
 * are based on the public Wheel alpha1 contributor implementation by Ed
 * Wilkinson (micro_pinout_wheeltest2_LOG). That reference is experimental, not
 * the user's missing private v7/v8 revision; keep the two provenance trails
 * separate when incorporating later fixes.
 *
 * Continue to use the verified Reset and Stop-All F3 commands only. Do not
 * emit the unverified F3 enable/disable/pause/continue commands or periodic
 * phase update.
 *
 * The common host-facing HID PID reports are decoded here. The transport is
 * shared with the existing FFP backend, but Wheel F0/F1/F2/F3 messages remain
 * wholly separate from the FFP B5/C5 message format.
 */
#include "ffb_wheel_backend.h"

#include "ffb_transport.h"
#include "usb_report_ids.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WHEEL_EFFECT_FIRST_ID 2u
#define WHEEL_EFFECT_LAST_ID  40u
#define WHEEL_EFFECT_SLOTS    41u
#define WHEEL_EFFECT_COUNT    (WHEEL_EFFECT_LAST_ID - WHEEL_EFFECT_FIRST_ID + 1u)
#define WHEEL_SIMULTANEOUS_MAX 10u

#define WHEEL_F0_HEADER_LEN 5u
#define WHEEL_F0_WAVE_BODY_LEN 19u
#define WHEEL_F0_CONSTANT_BODY_LEN 15u
#define WHEEL_F0_CONDITION_BODY_LEN 14u
#define WHEEL_F0_PACKET_MAX (WHEEL_F0_HEADER_LEN + WHEEL_F0_WAVE_BODY_LEN + 2u)
#define WHEEL_F0_CONSTANT_PACKET_MAX (WHEEL_F0_HEADER_LEN + WHEEL_F0_CONSTANT_BODY_LEN + 2u)
#define WHEEL_F0_CONDITION_PACKET_MAX (WHEEL_F0_HEADER_LEN + WHEEL_F0_CONDITION_BODY_LEN + 2u)

#define WHEEL_F1_CONSTANT_MAGNITUDE 0x06u
#define WHEEL_F1_CONSTANT_DIRECTION 0x09u
#define WHEEL_F1_CONDITION_POSITIVE_COEFF 0x06u
#define WHEEL_F1_CONDITION_NEGATIVE_COEFF 0x03u
#define WHEEL_F1_PERIODIC_AMPLITUDE 0x07u
#define WHEEL_F1_PERIODIC_PERIOD 0x0au
#define WHEEL_F1_PERIODIC_OFFSET 0x0bu
/* Periodic envelope fade level (hardware-verified in 0.5.5 with `wf1`): the
 * wave definition's default of 0x7f makes the force ramp from the effect's
 * amplitude up toward full scale, so every periodic effect "grew". */
#define WHEEL_F1_PERIODIC_FADE_LEVEL 0x09u
#define WHEEL_F1_RAMP_DIRECTION 0x02u
#define WHEEL_F1_RAMP_START 0x07u
#define WHEEL_F1_RAMP_END 0x0bu
#define WHEEL_F1_RAMP_MIDPOINT 0x0au
#define WHEEL_F1_DEVICE_GAIN 0x00u

#define WHEEL_F2_FREE  1u
#define WHEEL_F2_START 2u
#define WHEEL_F2_STOP  3u

#define WHEEL_F3_RESET    0x1du
#define WHEEL_F3_STOP_ALL 0x6au

typedef struct {
    bool allocated;
    bool sent_to_wheel;
    bool periodic_received;
    bool constant_received;
    bool condition_received;
    bool ramp_received;
    uint8_t usb_effect_type;
    uint8_t midi_effect_type;
    uint8_t gain;
    uint8_t raw_magnitude;
    uint8_t amplitude;
    uint8_t y_offset;
    int16_t raw_constant_magnitude;
    uint8_t constant_magnitude;
    uint8_t force_direction;
    uint8_t raw_positive_coefficient;
    uint8_t raw_negative_coefficient;
    uint16_t positive_coefficient;
    uint16_t negative_coefficient;
    int8_t raw_ramp_start;
    int8_t raw_ramp_end;
    uint8_t ramp_start_level;
    uint8_t ramp_end_level;
    uint8_t ramp_midpoint;
    uint8_t ramp_direction;
    uint16_t duration_ms;
    uint16_t period_ms;
    bool host_running;   /* the host asked for this effect to be playing */
    bool host_envelope;  /* the host set an envelope: keep the fade level it chose */
    uint32_t start_ms;   /* when it was last (re)started, for finite effects */
} wheel_effect_t;

static wheel_effect_t effects[WHEEL_EFFECT_SLOTS];
static bool startup_queued;
/* Enable/Disable Actuators and Pause/Continue have no verified Wheel F3
 * command, so they are emulated with the verified primitives (F3 Stop All
 * and F2 Start): effects the host believes are running are remembered, the
 * output is silenced, and they are restarted on resume. A restarted finite
 * effect begins again from its start. */
static bool actuators_enabled = true;
static bool output_paused;
static void apply_condition_gain(uint8_t id, wheel_effect_t *e, uint8_t old_gain);
static uint8_t last_block_id;
static uint8_t last_load_status;

static uint16_t read_u16le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint16_t usb_time_to_wheel14(uint16_t value)
{
    /* Adapt-FFB-Joy UsbUint16ToMidiUint14_Time(): USB milliseconds to the
     * Wheel's two 7-bit time bytes (2 ms units). 0xffff means infinite. */
    if (value == 0xffffu)
        return 0u;
    /* Two 7-bit bytes of 2 ms units hold at most 32766 ms. Longer finite
     * durations (Linux sends 60000 ms from some tools) used to lose bit 15
     * and wrap to a much shorter time (60000 ms became 27232 ms); clamp. */
    if (value > 0x7fffu)
        value = 0x7fffu;
    return (uint16_t)((value & 0x7f00u) | ((value & 0x00ffu) >> 1));
}

static uint8_t scale_periodic_magnitude(uint8_t magnitude, uint8_t gain)
{
    const uint32_t scaled = (uint32_t)magnitude * (uint32_t)gain * 127u;
    return (uint8_t)((scaled + 32512u) / 65025u);
}

static uint8_t map_periodic_offset(int8_t offset)
{
    const uint16_t shifted = (uint16_t)((int16_t)offset + 128);
    return (uint8_t)((shifted * 125u) / 255u);
}

static bool queue_message(const uint8_t *data, size_t length)
{
    return ffb_transport_enqueue(data, length);
}

/* F1 parameter modifies: newest value replaces an older unsent one for the same
 * (address, effect). F0/F2/F3 stay ordered, plain messages and act as barriers. */
static bool queue_param_message(const uint8_t *data, size_t length)
{
    return ffb_transport_enqueue_coalesced(
        data, length, ((uint32_t)0xf1u << 16) | ((uint32_t)(data[2] & 0x3fu) << 8) | data[3]);
}

static bool ensure_wheel_started(void)
{
    /* Queue as one stream. ffb_transport recognizes each F3/F1 message and
     * inserts the Wheel's 100 ms post-reset guard around the four F1 setup
     * values. The host normally starts sending PID reports only after the
     * Wheel has been externally powered and connected to the adapter. */
    static const uint8_t startup_stream[] = {
        0xf3u, 0x1du,
        0xf1u, 0x0eu, 0x43u, 0x01u, 0x00u, 0x7du,
        0xf1u, 0x7eu, 0x04u, 0x01u, 0x3eu, 0x4eu,
        0xf1u, 0x1cu, 0x45u, 0x01u, 0x3eu, 0x2fu,
        0xf1u, 0x0bu, 0x46u, 0x01u, 0x7du, 0x00u,
        0xf3u, 0x1du
    };

    if (startup_queued)
        return true;
    if (!queue_message(startup_stream, sizeof(startup_stream)))
        return false;
    startup_queued = true;
    return true;
}

static bool send_f1(uint8_t effect_id, uint8_t address, uint16_t value)
{
    uint8_t packet[6];
    uint16_t sum;
    uint8_t default_flag;

    value &= 0x3fffu;
    sum = (uint16_t)(0xf1u + (address & 0x3fu) + (effect_id & 0x7fu) +
                     (value & 0x7fu) + ((value >> 7) & 0x7fu));
    default_flag = ((sum > 256u) && (sum <= 384u)) ? 0x40u : 0x00u;

    packet[0] = 0xf1u;
    packet[1] = (uint8_t)((0x80u - sum) & 0x7fu);
    packet[2] = (uint8_t)(default_flag | (address & 0x3fu));
    packet[3] = (uint8_t)(effect_id & 0x7fu);
    packet[4] = (uint8_t)(value & 0x7fu);
    packet[5] = (uint8_t)((value >> 7) & 0x7fu);
    return queue_param_message(packet, sizeof(packet));
}

/* Periodic amplitude change. The wave definition also carries an envelope
 * fade level that defaults to full scale; left alone, the force ramps from the
 * amplitude up to that level (the effect "grows"). Keep the fade level equal to
 * the amplitude so the envelope is flat, unless the host chose an envelope. */
static bool send_periodic_amplitude(uint8_t id, uint8_t amplitude)
{
    if (!send_f1(id, WHEEL_F1_PERIODIC_AMPLITUDE, amplitude))
        return false;
    if (!effects[id].host_envelope)
        (void)send_f1(id, WHEEL_F1_PERIODIC_FADE_LEVEL, amplitude);
    return true;
}

/* Condition coefficients in the Wheel alpha1 source are already packed as
 * two MIDI data bytes in a uint16_t: low byte is sent verbatim, then high
 * byte. Do not pass these values through send_f1()'s numeric 14-bit splitter
 * (which is correct for periods and other numeric values, but would shift
 * the packed coefficient's upper byte). */
static bool send_f1_packed7(uint8_t effect_id, uint8_t address, uint16_t packed)
{
    const uint8_t value_l = (uint8_t)(packed & 0x7fu);
    const uint8_t value_h = (uint8_t)((packed >> 8) & 0x7fu);
    uint8_t packet[6];
    uint16_t sum = (uint16_t)(0xf1u + (address & 0x3fu) +
                             (effect_id & 0x7fu) + value_l + value_h);
    uint8_t default_flag = ((sum > 256u) && (sum <= 384u)) ? 0x40u : 0x00u;

    packet[0] = 0xf1u;
    packet[1] = (uint8_t)((0x80u - sum) & 0x7fu);
    packet[2] = (uint8_t)(default_flag | (address & 0x3fu));
    packet[3] = (uint8_t)(effect_id & 0x7fu);
    packet[4] = value_l;
    packet[5] = value_h;
    return queue_param_message(packet, sizeof(packet));
}

static void send_f2(uint8_t effect_id, uint8_t operation)
{
    uint8_t packet[3];
    uint8_t operation_nibble = (uint8_t)(operation & 0x0fu);
    uint8_t id = (uint8_t)(effect_id & 0x7fu);
    uint8_t checksum = (uint8_t)(0x0fu ^ 0x02u ^ operation_nibble ^
                                 (id >> 4) ^ (id & 0x0fu));
    packet[0] = 0xf2u;
    packet[1] = (uint8_t)((operation_nibble << 4) | (checksum & 0x0fu));
    packet[2] = id;
    (void)queue_message(packet, sizeof(packet));
}

static void send_f3(uint8_t command)
{
    const uint8_t packet[2] = {0xf3u, command};
    (void)queue_message(packet, sizeof(packet));
}

static uint8_t map_usb_effect_type(uint8_t usb_type)
{
    /* PID effect usages are 1-based in the Wheel-specific descriptor order.
     * The original eight indices remain stable; Ramp and Inertia are appended. */
    switch (usb_type) {
        case 1u: return 0x06u; /* Wheel constant force */
        case 2u: return 0x03u; /* Square */
        case 3u: return 0x02u; /* Sine */
        case 4u: return 0x04u; /* Triangle */
        case 5u: return 0x05u; /* Sawtooth up */
        case 6u: return 0x05u; /* Sawtooth down; Wheel uses same type */
        case 7u: return 0x08u; /* Spring condition */
        case 8u: return 0x09u; /* Damper condition */
        case 9u: return 0x05u; /* Ramp waveform */
        case 10u: return 0x0au; /* Inertia condition */
        default: return 0u;
    }
}

static uint8_t find_free_effect(void)
{
    for (uint8_t id = WHEEL_EFFECT_FIRST_ID; id <= WHEEL_EFFECT_LAST_ID; ++id) {
        if (!effects[id].allocated)
            return id;
    }
    return 0u;
}

static void clear_effect(uint8_t id)
{
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID)
        return;
    memset(&effects[id], 0, sizeof(effects[id]));
}

static void clear_all_effects(void)
{
    memset(effects, 0, sizeof(effects));
}

/* Ramp PID values are signed -128..127. The Wheel's ramp endpoints are
 * unsigned 0..127 coordinates (top..bottom). Apply Set Effect gain around
 * the zero-force midpoint before converting to the Wheel coordinate. */
static uint8_t ramp_level_from_signed(int8_t raw, uint8_t gain)
{
    int32_t scaled = (int32_t)raw * (int32_t)gain;
    int32_t signed_value;
    int32_t level;

    if (scaled >= 0)
        signed_value = (scaled + 127) / 255;
    else
        signed_value = -(((-scaled) + 127) / 255);

    if (signed_value < -128)
        signed_value = -128;
    if (signed_value > 127)
        signed_value = 127;

    level = ((signed_value + 128) * 127 + 127) / 255;
    if (level < 0)
        level = 0;
    if (level > 127)
        level = 127;
    return (uint8_t)level;
}

static uint8_t ramp_midpoint_from_levels(uint8_t start, uint8_t end)
{
    const uint8_t delta = (start > end) ? (uint8_t)(start - end) :
                                           (uint8_t)(end - start);
    const int16_t signed_midpoint = (int16_t)start - (int16_t)(delta / 2u);
    const uint8_t midpoint = (uint8_t)(signed_midpoint < 0 ? -signed_midpoint : signed_midpoint);
    return midpoint > 0x7du ? 0x7du : midpoint;
}

static void apply_ramp_parameters(uint8_t id, wheel_effect_t *effect)
{
    uint8_t start_level;
    uint8_t end_level;
    uint8_t midpoint;
    uint8_t direction;

    if (!effect || !effect->allocated || !effect->ramp_received ||
        effect->usb_effect_type != 9u || effect->midi_effect_type != 0x05u)
        return;

    start_level = ramp_level_from_signed(effect->raw_ramp_start, effect->gain);
    end_level = ramp_level_from_signed(effect->raw_ramp_end, effect->gain);
    midpoint = ramp_midpoint_from_levels(start_level, end_level);

    /* The Wheel wiki's ramp note gives the implementation formula
     * direction=(end < start) ? 0x40 : 0x00. Its prose elsewhere describes
     * increasing/decreasing in the opposite order, so this remains a
     * hardware-verification item. */
    direction = (effect->raw_ramp_end < effect->raw_ramp_start) ? 0x40u : 0x00u;

    if (!effect->sent_to_wheel) {
        effect->ramp_start_level = start_level;
        effect->ramp_end_level = end_level;
        effect->ramp_midpoint = midpoint;
        effect->ramp_direction = direction;
        return;
    }

    if (start_level != effect->ramp_start_level &&
        send_f1(id, WHEEL_F1_RAMP_START, start_level))
        effect->ramp_start_level = start_level;
    if (end_level != effect->ramp_end_level &&
        send_f1(id, WHEEL_F1_RAMP_END, end_level))
        effect->ramp_end_level = end_level;
    if (midpoint != effect->ramp_midpoint &&
        send_f1(id, WHEEL_F1_RAMP_MIDPOINT, midpoint))
        effect->ramp_midpoint = midpoint;
    if (direction != effect->ramp_direction &&
        send_f1(id, WHEEL_F1_RAMP_DIRECTION, direction))
        effect->ramp_direction = direction;
}

static bool send_wave_sysex(uint8_t id)
{
    uint8_t packet[WHEEL_F0_PACKET_MAX];
    uint8_t body[WHEEL_F0_WAVE_BODY_LEN] = {
        0x20u, 0x02u, 0x7fu, 0x00u, 0x00u, 0x40u,
        0x7fu, 0x00u, 0x40u, 0x7fu, 0x00u, 0x00u,
#if defined(SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE)
        /* Fade time 0, as the Constant Force template already uses: no
         * envelope segment unless the host sends a Set Envelope report. */
        0x7fu, 0x00u, 0x00u, 0x7fu, 0x74u, 0x03u, 0x3eu
#else
        0x7fu, 0x65u, 0x12u, 0x7fu, 0x74u, 0x03u, 0x3eu
#endif
    };
    uint16_t duration14;
    uint16_t sum = 0u;
    uint8_t checksum;
    size_t cursor = 0u;

    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated)
        return false;

    body[1] = effects[id].midi_effect_type;
    duration14 = usb_time_to_wheel14(effects[id].duration_ms);
    body[3] = (uint8_t)(duration14 & 0x7fu);
    /* usb_time_to_wheel14() returns the AVR driver's packed 7-bit MIDI
     * representation (high MIDI byte in bits 8..14), not a contiguous 14-bit
     * integer. The F0 SysEx body stores those two bytes verbatim. */
    body[4] = (uint8_t)((duration14 >> 8) & 0x7fu);
    if (effects[id].usb_effect_type == 9u) {
        /* Ramp F0 layout from the Wheel protocol wiki: y1=start, magnitude
         * is delta, x2 spans the right edge, y2=end, and offset is midpoint. */
        const uint8_t start_level = effects[id].ramp_received ?
            ramp_level_from_signed(effects[id].raw_ramp_start, effects[id].gain) : 0x7fu;
        const uint8_t end_level = effects[id].ramp_received ?
            ramp_level_from_signed(effects[id].raw_ramp_end, effects[id].gain) : 0x7fu;
        const uint8_t delta = effects[id].ramp_received ?
            ((start_level > end_level) ?
                (uint8_t)(start_level - end_level) : (uint8_t)(end_level - start_level)) :
            0x7fu;
        body[5] = effects[id].ramp_received ?
            (uint8_t)(effects[id].raw_ramp_end < effects[id].raw_ramp_start ? 0x40u : 0x00u) : 0x40u;
        body[6] = 0x7fu;
        body[7] = 0x00u;
        body[8] = 0x00u;
        body[9] = start_level;
        body[10] = 0x00u;
        body[11] = 0x00u;
        body[12] = delta;
        body[13] = 0x6eu;
        body[14] = 0x1eu;
        body[15] = end_level;
        body[16] = 0x6eu;
        body[17] = 0x1eu;
        body[18] = effects[id].ramp_received ?
            ramp_midpoint_from_levels(start_level, end_level) : 0x3eu;
    } else {
        body[12] = effects[id].amplitude;
        if (!effects[id].host_envelope)
            body[15] = effects[id].amplitude; /* flat envelope, see send_periodic_amplitude() */
        body[16] = (uint8_t)(effects[id].period_ms & 0x7fu);
        body[17] = (uint8_t)((effects[id].period_ms >> 7) & 0x7fu);
        body[18] = effects[id].y_offset;
    }

    packet[cursor++] = 0xf0u;
    packet[cursor++] = 0x00u;
    packet[cursor++] = 0x01u;
    packet[cursor++] = 0x0au;
    packet[cursor++] = 0x15u;
    for (size_t i = 0u; i < sizeof(body); ++i) {
        packet[cursor++] = body[i];
        sum = (uint16_t)(sum + body[i]);
    }
    checksum = (uint8_t)((0x80u - sum) & 0x7fu);
    packet[cursor++] = checksum;
    packet[cursor++] = 0xf7u;

    if (!queue_message(packet, cursor))
        return false;
    effects[id].sent_to_wheel = true;
    return true;
}

static bool send_constant_sysex(uint8_t id)
{
    uint8_t packet[WHEEL_F0_CONSTANT_PACKET_MAX];
    /* FFW_MIDI_Effect_ConstantForce_t from the Wheel alpha1 reference:
     * common(6), unknown2, attack level/time, magnitude, fade time/level,
     * force direction. The Wheel expects the two time words as packed 7-bit
     * MIDI bytes in little-endian struct order. */
    uint8_t body[WHEEL_F0_CONSTANT_BODY_LEN] = {
        0x20u, 0x06u, 0x7fu, 0x00u, 0x00u, 0x00u,
        0x7fu, 0x7fu, 0x00u, 0x00u, 0x7fu,
        0x00u, 0x00u, 0x7fu, 0x00u
    };
    uint16_t duration14;
    uint16_t sum = 0u;
    uint8_t checksum;
    size_t cursor = 0u;

    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated || effects[id].midi_effect_type != 0x06u)
        return false;

    duration14 = usb_time_to_wheel14(effects[id].duration_ms);
    body[3] = (uint8_t)(duration14 & 0x7fu);
    body[4] = (uint8_t)((duration14 >> 8) & 0x7fu);

    packet[cursor++] = 0xf0u;
    packet[cursor++] = 0x00u;
    packet[cursor++] = 0x01u;
    packet[cursor++] = 0x0au;
    packet[cursor++] = 0x15u;
    for (size_t i = 0u; i < sizeof(body); ++i) {
        packet[cursor++] = body[i];
        sum = (uint16_t)(sum + body[i]);
    }
    checksum = (uint8_t)((0x80u - sum) & 0x7fu);
    packet[cursor++] = checksum;
    packet[cursor++] = 0xf7u;

    if (!queue_message(packet, cursor))
        return false;
    effects[id].sent_to_wheel = true;
    effects[id].constant_magnitude = 0x7fu;
    effects[id].force_direction = 0x00u;
    return true;
}

/* The Wheel alpha1 reference implements one condition block (offset 0).
 * These coefficient transforms are experimental reverse-engineered mappings;
 * centre, saturation and dead-band fields are deliberately not translated.
 */
static uint16_t map_positive_condition_coefficient(uint8_t coefficient)
{
    const uint8_t level = (uint8_t)((63u - (coefficient / 2u)) & 0x7fu);
    return (uint16_t)(((uint16_t)level << 8) | 0x007du);
}

static uint16_t map_negative_condition_coefficient(uint8_t coefficient)
{
    const uint8_t level = (uint8_t)((64u + (coefficient / 2u)) & 0x7fu);
    return (uint16_t)((uint16_t)level << 8);
}

static bool send_condition_sysex(uint8_t id)
{
    uint8_t packet[WHEEL_F0_CONDITION_PACKET_MAX];
    /* Structure bytes follow FFW_MIDI_Effect_Spring_Inertia_Damper_t from
     * the contributor alpha1 reference: common(6), negative coefficient,
     * unknown saturation/deadband bytes, positive coefficient. */
    uint8_t body[WHEEL_F0_CONDITION_BODY_LEN] = {
        0x20u, 0x08u, 0x7fu, 0x00u, 0x00u, 0x00u,
        0x00u, 0x7du, 0x3eu, 0x3fu, 0x3eu, 0x3fu,
        0x7du, 0x00u
    };
    uint16_t duration14;
    uint16_t sum = 0u;
    uint8_t checksum;
    size_t cursor = 0u;

    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated ||
        (effects[id].midi_effect_type != 0x08u &&
         effects[id].midi_effect_type != 0x09u &&
         effects[id].midi_effect_type != 0x0au))
        return false;

    body[1] = effects[id].midi_effect_type;
    duration14 = usb_time_to_wheel14(effects[id].duration_ms);
    body[3] = (uint8_t)(duration14 & 0x7fu);
    body[4] = (uint8_t)((duration14 >> 8) & 0x7fu);
    body[6] = (uint8_t)(effects[id].negative_coefficient & 0xffu);
    body[7] = (uint8_t)(effects[id].negative_coefficient >> 8);
    body[12] = (uint8_t)(effects[id].positive_coefficient & 0xffu);
    body[13] = (uint8_t)(effects[id].positive_coefficient >> 8);

    packet[cursor++] = 0xf0u;
    packet[cursor++] = 0x00u;
    packet[cursor++] = 0x01u;
    packet[cursor++] = 0x0au;
    packet[cursor++] = 0x15u;
    for (size_t i = 0u; i < sizeof(body); ++i) {
        packet[cursor++] = body[i];
        sum = (uint16_t)(sum + body[i]);
    }
    checksum = (uint8_t)((0x80u - sum) & 0x7fu);
    packet[cursor++] = checksum;
    packet[cursor++] = 0xf7u;

    if (!queue_message(packet, cursor))
        return false;
    effects[id].sent_to_wheel = true;
    return true;
}

static void apply_condition_coefficients(uint8_t id, wheel_effect_t *effect)
{
    uint16_t positive;
    uint16_t negative;

    if (!effect || !effect->allocated || !effect->sent_to_wheel ||
        !effect->condition_received ||
        (effect->midi_effect_type != 0x08u &&
         effect->midi_effect_type != 0x09u &&
         effect->midi_effect_type != 0x0au))
        return;

    positive = map_positive_condition_coefficient(effect->raw_positive_coefficient);
    negative = map_negative_condition_coefficient(effect->raw_negative_coefficient);

    if (positive != effect->positive_coefficient &&
        send_f1_packed7(id, WHEEL_F1_CONDITION_POSITIVE_COEFF, positive))
        effect->positive_coefficient = positive;
    if (negative != effect->negative_coefficient &&
        send_f1_packed7(id, WHEEL_F1_CONDITION_NEGATIVE_COEFF, negative))
        effect->negative_coefficient = negative;
}

static uint8_t scaled_constant_magnitude(int16_t raw_magnitude, uint8_t gain)
{
    int32_t magnitude = raw_magnitude;
    uint32_t base;
    if (magnitude < 0)
        magnitude = -magnitude;
    if (magnitude > 255)
        magnitude = 255;
    /* The alpha1 reference maps signed USB -255..255 to Wheel 0..127 by
     * halving. Apply PID Set Effect gain here as the periodic backend does. */
    base = (uint32_t)magnitude >> 1;
    return (uint8_t)((base * gain + 127u) / 255u);
}

static void apply_constant_force(uint8_t id, wheel_effect_t *effect)
{
    uint8_t magnitude;
    uint8_t direction;
    if (!effect || !effect->allocated || !effect->sent_to_wheel ||
        !effect->constant_received || effect->midi_effect_type != 0x06u)
        return;

    magnitude = scaled_constant_magnitude(effect->raw_constant_magnitude,
                                          effect->gain);
    direction = effect->raw_constant_magnitude < 0 ? 0x7fu : 0x00u;

    if (magnitude != effect->constant_magnitude &&
        send_f1(id, WHEEL_F1_CONSTANT_MAGNITUDE, magnitude))
        effect->constant_magnitude = magnitude;
    if (direction != effect->force_direction &&
        send_f1(id, WHEEL_F1_CONSTANT_DIRECTION, direction))
        effect->force_direction = direction;
}

void ffb_wheel_backend_init(void)
{
    clear_all_effects();
    actuators_enabled = true;
    output_paused = false;
    startup_queued = false;
    last_block_id = 0u;
    last_load_status = 3u;
}

void ffb_wheel_backend_device_ready(void)
{
    /* This mirrors adapt-ffb-joy's FfbwheelEnableInterrupts() call after
     * successful Wheel identification. main.c invokes it from the main loop
     * after the first parity-valid Wheel input packet, never from the PIO IRQ. */
    (void)ensure_wheel_started();
}

uint16_t ffb_wheel_backend_get_feature(uint8_t report_id,
                                       uint8_t *buffer,
                                       uint16_t buffer_length)
{
    if (!buffer || buffer_length < 4u)
        return 0u;

    if (report_id == REPORT_ID_FEATURE_BLOCK_LOAD) {
        buffer[0] = last_block_id;
        buffer[1] = last_load_status;
        buffer[2] = 0xffu;
        buffer[3] = 0xffu;
        return 4u;
    }

    if (report_id == REPORT_ID_FEATURE_POOL_REPORT) {
        buffer[0] = 0xffu;
        buffer[1] = 0xffu;
        buffer[2] = WHEEL_SIMULTANEOUS_MAX;
        buffer[3] = 0x03u;
        return 4u;
    }

    return 0u;
}

void ffb_wheel_backend_set_feature(uint8_t report_id,
                                   const uint8_t *buffer,
                                   uint16_t buffer_length)
{
    uint8_t requested_type;
    uint8_t midi_type;
    uint8_t id;

    if (report_id != REPORT_ID_FEATURE_CREATE_NEW_EFFECT || !buffer ||
        buffer_length < 1u)
        return;

    requested_type = buffer[0];
    midi_type = map_usb_effect_type(requested_type);
    if (midi_type == 0u) {
        last_block_id = 0u;
        last_load_status = 3u; /* Error: type not implemented by Wheel backend */
        return;
    }

    if (!ensure_wheel_started()) {
        last_block_id = 0u;
        last_load_status = 3u;
        return;
    }

    id = find_free_effect();
    if (id == 0u) {
        last_block_id = 0u;
        last_load_status = 2u; /* Full */
        return;
    }

    memset(&effects[id], 0, sizeof(effects[id]));
    effects[id].allocated = true;
    effects[id].usb_effect_type = requested_type;
    effects[id].midi_effect_type = midi_type;
    effects[id].gain = 0xffu;
    effects[id].amplitude = 0x7fu;
    effects[id].y_offset = 0x3eu;
    effects[id].duration_ms = 0xffffu;
    effects[id].period_ms = 500u;
    effects[id].negative_coefficient = 0x7d00u;
    effects[id].positive_coefficient = 0x007du;
    effects[id].ramp_start_level = 0x7fu;
    effects[id].ramp_end_level = 0x7fu;
    effects[id].ramp_midpoint = 0x3eu;
    effects[id].ramp_direction = 0x40u;
    last_block_id = id;
    last_load_status = 1u;
}

static void set_effect(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    uint8_t gain;
    uint16_t duration;
    wheel_effect_t *effect;

    if (n < 13u)
        return;
    id = b[0];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated)
        return;

    effect = &effects[id];
    if (map_usb_effect_type(b[1]) != effect->midi_effect_type)
        return;

    duration = read_u16le(&b[2]);
    gain = b[8];
    effect->duration_ms = duration;

    if (effect->sent_to_wheel) {
        const uint8_t old_gain = effect->gain;
        effect->gain = gain;
        apply_condition_gain(id, effect, old_gain);
        if (effect->periodic_received) {
            uint8_t amplitude = scale_periodic_magnitude(effect->raw_magnitude, gain);
            if (amplitude != effect->amplitude &&
                send_periodic_amplitude(id, amplitude))
                effect->amplitude = amplitude;
        }
        if (effect->constant_received)
            apply_constant_force(id, effect);
        if (effect->ramp_received)
            apply_ramp_parameters(id, effect);
        /* SetEffect duration updates after initial F0 upload use F1 address
         * 0x00 in the AVR source but are not yet hardware-verified here. */
        return;
    }

    effect->gain = gain;
    if (effect->periodic_received)
        effect->amplitude = scale_periodic_magnitude(effect->raw_magnitude, gain);
    if (effect->midi_effect_type == 0x06u) {
        (void)send_constant_sysex(id);
    } else if (effect->midi_effect_type == 0x08u ||
               effect->midi_effect_type == 0x09u ||
               effect->midi_effect_type == 0x0au) {
        (void)send_condition_sysex(id);
    } else {
        (void)send_wave_sysex(id);
    }
}

static void set_condition(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    wheel_effect_t *effect;

    /* Set Condition data: block index, parameter-block offset,
     * center offset, positive coefficient, negative coefficient,
     * positive saturation, negative saturation, dead band. */
    if (n < 8u)
        return;
    id = b[0];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated)
        return;

    effect = &effects[id];
    if (effect->midi_effect_type != 0x08u &&
        effect->midi_effect_type != 0x09u &&
        effect->midi_effect_type != 0x0au)
        return;

    /* The alpha1 Wheel implementation only handles parameter block 0,
     * assumed to be the steering axis. Ignore block 1 rather than applying
     * pedal/Y condition data to the Wheel's steering motor. */
    if (b[1] != 0u)
        return;

    effect->raw_positive_coefficient = b[3];
    effect->raw_negative_coefficient = b[4];
    effect->condition_received = true;

    if (!effect->sent_to_wheel) {
        effect->positive_coefficient =
            map_positive_condition_coefficient(effect->raw_positive_coefficient);
        effect->negative_coefficient =
            map_negative_condition_coefficient(effect->raw_negative_coefficient);
    } else {
        apply_condition_coefficients(id, effect);
    }
}

static void set_periodic(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    uint8_t amplitude;
    uint8_t offset;
    uint16_t period;
    wheel_effect_t *effect;

    if (n < 6u)
        return;
    id = b[0];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated)
        return;

    effect = &effects[id];
    if (effect->usb_effect_type < 2u || effect->usb_effect_type > 6u)
        return;
    effect->raw_magnitude = b[1];
    effect->periodic_received = true;
    amplitude = scale_periodic_magnitude(b[1], effect->gain);
    offset = map_periodic_offset((int8_t)b[2]);
    period = read_u16le(&b[4]);
    if (period == 0u)
        period = 500u;
    if (period > 1000u)
        period = 1000u;

    if (effect->amplitude != amplitude) {
        if (!effect->sent_to_wheel ||
            send_periodic_amplitude(id, amplitude))
            effect->amplitude = amplitude;
    }
    if (effect->y_offset != offset) {
        if (!effect->sent_to_wheel ||
            send_f1(id, WHEEL_F1_PERIODIC_OFFSET, offset))
            effect->y_offset = offset;
    }
    if (effect->period_ms != period) {
        if (!effect->sent_to_wheel ||
            send_f1(id, WHEEL_F1_PERIODIC_PERIOD, period))
            effect->period_ms = period;
    }
    /* b[3] is phase. v6 added an F1 phase mapping but explicitly documents
     * it as physically unverified; preserve the Wheel's known 00 40 F0 default. */
}

static void set_ramp_force(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    wheel_effect_t *effect;

    /* PID Set Ramp payload: block index, signed start, signed end. */
    if (n < 3u)
        return;
    id = b[0];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated || effects[id].usb_effect_type != 9u ||
        effects[id].midi_effect_type != 0x05u)
        return;

    effect = &effects[id];
    effect->raw_ramp_start = (int8_t)b[1];
    effect->raw_ramp_end = (int8_t)b[2];
    effect->ramp_received = true;
    apply_ramp_parameters(id, effect);
}

static void set_constant_force(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    uint16_t raw_u16;
    int32_t magnitude;
    wheel_effect_t *effect;

    /* PID Set Constant Force payload: block index, signed 16-bit magnitude. */
    if (n < 3u)
        return;
    id = b[0];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated || effects[id].midi_effect_type != 0x06u)
        return;

    raw_u16 = read_u16le(&b[1]);
    magnitude = (raw_u16 & 0x8000u) ? ((int32_t)raw_u16 - 65536) : (int32_t)raw_u16;
    if (magnitude > 255)
        magnitude = 255;
    if (magnitude < -255)
        magnitude = -255;

    effect = &effects[id];
    effect->raw_constant_magnitude = (int16_t)magnitude;
    effect->constant_received = true;
    apply_constant_force(id, effect);
}

static bool output_active(void)
{
    return actuators_enabled && !output_paused;
}

/* PID: an effect with gain 0 produces no force. The Wheel's condition
 * effects (spring/damper/inertia) take no gain on the wire, so honour it by
 * not playing them. Linux hid-pidff disables autocenter exactly this way (a
 * Spring effect with gain 0), and it silently stayed at full strength. */
static bool is_condition_effect(const wheel_effect_t *e)
{
    return e->midi_effect_type == 0x08u || e->midi_effect_type == 0x09u ||
           e->midi_effect_type == 0x0au;
}

static bool effect_muted(const wheel_effect_t *e)
{
    return is_condition_effect(e) && e->gain == 0u;
}

static void start_effect_now(uint8_t id, wheel_effect_t *e)
{
    e->start_ms = ffb_transport_now_ms();
    send_f2(id, WHEEL_F2_START);
}

static void apply_condition_gain(uint8_t id, wheel_effect_t *e, uint8_t old_gain)
{
    bool was_muted;
    bool now_muted;
    if (!e->host_running || !output_active() || !is_condition_effect(e))
        return;
    was_muted = old_gain == 0u;
    now_muted = e->gain == 0u;
    if (!was_muted && now_muted)
        send_f2(id, WHEEL_F2_STOP);
    else if (was_muted && !now_muted)
        start_effect_now(id, e);
}

static bool effect_expired(const wheel_effect_t *e)
{
    if (e->duration_ms == 0u || e->duration_ms == 0xffffu)
        return false;
    return (uint32_t)(ffb_transport_now_ms() - e->start_ms) >= e->duration_ms;
}

static void resume_effects(void)
{
    uint8_t id;
    for (id = WHEEL_EFFECT_FIRST_ID; id <= WHEEL_EFFECT_LAST_ID; ++id) {
        wheel_effect_t *e = &effects[id];
        if (!e->allocated || !e->host_running || effect_muted(e))
            continue;
        if (effect_expired(e)) {
            e->host_running = false;
            continue;
        }
        start_effect_now(id, e);
    }
}

static void clear_running_flags(uint8_t except)
{
    uint8_t id;
    for (id = WHEEL_EFFECT_FIRST_ID; id <= WHEEL_EFFECT_LAST_ID; ++id)
        if (id != except)
            effects[id].host_running = false;
}

static void effect_operation(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    uint8_t operation;
    wheel_effect_t *e;

    if (n < 2u)
        return;
    id = b[0];
    operation = b[1];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated)
        return;
    e = &effects[id];
    if (operation == 1u || operation == 2u) {
        if (operation == 2u) {
            clear_running_flags(id);
            send_f3(WHEEL_F3_STOP_ALL);
        }
        e->host_running = true;
        e->start_ms = ffb_transport_now_ms();
        /* While actuators are disabled or output is paused the start is
         * remembered and replayed on resume. */
        if (output_active() && !effect_muted(e))
            start_effect_now(id, e);
    } else if (operation == 3u) {
        e->host_running = false;
        send_f2(id, WHEEL_F2_STOP);
    }
}

#if defined(SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE)
/* EXPERIMENTAL. PID Set Envelope: block, attack level, fade level, attack
 * time, fade time (ms). The F1 parameter addresses below are inferred from
 * the known ones (parameters are numbered in F0 body order, a 14-bit time
 * taking one slot) and have not been verified on hardware. */
static uint16_t envelope_time_units(uint16_t ms)
{
    uint16_t units = (uint16_t)(ms >> 1);
    return units > 0x3fffu ? 0x3fffu : units;
}

static void set_envelope(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    uint8_t attack_level;
    uint8_t fade_level;
    uint8_t a_level_addr, a_time_addr, f_time_addr, f_level_addr;
    wheel_effect_t *e;

    if (n < 7u)
        return;
    id = b[0];
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated || !effects[id].sent_to_wheel)
        return;
    e = &effects[id];
    e->host_envelope = true;
    if (e->midi_effect_type == 0x06u) {          /* constant force */
        a_level_addr = 0x04u; a_time_addr = 0x05u; f_time_addr = 0x07u; f_level_addr = 0x08u;
    } else if (e->midi_effect_type >= 0x02u && e->midi_effect_type <= 0x04u) {
        /* periodic (sine/square/triangle/saw share the wave template) */
        a_level_addr = 0x05u; a_time_addr = 0x06u; f_time_addr = 0x08u; f_level_addr = 0x09u;
    } else {
        return;
    }
    attack_level = (uint8_t)(b[1] >> 1);
    fade_level = (uint8_t)(b[2] >> 1);
    (void)send_f1(id, a_level_addr, attack_level);
    (void)send_f1(id, f_level_addr, fade_level);
    /* send_f1() splits a plain 14-bit value; times are in 2 ms units. */
    (void)send_f1(id, a_time_addr, envelope_time_units(read_u16le(&b[3])));
    (void)send_f1(id, f_time_addr, envelope_time_units(read_u16le(&b[5])));
}
#endif

static void block_free(const uint8_t *b, uint16_t n)
{
    uint8_t id;
    if (n < 1u)
        return;
    id = b[0];
    if (id == 0xffu) {
        send_f3(WHEEL_F3_STOP_ALL);
        send_f2(0x7fu, WHEEL_F2_FREE);
        clear_all_effects();
        return;
    }
    /* clear_effect() below also drops the host_running flag. */
    if (id < WHEEL_EFFECT_FIRST_ID || id > WHEEL_EFFECT_LAST_ID ||
        !effects[id].allocated)
        return;
    send_f2(id, WHEEL_F2_FREE);
    clear_effect(id);
}

static void device_control(const uint8_t *b, uint16_t n)
{
    uint8_t control;
    if (n < 1u)
        return;
    control = b[0];
    switch (control) {
        case 3u: /* Stop all effects */
            clear_running_flags(0u);
            send_f3(WHEEL_F3_STOP_ALL);
            break;
        case 1u: /* Enable actuators (emulated, see above) */
            if (!actuators_enabled) {
                actuators_enabled = true;
                if (!output_paused)
                    resume_effects();
            }
            break;
        case 2u: /* Disable actuators (emulated) */
            if (actuators_enabled) {
                actuators_enabled = false;
                send_f3(WHEEL_F3_STOP_ALL);
            }
            break;
        case 5u: /* Pause (emulated) */
            if (!output_paused) {
                output_paused = true;
                send_f3(WHEEL_F3_STOP_ALL);
            }
            break;
        case 6u: /* Continue (emulated) */
            if (output_paused) {
                output_paused = false;
                if (actuators_enabled)
                    resume_effects();
            }
            break;
        case 4u: /* Reset */
            actuators_enabled = true;
            output_paused = false;
            /* A reset also clears the Wheel's parameter setup. Replay the
             * complete initialization stream, not just F3 Reset, so later
             * effects start from the same configured state as first connect. */
            clear_all_effects();
            startup_queued = false;
            (void)ensure_wheel_started();
            break;
        default:
            break;
    }
}

void ffb_wheel_backend_stop_all(void)
{
    if (startup_queued)
        send_f3(WHEEL_F3_STOP_ALL);
}

void ffb_wheel_backend_handle_output(uint8_t report_id,
                                     const uint8_t *buffer,
                                     uint16_t length)
{
    if (!buffer)
        return;
    if (!ensure_wheel_started())
        return;

    switch (report_id) {
        case REPORT_ID_OUTPUT_SET_EFFECT:
            set_effect(buffer, length);
            break;
        case REPORT_ID_OUTPUT_SET_PERIODIC:
            set_periodic(buffer, length);
            break;
        case REPORT_ID_OUTPUT_SET_CONSTANT:
            set_constant_force(buffer, length);
            break;
        case REPORT_ID_OUTPUT_SET_CONDITION:
            set_condition(buffer, length);
            break;
        case REPORT_ID_OUTPUT_EFFECT_OPERATION:
            effect_operation(buffer, length);
            break;
        case REPORT_ID_OUTPUT_BLOCK_FREE:
            block_free(buffer, length);
            break;
        case REPORT_ID_OUTPUT_DEVICE_CONTROL:
            device_control(buffer, length);
            break;
        case REPORT_ID_OUTPUT_DEVICE_GAIN:
            if (length >= 1u)
                (void)send_f1(0u, WHEEL_F1_DEVICE_GAIN, (uint16_t)(buffer[0] >> 1));
            break;
        /* Set Envelope is present in the Wheel HID descriptor because Linux
         * hid-pidff drops FF_PERIODIC entirely when the report is absent. The
         * current F0 waveform template already has neutral/full-level attack
         * and fade values, so accept this report without changing Wheel state.
         * Dynamic envelope-to-F1 mapping remains future work. */
        case REPORT_ID_OUTPUT_SET_ENVELOPE:
#if defined(SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE)
            set_envelope(buffer, length);
#endif
            break;
        case REPORT_ID_OUTPUT_SET_RAMP:
            set_ramp_force(buffer, length);
            break;
        default:
            break;
    }
}

#if defined(SIDEWIBER_DEBUG_SERIAL)
bool ffb_wheel_backend_debug_f1(uint8_t id, uint8_t address, uint16_t value)
{
    if (!ensure_wheel_started())
        return false;
    return send_f1(id, (uint8_t)(address & 0x3fu), (uint16_t)(value & 0x3fffu));
}
#endif
