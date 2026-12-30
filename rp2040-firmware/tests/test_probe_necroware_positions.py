#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
pio = (root / "vendor/sidewinder_probe.pio").read_text()

# Necroware Sidewinder::readID() uses zero-based clock positions.
def schedule(normal_count: int):
    rise = normal_count // 2 - 1
    fall = rise + 2
    tail_skip = normal_count - (fall + 1)
    return rise, fall, tail_skip

assert schedule(16) == (7, 9, 6)    # FFB Pro / Precision Pro, 3-bit mode
assert schedule(48) == (23, 25, 22) # FFB Pro / Precision Pro, 1-bit mode
assert schedule(11) == (4, 6, 4)    # Wheel, 3-bit mode
assert schedule(33) == (15, 17, 15) # Wheel, 1-bit mode

# RP2040 JMP X-- / Y-- branches on the pre-decrement value: initial N
# executes N+1 iterations. The trigger positions are therefore reached after
# rise+1 and fall+1 rising edges, and exactly N normal edges precede ID data.
for n in (11, 16, 33, 48):
    rise, fall, tail = schedule(n)
    assert rise + 1 + 2 + tail == n

assert "uint8_t rise = (uint8_t)(normal_sample_count / 2u - 1u);" in main  # default Necroware position (GamePad init attempts override it)
assert "const uint8_t fall = (uint8_t)(rise + 2u);" in main
assert "normal_sample_count - (fall + 1u)" in main
assert "((uint32_t)(tail_skip - 1u) << 8)" in main
assert "out y, 8                 ; zero-based rise position" in pio
assert "out x, 8                 ; remaining normal samples minus one" in pio
assert "jmp y-- id_trigger_pre" in pio
assert "jmp x-- id_tail_skip" in pio

print("Necroware clock-position arithmetic and PIO pre-decrement loop counts: PASS")
