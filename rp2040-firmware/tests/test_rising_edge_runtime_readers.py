#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text()
main = (root / "main.c").read_text()
ffp_old = (root / "vendor/read_joystick.pio").read_text()
wheel_old = (root / "vendor/read_wheel.pio").read_text()
ffp_new = (root / "vendor/read_joystick_rising.pio").read_text()
wheel_new = (root / "vendor/read_wheel_rising.pio").read_text()

# Alternatives are opt-in and independently selectable.
assert 'option(SIDEWIBER_FFP_RISING_EDGE_READER' in cmake
assert 'option(SIDEWIBER_WHEEL_RISING_EDGE_READER' in cmake
assert '"Use the experimental Necroware rising-edge FFB Pro runtime reader" OFF' in cmake
assert '"Use the experimental Necroware rising-edge Wheel runtime reader" OFF' in cmake
assert 'SIDEWIBER_FFP_RISING_EDGE_READER=1' in cmake
assert 'SIDEWIBER_WHEEL_RISING_EDGE_READER=1' in cmake

# Each alternate waits for initial high, then samples after the rising edge.
for src, label in ((ffp_new, "read_rising_sample:"),
                   (wheel_new, "wheel_rising_sample:")):
    code = src.split("% c-sdk", 1)[0]
    assert "wait 1 gpio 3" in code
    pos = code.index(label)
    body = code[pos:]
    assert "wait 0 gpio 3\n    wait 1 gpio 3" in body
    assert "in pins, 3" in body

# New readers preserve the existing FIFO shifts/packing thresholds.
assert "sm_config_set_in_shift(&c, true, true, 24);" in ffp_new
assert "sm_config_set_in_shift(&c, true, true, 24);" in wheel_new
assert "read_rising_sample" in ffp_new and "set x, 15" in ffp_new
assert "wheel_rising_sample" in wheel_new and "set x, 10" in wheel_new
assert "push block" in wheel_new

# Old code remains present and selected by default when each macro is absent.
assert "#if defined(SIDEWIBER_FFP_RISING_EDGE_READER)" in main
assert "&read_joystick_rising_program" in main
assert "&read_joystick_program" in main
assert "#if defined(SIDEWIBER_WHEEL_RISING_EDGE_READER)" in main
assert "&read_wheel_rising_program" in main
assert "&read_wheel_program" in main
assert "wait 0 gpio 3" in ffp_old and "in pins, 3" in ffp_old
assert "wait 0 gpio 3" in wheel_old and "in pins, 3" in wheel_old

# Both generated PIO programs are registered with the build.
assert "vendor/read_joystick_rising.pio" in cmake
assert "vendor/read_wheel_rising.pio" in cmake

print("Optional FFB Pro/Wheel rising-edge readers: PASS (defaults preserved, FIFO contracts retained)")
