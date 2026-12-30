# Changelog

## 0.5.8 — GamePad as a Game Pad, one-bit GamePads, silent-device retry

- A device that sends nothing at all now gets the digital-mode activation sequence, and keeps getting it until it answers. It was only sent when a scan returned at least a fragment, so a silent controller looped in discovery forever.
- A GamePad that powers up in one-bit mode (15 clocks per pad, data on D0 only) is classified directly, as Necroware does; it used to be sent into an ID query it does not answer, so discovery looped. A GamePad already in three-bit mode works as before. No way was found to switch a pad from one mode to the other on demand.
- Chains of up to four pads are recognised in both modes without depending on the ID query: one-bit chains (15 to 60 samples, data on D0 only) directly, and three-bit chains of three or four pads (15 or 20 samples) after three ID queries without an answer, when every pad's parity holds. Tested with simulated packets only for three and four pads.
- A GamePad answer must repeat on three consecutive scans before it is trusted, so a chain whose second pad is slow to power up is not taken for a single pad.
- The GamePad (and each chained pad) enumerates as a Generic Desktop **Game Pad** instead of a Joystick. Buttons 1-8 and Start match the kernel `sidewinder` driver's `BTN_A ... BTN_TR, BTN_START`. The pad's M button is **Select** (`-DSIDEWIBER_GAMEPAD_BUTTON10=MODE` for `BTN_MODE`), and the d-pad is a **hat switch** (`-DSIDEWIBER_GAMEPAD_DPAD=AXES` for digital X/Y). Stored joystick-style button bindings need redoing.
- The Precision Pro retrigger default is 3000 us again (`-DSIDEWIBER_RETRIGGER_US_PP=<us>` to change).

## 0.5.7 — Faster GamePort polling, HID reports on fresh frames

- GamePort poll rate: every PIO reader (FFB Pro, Wheel, Precision Pro, GamePad) used to idle a fixed 2.1 ms (FFP/Wheel), 3.0 ms (PP) or 3.1 ms (GamePad) after each packet, copied from Necroware's conservative cooldown, and only started counting after the CPU had handled the packet. That alone capped polling at about 300-480 Hz. The idle is now a minimum time counted from the packet's final clock edge, set at build time per device with `SIDEWIBER_RETRIGGER_US_FFP`, `_WHEEL`, `_GAMEPAD` and `_PP` (defaults 700, 700, 700 and 1700 us); `SIDEWIBER_RETRIGGER_US` covers every device without its own value. Measured on hardware: FFB Pro and Wheel work at 350 us and fail (enumeration loop) at 250 us; GamePad and a 2-pad chain work at 250 us; Precision Pro fails at 350-1000 us, runs jittery at 1200 us, and is usable from 1300 us; its packet takes about 300 us, so its default of 1700 us polls at about 500 Hz, half of the others. The measured limits are listed in `config.h`. USB reports stay capped at 1000/s, so there is no need to go below about 700 us.
- The packet IRQ is raised at the final edge (`irq nowait`), and before the next trigger the PIO waits for the CPU/DMA to finish with the packet (`wait 0 irq 0`), so a slow handler delays the next poll instead of desynchronising it.
- The gap loop count is handed to each PIO program once through the TX FIFO. The FFP, Wheel and Precision Pro readers no longer join the FIFOs into one 8-word RX (the GamePad readers already used 4+4); FFP/Wheel need two words per packet and the PP/GamePad streams are drained by DMA.
- HID reports are now sent when a new valid packet has arrived, the stale flag changed, the filtered output changed, or the host just (re)started listening, instead of being repeated every USB frame. The input filter's timers assume a call rate of about 1 kHz, so it is stepped on a fixed 1 ms tick regardless of the packet rate.
- Debug serial: the STAT line gains `rep/s` (HID reports actually sent) and `period[min/avg/max us]` (time between packets over the last interval), and an `EVT ... retrigger gap` line shows the configured value at start.
- New `tools/pio_gap_sim.py` runs the assembled PIO programs against a simulated controller and CPU and checks gap, word counts and handshake (`python3 tools/pio_gap_sim.py build-0.5.7`).

## 0.5.6 — Wheel effects no longer grow in force

- Documentation rewritten: README, Wheel force-feedback reference (replaces the step-by-step development notes), architecture runtime behavior, FFB Pro and diagnostics notes.
- Wheel: periodic effects (sine, square, triangle, sawtooth) no longer ramp up while playing. The wave definition's envelope fade level defaults to full scale, so the force started at the effect's amplitude and rose toward 127. The fade level now follows the amplitude, in the F0 definition and with an F1 write to address 9 after each amplitude change. Found with the `wf1` debug command: `wf1 <id> 9 <amplitude>` stopped the growth. A host-supplied envelope (experimental option) is left alone. Constant Force and Ramp are unchanged.
- Debug serial: the STAT line now names the profile (FFP/FFW/PP/GP), shows cumulative good/bad frame totals for every profile, and shows what the controller last sent: FIFO words for the FFP and Wheel, per-sample digits for the Precision Pro and GamePad.

## 0.5.5 — Wheel duration fix, wf1 debug command

- Wheel: finite durations above 32766 ms no longer wrap. The two 7-bit time bytes hold at most 32766 ms, and a 60000 ms effect (the Linux tester default) used to be sent as 27232 ms; it is now clamped. Infinite (0xffff) is unchanged.
- Debug serial: `wf1 <id> <addr> <value>` sends one Wheel F1 parameter write through the normal encoder (correct checksum and flag byte), so envelope and other parameters can be tried on a running effect without reflashing. See "Wheel envelope experiments" in docs/DEBUG_SERIAL.md.

## 0.5.4 — Debug serial port, FFP disconnect detection

- New `SIDEWIBER_DEBUG_SERIAL` build option (default OFF): adds a USB serial port next to the normal HID device on the Force Feedback Pro, Wheel and Precision Pro personalities. It logs every MIDI message sent to the controller, every HID output/feature report received from the host, once-a-second frame statistics (rate, valid/invalid, link penalty, FFP parity counters and raw FIFO words, queue depth, drops, coalesced updates) and connection events, and accepts commands including `tx <hex>` to inject raw MIDI. See docs/DEBUG_SERIAL.md. Non-blocking; compiles to nothing when OFF.
- FFB Pro: once a controller has produced 32 frames that pass the odd-parity check, frames that fail it are discarded and counted as bad link frames, so an unplugged or noisy FFB Pro can be detected and handled by the stale/restart logic. Until trust is earned every frame is shown as before, so an unexpected frame layout cannot blank a working stick. `SIDEWIBER_FFP_RUNTIME_PARITY` still enforces parity from the first frame.
- Transport: optional trace hook and coalesced-update counter.

## 0.5.3 — Fix spurious restart in 0.5.2

- Fix a race in the 0.5.2 restart-on-disconnect check that could reboot the device within about a second of USB starting, so it flickered on and off the bus and never stayed enumerated. The PIO frame IRQ updates `last_frame_us` at any moment; if it landed between reading the clock and reading the stamp, the unsigned subtraction wrapped to ~71 minutes and the controller looked silent. Age is now computed by a tested helper (`link_timing.h`) that reads the stamp first and treats a newer stamp as age 0. The same race existed, harmlessly, in the 0.5.1 neutral-report check and is fixed there too.
- A restart now needs the silence to persist for a further 150 ms, re-measured, so no single observation can trigger it.

## 0.5.2 — Disconnect handling, FFB latency, Wheel device control

- Controller disconnect: a Wheel frame in which every line reads the same level (what an idle/unplugged port gives) is no longer accepted. Previously it passed the parity check and reported phantom buttons, full steering and full pedals.
- Leaky-bucket link quality: frames only count as fresh while fewer than about a quarter of recent frames are bad, so a noisy half-connected port is treated like a missing one.
- `SIDEWIBER_RESTART_ON_DISCONNECT` (default ON, 2 s): when a controller that was streaming stops responding, detach from USB and restart so identification, digital-mode handshake and USB personality are redone exactly as at power-up. Gated on having seen a valid frame since boot, so a controller that never worked cannot cause a restart loop.
- FFB latency: parameter updates (FFB Pro B5 and Wheel F1) are latest-value-wins in the transport queue. A still-unsent update for the same effect/parameter is overwritten in place instead of queued behind a backlog. Start/stop/free/define/reset are ordering barriers, and a message already leaving the UART is never modified.
- Wheel: Enable/Disable Actuators and Pause/Continue are now implemented (emulated with the verified Stop-All and F2 Start; see docs/FORCE_FEEDBACK.md).
- Wheel: an effect with gain 0 on a condition type (spring/damper/inertia) is no longer played. Linux hid-pidff disables autocenter this way and it previously stayed at full strength on the Wheel.
- Experimental, default OFF: `SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE` (neutral wave template and Set Envelope translation with unverified F1 addresses).
- Per-version build directory in the documented build command.

## 0.5.1 — Review fixes and robustness

Hardware-tested on FFP, FFW, Precision Pro, GamePad and GamePad chain.

- Fix FFB Pro SysEx checksum: mask to 7 bits so a sum of 0 no longer emits the invalid byte `0x80` (about 1 in 128 effect definitions).
- X/Y now reach the full 0..1023 range when the controller does (the hysteresis follower previously capped them at 4..1019).
- Stop forces when the USB host suspends (Stop All) or detaches (queue discarded, device reset).
- Reserve FFB queue headroom for condition updates, as already done for other parameter updates.
- Bound the DMA wait inside the PIO IRQ and re-arm on timeout instead of risking a permanent IRQ spin.
- Release buttons/hat and recentre X/Y when the controller stops producing valid frames (0.5 s).
- Remote wakeup only on a new button/hat/direction press, rate limited.
- Tear-free report hand-off between the PIO IRQ and the USB task (seqlock).
- Hardware watchdog (`SIDEWIBER_WATCHDOG`, default ON, 2 s).
- Optional, default-OFF `SIDEWIBER_FFP_RUNTIME_PARITY` to reject corrupt FFB Pro frames.

## 0.5.0 — Sidewiber project baseline

This is the first independently branded and cleaned Sidewiber release. It packages the validated multi-device firmware baseline formerly tracked as Sidewiber the 0.5.0 baseline, without changing the SideWinder packet formats, validated input decoders, FFB backend behavior, or USB product IDs.

- Give the project, CMake target, UF2 output and USB manufacturer string the Sidewiber identity; use concise controller model names in USB product strings to avoid a duplicated brand in host device names.
- Set firmware version to `0.5.0` and output `sidewiber.uf2`.
- Rename CMake options and firmware compile-time switches to the `SIDEWIBER_*` namespace.
- Make the active multi-device firmware the project root and remove obsolete A22 binary/rebuild artifacts, duplicate legacy sources, historical intermediate modules, and superseded step ZIP material.
- Retain the complete active source, PIO readers, USB descriptors, FFB modules, host tests, GPL-3.0 license, and focused development documentation.
- Preserve the existing development VID/PIDs for continuity: `CAFE:4004`, `4005`, `4006`, `4007`, `4008`, and `400A`.

### Functional baseline carried into 0.5.0

- FFB Pro and FFB Wheel input/force-feedback paths.
- Precision Pro input-only path.
- Classic SideWinder GamePad with ten buttons, two digital axes, and one-to-four independent HID interfaces for a chain.
- Two chained GamePads have been physically tested together.
- Host regression suite covers input decoding, profile detection, FFB packet translations, PIO/DMA source invariants and descriptor construction.

### Known limitations at 0.5.0 (hot-plug since addressed in 0.5.2)

- Precision Pro cold-start detection remains a known issue requiring further physical verification; the runtime reader selection must not be changed casually.
- FreeStyle Pro is recognized as unsupported and remains detached.
- The 33-sample/one-bit Wheel format is recognized but is not enumerated because its dedicated runtime reader is not implemented.
- Three- and four-GamePad physical chains are covered by host tests but have not yet been physically confirmed.
- Hot-swapping a GamePort controller after USB enumeration was not implemented.

### 0.5.0 packaging and USB-name refinement

- Remove adapter photographs and hardware-design assets from the source archive.
- Replace the inaccurate single-upstream lineage statement with attribution to original PicoWinder, PicoWinder FFB PRO, adapt-ffb-joy, Necroware GamePort Adapter, and the Linux kernel SideWinder driver.
- Keep the USB manufacturer string as `Sidewiber` and remove the repeated brand from product strings. Linux should now display names such as `Sidewiber Force Feedback Wheel`, `Sidewiber Force Feedback Pro`, `Sidewiber Precision Pro`, and `Sidewiber GamePad`.
