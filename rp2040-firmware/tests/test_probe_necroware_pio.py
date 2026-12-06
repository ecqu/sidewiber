#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
pio = (root / "vendor/sidewinder_probe.pio").read_text()
main = (root / "main.c").read_text()

# Count PIO instructions before the C SDK block. Labels/comments are ignored.
program = pio.split("% c-sdk {")[0].split(".program sidewinder_probe", 1)[1]
instructions = []
for raw in program.splitlines():
    line = raw.split(";", 1)[0].strip()
    if not line or line.endswith(":"):
        continue
    if line.startswith(".wrap") or line.startswith(".define"):
        continue
    instructions.append(line)
assert len(instructions) <= 32, f"PIO program exceeds instruction memory: {len(instructions)}"
assert "set pins, 1 [31]" in instructions
assert "nop [7]" in instructions
assert "pull block" in instructions
assert instructions.count("jmp y-- id_trigger_pre") == 1
assert instructions.count("jmp x-- id_tail_skip") == 1
assert instructions.count("jmp capture") == 1

# Simulate the readID callback positions and the PIO tail count for FFP.
def pio_loop_iterations(initial: int) -> int:
    # RP2040 JMP X-- / Y-- checks the original value and decrements always.
    count = 0
    value = initial & 0xFFFFFFFF
    while True:
        old = value
        value = (value - 1) & 0xFFFFFFFF
        count += 1
        if old == 0:
            break
    return count

for packet_len in (11, 16, 33, 48):
    rise = packet_len // 2 - 1
    fall = rise + 2
    tail = packet_len - (fall + 1)
    assert pio_loop_iterations(rise) == rise + 1
    assert pio_loop_iterations(tail - 1) == tail
    assert rise + 1 + 2 + tail == packet_len

assert "busy_wait_us(3000u)" in main
assert "pio_sm_put_blocking(gameport_pio, gameport_sm, timing);" in main
print(f"Necroware PIO program budget: {len(instructions)}/32 instructions; timing simulations: PASS")
