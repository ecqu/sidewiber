#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
prod = (root / "vendor/sidewinder_probe.pio").read_text()
diag = (root / "vendor/sidewinder_probe_diag.pio").read_text()
extra = (root / "vendor/read_extra_controllers.pio").read_text()
ffp = (root / "vendor/read_joystick.pio").read_text()
wheel = (root / "vendor/read_wheel.pio").read_text()
main = (root / "main.c").read_text()
cmake = (root / "CMakeLists.txt").read_text()

def instruction_count(source: str) -> int:
    source = source.split("% c-sdk", 1)[0]
    result = 0
    for line in source.splitlines():
        code = line.split(";", 1)[0].strip()
        if not code or code.startswith(".") or code.endswith(":"):
            continue
        result += 1
    return result

def code_only(source: str) -> str:
    return "\n".join(line.split(";", 1)[0].rstrip() for line in source.splitlines())

# Necroware readBits() waits for initial CLK-high, then the next rising edge
# and extracts D0-D2. Both AUTO probes now follow that order.
for source in (prod, diag):
    code = code_only(source)
    assert "capture:\n    wait 1 gpio 3\n    wait 0 gpio 3\n    wait 1 gpio 3\n    in pins, 3\n    push block" in code

# The Precision Pro runtime readers (3-bit and 1-bit) use rising-edge samples.
extra_code = code_only(extra)
for label, width in (("precision3_sample:", "3"),
                     ("precision1_sample_first32:", "1"),
                     ("precision1_sample_last16:", "1"),
                     ("gamepad_sample:", "3")):
    pos = extra_code.index(label)
    snippet = extra_code[pos:pos+100]
    assert "wait 0 gpio 3\n    wait 1 gpio 3\n    in pins, %s" % width in snippet

# The PP's pre-ID discovery packet length must not select its runtime reader.
# Once the ID exchange completes, always use the known-good 16x3 PP reader;
# keep FFP's proven reader and Wheel's reader unchanged.
normalized_main = " ".join(main.split())
pp_start = main.split("} else if (profile == DEVICE_PROFILE_PRECISION_PRO)", 1)[1].split("} else {", 1)[0]
assert "stream_sample_mode = 3u" in pp_start
assert "stream_sample_count = 16u" in pp_start
assert "&read_precision_3bit_program" in pp_start
assert "read_precision_1bit_program" not in pp_start
assert "(void)sample_mode" in pp_start
assert "start_selected_device(DEVICE_PROFILE_PRECISION_PRO, 3u, 0u)" in normalized_main
assert "precision3_packet:\n    set pins, 1 [31]\n    nop [7]\n    set pins, 0\n    set x, 15\n    wait 1 gpio 3" in extra_code
assert "precision1_packet:\n    set pins, 1 [31]\n    nop [7]\n    set pins, 0\n    set x, 31\n    wait 1 gpio 3" in extra_code
assert "pull block\n    mov y, osr\n    pull block\ngamepad_packet:\n    mov x, y\n    set pins, 1 [19]\n    set pins, 0\n    wait 1 gpio 3" in extra_code
assert "pio_sm_put_blocking(gameport_pio, gameport_sm,\n                                (uint32_t)(stream_sample_count - 1u))" in main
assert "stream_sample_count = (uint16_t)(((sample_mode == 3u) ? 5u : 15u) *\n                                             gamepad_count)" in main
assert "profile == DEVICE_PROFILE_GAMEPAD || profile == DEVICE_PROFILE_PRECISION_PRO" in normalized_main
assert "&read_joystick_program" in main
assert "wait 0 gpio 3\n    in pins, 3\n    wait 1 gpio 3" in code_only(ffp)
assert "wait 0 gpio 3\n    in pins, 3\n    wait 1 gpio 3" in code_only(wheel)

# Production and diagnostic AUTO probes must use the same 2MHz sample
# phase. Their 20us initial trigger pulses are encoded as 32 + 8 cycles.
assert main.count("probe_program_offset, 2000000u") == 2
assert "probe_program_offset, 1000000u" not in main
assert "read_precision_3bit_program_init(gameport_pio, gameport_sm, offset, 2000000u" in normalized_main
for source in (prod, diag):
    assert "set pins, 1 [31]" in source and "nop [7]" in source
    assert instruction_count(source) == 32
    assert instruction_count(source) <= 32
assert "sidewinder_probe_diag_program_init" in main
assert "&sidewinder_probe_diag_program" in main
assert "vendor/sidewinder_probe_diag.pio" in cmake

print("Necroware rising-edge capture and fixed 16x3 post-ID Precision Pro routing tests: PASS (probe PIO %d/32)" % instruction_count(diag))
