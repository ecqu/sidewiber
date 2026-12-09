from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text()
main = (root / "main.c").read_text()

# Option exists, defaults ON, is wired to the compiler and the linker.
assert 'option(SIDEWIBER_WATCHDOG' in cmake
assert 'timeout in milliseconds' in cmake.lower()
assert "SIDEWIBER_WATCHDOG=1" in cmake
assert "hardware_watchdog" in cmake

# Watchdog starts before discovery and is fed in BOTH loops, so a controller
# that is slow to appear can never trip it.
entry = main[main.index("int main(void)"):]
assert entry.index("watchdog_enable(SIDEWIBER_WATCHDOG_MS, true)") < entry.index("next_probe_start_us = time_us_32()")
assert entry.count("watchdog_update();") == 2
first_loop = entry[entry.index("while (!usb_started)"):]
assert first_loop.index("watchdog_update();") < first_loop.index("discovery_task();")

# Nothing blocks long enough to starve a 2 s watchdog: the only long sleep is
# the 400 ms FFP handshake.
import re
sleeps = [int(m) for m in re.findall(r"sleep_ms\((\d+)u?\)", main)]
assert max(sleeps) <= 400, sleeps
print("watchdog wiring checks: PASS (enabled before discovery, fed in both loops, no sleep > 400 ms)")
