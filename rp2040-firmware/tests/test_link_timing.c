#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "link_timing.h"

int main(void)
{
    /* Ordinary ages. */
    assert(sw_age_us(1000u, 400u) == 600u);
    assert(sw_age_us(500000u, 0u) == 500000u);

    /* The race that broke 0.5.2: the IRQ stored a stamp a few microseconds
     * AFTER the clock was read. The naive subtraction wraps to ~71 minutes. */
    {
        uint32_t now = 1000000u, stamp = 1000005u;
        uint32_t naive = (uint32_t)(now - stamp);
        assert(naive > 4000000000u);                 /* the bug */
        assert(sw_age_us(now, stamp) == 0u);         /* the fix */
    }

    /* Correct across the 32-bit timer wrap. */
    assert(sw_age_us(100u, 0xffffff00u) == 356u);
    assert(sw_age_us(0x00000010u, 0xfffffff0u) == 0x20u);
    /* ...and a future stamp across the wrap is still age 0. */
    assert(sw_age_us(0xfffffff0u, 0x00000010u) == 0u);

    /* Thresholds used by the firmware stay well inside the valid range. */
    assert(sw_age_us(2000000u + 7u, 7u) == 2000000u);
    assert(sw_age_us(0x7fffffffu, 0u) == 0x7fffffffu);

    puts("link timing tests: PASS (no wrap on a newer stamp, correct across timer wrap)");
    return 0;
}
