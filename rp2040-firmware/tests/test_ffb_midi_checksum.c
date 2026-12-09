/* Every byte of an FFB Pro SysEx between F0 and F7 must be a 7-bit MIDI data
 * byte, and the checksum must make the 7-bit sum of the payload zero. */
#include <stdio.h>
#include <string.h>
#include "ffb_midi.h"
#include "ffb_transport.h"

static uint8_t last[64];
static size_t last_len;

bool ffb_transport_enqueue(const uint8_t *data, size_t length)
{
    memcpy(last, data, length);
    last_len = length;
    return true;
}
uint16_t ffb_transport_occupancy(void) { return 0u; }

static int check(const char *what)
{
    uint8_t sum = 0u;
    if (last_len < 8u || last[0] != 0xf0u || last[last_len - 1u] != 0xf7u) {
        printf("FAIL %s: malformed sysex framing\n", what);
        return 1;
    }
    for (size_t i = 1u; i + 1u < last_len; ++i) {
        if (last[i] > 0x7fu) {
            printf("FAIL %s: data byte %zu = 0x%02x is not 7-bit\n", what, i, last[i]);
            return 1;
        }
    }
    for (size_t i = 5u; i + 1u < last_len; ++i)
        sum = (uint8_t)(sum + last[i]);
    if ((sum & 0x7fu) != 0u) {
        printf("FAIL %s: payload+checksum mod 128 = %u\n", what, sum & 0x7fu);
        return 1;
    }
    return 0;
}

int main(void)
{
    int failures = 0;
    unsigned cases = 0u;

    for (unsigned strength = 0u; strength < 128u; ++strength) {
        for (unsigned offset = 0u; offset < 128u; ++offset) {
            Effect e;
            memset(&e, 0, sizeof e);
            e.type = MIDI_ET_SPRING;
            e.strength_x = (uint8_t)strength;
            e.offset_x = (uint16_t)offset;
            ffb_midi_reset_allocator();
            if (ffb_midi_define_effect(&e) < 0) { puts("FAIL define spring"); return 1; }
            failures += check("spring");
            ++cases;
        }
    }
    for (unsigned gain = 0u; gain < 128u; ++gain) {
        for (unsigned amp = 0u; amp < 128u; ++amp) {
            Effect e;
            memset(&e, 0, sizeof e);
            e.type = MIDI_ET_SINE;
            e.gain = (uint8_t)gain;
            e.amplitude = (uint16_t)amp;
            e.sample_rate = 100u;
            e.frequency = 1u;
            ffb_midi_reset_allocator();
            if (ffb_midi_define_effect(&e) < 0) { puts("FAIL define sine"); return 1; }
            failures += check("sine");
            ++cases;
        }
    }
    if (failures) {
        printf("ffb-midi checksum tests: FAIL (%d of %u definitions)\n", failures, cases);
        return 1;
    }
    printf("ffb-midi checksum tests: PASS (%u definitions, all data bytes 7-bit)\n", cases);
    return 0;
}
