#ifndef INPUT_DEVICE_H
#define INPUT_DEVICE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "device_profile.h"
#include "joystick_report.h"

/* Decode the 48-bit sample window captured by read_joystick.pio.
 * Returns false for profiles whose GamePort acquisition/decoder has not yet
 * been implemented. `out` is left untouched on unsupported profiles.
 */
bool input_device_decode_raw(device_profile_t profile,
                             uint64_t raw,
                             volatile sidewiber_report_t *out);

/* Decode the 16 chronological three-line samples captured by the generic
 * SideWinder discovery reader. This reconstructs the exact 48-bit window
 * consumed by the proven A22 FFP decoder. */
bool input_device_decode_ffp_samples(const uint8_t *samples,
                                     size_t sample_count,
                                     volatile sidewiber_report_t *out);

/* Validate an FFP candidate before selecting its USB identity. The normal
 * packet must have odd parity across 48 bits and a legal 0..8 hat value. */
/* Same odd-parity + hat<=8 gate used at discovery, applied to an assembled
 * 48-bit FFB Pro frame. */
bool input_device_validate_ffp_raw(uint64_t raw);
bool input_device_validate_ffp_samples(const uint8_t *samples,
                                       size_t sample_count);

/* Precision Pro uses the same 48-bit state layout as FFP. The transport may
 * deliver either sixteen 3-bit samples or forty-eight 1-bit samples. */
bool input_device_decode_precision_samples(const uint8_t *samples,
                                           size_t sample_count,
                                           volatile sidewiber_report_t *out);

/* Decode one classic SideWinder GamePad slice: either five 3-bit triplets or
 * fifteen 1-bit samples, ten buttons, two digital direction pairs and even XOR. */
bool input_device_decode_gamepad_samples(const uint8_t *samples,
                                         size_t sample_count,
                                         volatile sidewiber_report_t *out);

/* Decode a chained GamePad packet into one report per controller. Each pad is
 * independently parity-checked; output reports are updated only if all pads
 * in the chain are valid. sample_mode is 3 (five triplets/pad) or 1 (15 bits/pad). */
bool input_device_decode_gamepad_chain_samples(
    const uint8_t *samples, size_t sample_count, uint8_t sample_mode,
    uint8_t gamepad_count, volatile sidewiber_report_t *out_reports);

/* Decode the 11-clock / 33-bit sample sequence used by the SideWinder FFB
 * Wheel. The 3-bit samples are ordered chronologically from bit 0 upward.
 * Returns false when the Wheel packet parity check fails. */
bool input_device_decode_wheel_samples(uint64_t samples,
                                       volatile sidewiber_report_t *out);

/* Decode the two RX FIFO words produced by read_wheel.pio: one complete
 * 24-bit word followed by a 9-bit MSB-aligned tail word. */
bool input_device_decode_wheel_fifo_words(uint32_t first_word,
                                          uint32_t tail_word,
                                          volatile sidewiber_report_t *out);

#endif
