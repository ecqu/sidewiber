#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
pio = (root / "vendor/sidewinder_probe.pio").read_text()

# This alternative must not mix in the Linux A0-fall / 45us algorithm.
assert "busy_wait_us(3000u)" in main
assert "SW_ID_KICK_DELAY_US" not in main
assert "gameport_gpio_irq_callback" not in main
assert "gpio_set_irq_enabled_with_callback" not in main
assert "SW_ID_START_TIMEOUT_US 200u" in main

# Necroware's DigitalOutput keeps the trigger in output mode and toggles it
# high at rise, then low at rise+2. PIO owns the entire clock schedule.
# The production probe runs at 2MHz, so preserve the trigger's 20us high
# duration as 32 + 8 cycles rather than a single 20-cycle delay.
assert "set pins, 1 [31]" in pio
assert "nop [7]" in pio
assert "set pins, 1 [19]" not in pio
assert "set pins, 0" in pio
assert "set pindirs, 0" not in pio
assert "wait 1 gpio 3" in pio
assert "jmp y-- id_trigger_pre" in pio
assert "set pins, 1               ; readID(): m_trigger.setHigh()" in pio
assert "set pins, 0               ; readID(): m_trigger.setLow()" in pio
assert "jmp x-- id_tail_skip" in pio
assert "irq set 3" in pio and "irq set 2" in pio and "irq set 5" in pio

print("Necroware readID trigger schedule and PIO-owned clock count: PASS")
