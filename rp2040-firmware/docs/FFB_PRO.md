# Sidewinder Force Feedback Pro backend

The FFB Pro profile uses the dedicated PID HID descriptor, `ffb_engine.c`, `ffb_midi.c`, and the nonblocking serial transport in `ffb_transport.c`. It is deliberately separate from the FFB Wheel backend.

## Transport and reset behavior

- GamePort MIDI is sent at 31,250 baud.
- Commands are queued through a 4096-byte nonblocking transport rather than waiting synchronously in USB callbacks. Parameter updates (`B5 ... A5` messages) are latest-value-wins: a newer update overwrites an older unsent one for the same effect and parameter.
- Complete logical MIDI messages are paced with a 1 ms gap; Device Reset has an additional 75 ms stabilization delay before normal FFB Pro commands resume.
- The Wheel transport uses a separate 100 ms post-reset guard.
- Device reset is followed by disabling the SideWinder's native auto-centering behavior.
- On USB suspend the engine sends Stop All; on unmount it discards queued messages and resets the device.
- Effect-define SysEx checksums are masked to 7 bits (an unmasked sum of 0 once produced the invalid byte `0x80`).
- The artificial trigger-kick effect is not enabled. It previously risked reusing a stale effect ID after reset.

## Input processing

- The normal FFB Pro packet decoder is preserved as a profile-specific path.
- X/Y, throttle/slider and Rotation-Z are filtered separately so the full travel is retained while reducing raw jitter.
- HID reports are prepared from a consistent input snapshot before the USB report is sent.
- Once a stick has produced 32 frames that pass the odd-parity check, frames that fail it are discarded and count against the link, so an unplugged stick is detected and the device re-discovers.

## Force-feedback implementation

The FFB Pro descriptor advertises the PID reports used by its backend, including effect creation, effect updates, envelope/condition/periodic/constant/ramp reports, effect operations, block free, device control and gain. The MIDI engine owns the SideWinder-side effect state and command conversion.

The Spring response uses the tuned A21 lookup curve in `spring_curve_a21.h`; the design comparison is in [`SPRING_CURVE.md`](SPRING_CURVE.md). The firmware also retains the reset guard, message pacing and periodic-gain corrections that were developed and physically exercised on the FFB Pro.

## Validation and maintenance

The host suite links tests against the real FFB Pro engine and MIDI encoder while mocking only the physical transport boundary. This checks report handling and command generation, but it does not simulate the joystick's mechanics. The FFB Pro has been physically tested with the adapter, including force-feedback effects.

When changing this backend, preserve the current PID report IDs and the separation between USB callbacks, effect-state handling and queued MIDI transport. Do not copy Wheel-specific MIDI packet formats into the FFB Pro backend.
