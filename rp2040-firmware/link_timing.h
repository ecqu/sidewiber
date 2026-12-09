#ifndef SIDEWIBER_LINK_TIMING_H
#define SIDEWIBER_LINK_TIMING_H

#include <stdint.h>

/* Age in microseconds of a timestamp that an interrupt handler may update at
 * any moment.
 *
 * The naive `(uint32_t)(now - stamp)` is wrong when the IRQ stores a new stamp
 * between the caller reading `now` and reading `stamp`: the stamp is then
 * slightly *newer* than `now`, the unsigned subtraction wraps, and the result
 * is about 4.29e9 us (71 minutes), i.e. "silent for an hour". That made the
 * restart-on-disconnect check fire spuriously in 0.5.2.
 *
 * Read the stamp first, then the clock, and treat a stamp from the future (a
 * difference that is negative as a signed 32-bit value) as age 0. Real ages
 * stay correct across the 32-bit timer wrap as long as they are under ~35
 * minutes, far beyond any threshold used here. */
static inline uint32_t sw_age_us(uint32_t now, uint32_t stamp)
{
    int32_t delta = (int32_t)(now - stamp);
    return (delta < 0) ? 0u : (uint32_t)delta;
}

#endif
