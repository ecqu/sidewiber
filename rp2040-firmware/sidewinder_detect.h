#ifndef SIDEWINDER_DETECT_H
#define SIDEWINDER_DETECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_profile.h"

typedef struct {
    device_profile_t profile;
    uint8_t sample_mode;       /* 1: one data bit per clock; 3: three bits */
    uint8_t gamepad_count;     /* 1..4 for chained GamePads, otherwise zero */
    uint16_t normal_bits;
    uint16_t identification_samples;
} sidewinder_detection_t;

/* Match the SideWinder packet-length table. For 16/48-sample FFP/Precision
 * Pro packets the normal packet length determines 3-bit/1-bit mode; the ID
 * capture distinguishes FFP from Precision Pro. Other ambiguous families
 * retain the ID-sample mode heuristic. Returns false for unsupported captures. */
bool sidewinder_classify(const uint8_t *normal_samples,
                         size_t normal_count,
                         const uint8_t *ident_samples,
                         size_t ident_count,
                         sidewinder_detection_t *result);

uint8_t sidewinder_guess_sample_mode(const uint8_t *samples, size_t count);

/* 15, 30, 45 or 60 samples whose D1/D2 carry no data of their own: one to four
 * one-bit GamePads. */
bool sidewinder_is_one_bit_gamepad_packet(const uint8_t *samples, size_t count);

/* 15 or 20 samples with per-pad parity: three or four GamePads in three-bit mode. */
bool sidewinder_is_three_bit_gamepad_chain(const uint8_t *samples, size_t count);


#endif
