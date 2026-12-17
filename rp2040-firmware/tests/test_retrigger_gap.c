#include <assert.h>
#include <stdio.h>
#include "retrigger_gap.h"

/* gap in microseconds actually produced by the loop for a state machine
 * clocked at pio_hz */
static double loop_us(uint32_t count, uint32_t pio_hz)
{
    return (double)sw_gap_cycles(count) * 1e6 / (double)pio_hz;
}

int main(void)
{
    /* The loop is nop [7] + jmp: nine cycles, count + 1 passes. */
    assert(SW_GAP_LOOP_CYCLES == 9u);
    assert(sw_gap_cycles(0u) == 9u);
    assert(sw_gap_cycles(111u) == 1008u);

    /* 1 MHz readers (FFP, Wheel, GamePad): 9 us per iteration. */
    assert(sw_gap_count(1000u, 1000000u) == 111u);
    assert(sw_gap_count(2100u, 1000000u) == 233u);   /* roughly the 0.5.6 FFP gap */
    assert(sw_gap_count(3100u, 1000000u) == 344u);   /* roughly the 0.5.6 GamePad gap */
    /* 2 MHz reader (Precision Pro): 4.5 us per iteration. */
    assert(sw_gap_count(1000u, 2000000u) == 222u);
    assert(sw_gap_count(3000u, 2000000u) == 666u);   /* roughly the 0.5.6 PP gap */

    /* Floor of one iteration, even for 0 us. */
    assert(sw_gap_count(0u, 1000000u) == 0u);
    assert(sw_gap_count(1u, 1000000u) == 0u);
    assert(sw_gap_count(0u, 2000000u) == 0u);

    /* Monotonic, never below the request, less than one iteration above it. */
    uint32_t prev = 0u;
    for (uint32_t us = 0u; us <= 20000u; ++us) {
        const uint32_t c1 = sw_gap_count(us, 1000000u);
        const uint32_t c2 = sw_gap_count(us, 2000000u);
        assert(c1 >= prev);
        prev = c1;
        if (us >= 9u) {
            const double e1 = loop_us(c1, 1000000u) - (double)us;
            const double e2 = loop_us(c2, 2000000u) - (double)us;
            assert(e1 >= 0.0 && e1 < 9.0);
            assert(e2 >= 0.0 && e2 < 4.5);
        }
    }
    /* Largest allowed setting (100 ms) still fits the 32-bit OSR word. */
    assert(sw_gap_count(100000u, 2000000u) < 0x10000u);

    printf("retrigger gap tests: PASS (9-cycle loop, rounding, floor, 1 MHz and 2 MHz)\n");
    return 0;
}
