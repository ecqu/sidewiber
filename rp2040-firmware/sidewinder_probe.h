#ifndef SIDEWINDER_PROBE_H
#define SIDEWINDER_PROBE_H

#include "hardware/pio.h"

void sidewinder_probe_program_init(
    PIO pio, uint sm, uint offset, uint freq,
    uint pin_trigger, uint pin_clk, uint pin_d0, uint pin_d1, uint pin_d2);

#endif
