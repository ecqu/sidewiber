#!/usr/bin/env python3
"""0.5.7: configurable retrigger gap, fresh-frame HID reporting."""
import re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text()
config = (root / "config.h").read_text()
main = (root / "main.c").read_text()
dbg_h = (root / "debug_serial.h").read_text()
dbg_c = (root / "debug_serial.c").read_text()

readers = {
    "vendor/read_joystick.pio": "gap_loop",
    "vendor/read_joystick_rising.pio": "read_rising_gap",
    "vendor/read_wheel.pio": "gap",
    "vendor/read_wheel_rising.pio": "wheel_rising_gap",
}
for name, gap in readers.items():
    src = (root / name).read_text()
    code = "\n".join(l.split(";", 1)[0].rstrip() for l in src.split("% c-sdk", 1)[0].splitlines())
    sdk = src.split("% c-sdk", 1)[1]
    # gap count arrives through TX once; the program wraps *after* that pull
    first = [l.split(";")[0].strip() for l in code.splitlines()
             if l.split(";")[0].strip() and not l.strip().startswith(";")]
    first = [l for l in first if not l.startswith(".program")]
    assert first[0] == "pull block", (name, first[:2])
    assert first[1] == ".wrap_target", (name, first[:3])
    assert first[-1] == ".wrap", (name, first[-1])
    # packet IRQ at the final edge, then the gap, then wait for the consumer
    assert "irq nowait 0" in code and "irq wait 0" not in code
    assert "mov x, osr" in code
    assert f"{gap}:\n    nop [7]\n    jmp x-- {gap}\n    wait 0 irq 0" in code, name
    assert "nop [31]" not in code, name
    assert code.index("irq nowait 0") < code.index("mov x, osr") < code.index("wait 0 irq 0")
    # TX must exist: RX join would leave no FIFO for the gap word
    assert "PIO_FIFO_JOIN_NONE" in sdk and "PIO_FIFO_JOIN_RX" not in sdk, name
    n = sum(1 for l in code.splitlines()
            if (c := l.split(";")[0].strip()) and not c.startswith(".") and not c.endswith(":"))
    assert n <= 32, (name, n)

# C side hands every reader its gap word exactly once, before the SM runs
assert '#include "retrigger_gap.h"' in main
for dev, hz in (("FFP", "1000000u"), ("WHEEL", "1000000u"),
                ("PP", "2000000u"), ("GAMEPAD", "1000000u")):
    assert f"sw_gap_count(SIDEWIBER_RETRIGGER_US_{dev}, {hz})" in main, dev
assert main.count("sw_gap_count(") == 4
# gamepad: count word first, gap word second (matches the two pulls)
i = main.index("stream_sample_count - 1u));")
assert "sw_gap_count(SIDEWIBER_RETRIGGER_US_GAMEPAD" in main[i:i + 400]

# defines: global value with per-device overrides, in config.h and CMake
for dev, default in (("FFP", "700u"), ("WHEEL", "700u"), ("GAMEPAD", "700u"), ("PP", "1700u")):
    assert f"#define SIDEWIBER_RETRIGGER_US_{dev} SIDEWIBER_RETRIGGER_US\n" in config
    assert f"#define SIDEWIBER_RETRIGGER_US_{dev} {default}" in config
    assert f"SIDEWIBER_RETRIGGER_US_{dev}" in cmake
assert "SIDEWIBER_RETRIGGER_US=${SIDEWIBER_RETRIGGER_US}u" in cmake
assert "Measured on real hardware" in config
assert "must be a whole number of microseconds" in cmake

# hid_task: sends on fresh frames only; filter stays on a fixed tick
assert "static volatile uint32_t report_fresh;" in main
assert re.search(r"if \(valid\)\s*\+\+report_fresh;", main)
assert "#define SW_HID_TICK_US 1000u" in main
hid = main[main.index("static void hid_task(void)\n{\n    if (!usb_started)\n        return;\n    if (tud_suspended())"):]
hid = hid[:hid.index("\n#endif\n\n#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)\nstatic void run_ffp_handshake")]
assert "hid_invalidate_sent();" in hid          # suspend / unmount forces a resend
assert "const uint32_t fresh = report_fresh;" in hid
assert hid.index("const uint32_t fresh = report_fresh;") < hid.index("report_snapshot(")
assert "tud_hid_n_report(pad, REPORT_ID_INPUT_JOYSTICK" in hid
assert "if (tud_hid_n_report(" in hid           # bookkeeping only after a successful send
assert "memcmp(snapshot, hid_sent_data" in hid   # filter-driven changes are still sent
assert hid.count("input_filter_make_snapshot_for_profile(") == 1
assert hid.index("SW_HID_TICK_US") < hid.index("input_filter_make_snapshot_for_profile(")

# debug serial reports the real rates
assert "uint32_t reports;" in dbg_h and "DBG_FRAME" in dbg_h
assert "rep/s=" in dbg_c and "period[min/avg/max us]=" in dbg_c
assert "DBG_FRAME(time_us_32());" in main and "DBG_INC(reports);" in main

print("retrigger gap and fresh-frame HID wiring checks: PASS")
