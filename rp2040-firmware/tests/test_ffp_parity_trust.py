from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()

# The FFP runtime path must only start discarding frames after the controller
# has proven that its frames pass parity, so an unexpected layout can never
# blank a working stick.
irq = main[main.index("static void joystick_read_irq"):]
irq = irq[: irq.index("\nstatic ", 10)]
assert "SW_FFP_PARITY_TRUST" in main
assert re.search(r"#define SW_FFP_PARITY_TRUST\s+\d+u", main)
gate = "if (ffp_parity_good >= SW_FFP_PARITY_TRUST && !parity_ok)"
assert gate in irq
# the gate discards (valid = false) and does not decode the bad frame
after = irq[irq.index(gate):]
assert after.index("valid = false;") < after.index("input_device_decode_raw")
# trust is earned by passing frames only
assert "if (parity_ok) {" in irq and "++ffp_parity_good;" in irq
# the strict option still gates from the first frame
assert "valid = parity_ok && input_device_decode_raw(profile, raw, &report);" in irq
print("FFP parity-trust wiring checks: PASS (discard only after trust is earned; strict option unchanged)")
