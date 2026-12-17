#ifndef SIDEWIBER_RETRIGGER_GAP_H
#define SIDEWIBER_RETRIGGER_GAP_H

#include <stdint.h>

/* The PIO readers idle between a packet's final clock edge and the next
 * trigger pulse in a loop of `nop [7]; jmp x--`: 9 PIO cycles per iteration,
 * run count + 1 times. The loop count is loaded once into the OSR by the CPU
 * (`mov x, osr` restarts the loop for every packet).
 *
 * sw_gap_count() converts a gap in microseconds into that loop count for a
 * state machine clocked at pio_hz. The result is rounded UP to a whole
 * iteration, with a floor of one iteration (9 cycles). The gap actually seen
 * on the wire is that loop plus a handful of fixed cycles for the instructions
 * around it, so the requested value is a minimum, never less. */
#define SW_GAP_LOOP_CYCLES 9u

static inline uint32_t sw_gap_count(uint32_t gap_us, uint32_t pio_hz)
{
    const uint64_t cycles = ((uint64_t)gap_us * pio_hz) / 1000000u;
    uint32_t iterations = (uint32_t)((cycles + SW_GAP_LOOP_CYCLES - 1u) /
                                     SW_GAP_LOOP_CYCLES);
    if (iterations < 1u)
        iterations = 1u;
    return iterations - 1u;
}

/* Cycles the loop really takes for a given count (for tests and debug text). */
static inline uint32_t sw_gap_cycles(uint32_t count)
{
    return (count + 1u) * SW_GAP_LOOP_CYCLES;
}

#endif
