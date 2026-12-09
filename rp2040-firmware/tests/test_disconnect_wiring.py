from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
cmake = (root / "CMakeLists.txt").read_text()

# Option exists, defaults ON, reaches the compiler.
assert "option(SIDEWIBER_RESTART_ON_DISCONNECT" in cmake
assert re.search(r'RESTART_ON_DISCONNECT\n?[^\n]*\n?[^)]*" ON\)', cmake) or '" ON)' in cmake
assert "SIDEWIBER_DISCONNECT_MS" in cmake

# A controller that never produced a valid frame must not cause a reboot loop.
body = main[main.index("static void connection_task(void)"):]
body = body[: body.index("\n}\n")]
assert "!input_frames_seen" in body
assert body.index("tud_disconnect()") < body.index("watchdog_reboot(")

# The restart threshold must be longer than the neutral-report threshold, so
# held inputs are released well before the device drops off the bus.
assert "#define SW_INPUT_STALE_US 500000u" in main
default_ms = int(re.search(r"SIDEWIBER_DISCONNECT_MS (\d+)", cmake).group(1))
assert default_ms * 1000 > 500000, default_ms

# Link quality: bad frames must not refresh the freshness timestamp.
end = main[main.index("static inline void report_write_end"):]
end = end[: end.index("\n}\n")]
assert "if (valid && penalty < SW_LINK_LIMIT)" in end
assert "last_frame_us = time_us_32();" in end
# Regression for the 0.5.2 spurious-restart bug: last_frame_us is written by
# the PIO IRQ, so it must never be subtracted from a clock that was read first.
assert "time_us_32() - last_frame_us" not in main
assert "frame_age_us()" in body and "sw_age_us(now, suspect_since_us)" in body
helper = main[main.index("static uint32_t frame_age_us(void)"):]
helper = helper[: helper.index("\n}\n")]
assert helper.index("const uint32_t stamp = last_frame_us;") < helper.index("time_us_32()")
assert "SW_DISCONNECT_CONFIRM_US" in main
print("disconnect handling wiring checks: PASS (gated restart, tud_disconnect before reboot, link-quality gate)")
