# Wheel force feedback

The Wheel backend (`ffb_wheel_backend.c`) translates Linux/Windows PID reports into the SideWinder Force Feedback Wheel's MIDI protocol. It is separate from the FFB Pro engine and shares only the serial transport. The packet formats come from adapt-ffb-joy (the AVR project and the Wheel development branch) and were corrected on hardware.

Messages sent to the wheel: `F0` effect definition (SysEx), `F1` parameter write, `F2` effect operation, `F3` device control.

## Effects

| PID effect | Wheel effect | Notes |
|---|---|---|
| Constant | `0x06` | Signed magnitude: absolute value halved to 0..127, direction `0x00`/`0x7f` |
| Square, Sine, Triangle, Saw up/down | `0x02`–`0x05` | Amplitude, period, offset |
| Ramp | `0x05` | Start, end, midpoint, direction |
| Spring, Damper, Inertia | `0x08`, `0x09`, `0x0a` | First condition block only |
| Rumble | — | Uses the periodic path |

Friction is not offered. Effect IDs 2..40 are allocated; unsupported types are rejected at creation.

## Host operations

| PID operation | Wheel side |
|---|---|
| Create effect | Allocate an ID |
| Set Effect | `F0` definition (first time), or live gain rescale |
| Set Periodic / Constant / Ramp / Condition | `F1` parameter writes |
| Device Gain | `F1` device gain, 0..255 to 0..127 |
| Start / Start Solo / Stop | `F2` Start / Stop; Solo sends `F3` Stop All first |
| Free block | `F2` Free; Free All sends `F3` Stop All and `F2` Free for ID `0x7f` |
| Stop All | `F3 6a` |
| Reset | Replays the full startup sequence (`F3 1d`, four `F1` setup writes, `F3 1d`) |
| Enable / Disable Actuators, Pause / Continue | Emulated, see below |

Startup is queued once, after the first valid input frame or the first host request, from the main loop (never the PIO interrupt). The transport paces messages with 1 ms gaps and a 100 ms guard after `F3` reset, without blocking USB.

## Encoding notes

- **Duration**: 2 ms units in two 7-bit bytes, high byte from `duration14 >> 8`. 500 ms is `7a 01`, infinite is `00 00`. The maximum is 32766 ms; longer durations are clamped (before 0.5.5 they wrapped, so 60000 ms played as 27 s).
- **`F1` parameters** are numbered by position in the `F0` body: duration 0, amplitude 7, period 10, offset 11, constant magnitude 6, constant direction 9, ramp start/end/midpoint/direction 7/11/10/2. A 14-bit time takes one slot. The flag bit and checksum follow the AVR encoder.
- **Conditions**: positive coefficient is `F1` address 6 with `(((63 - c/2) & 0x7f) << 8) | 0x7d`; negative is address 3 with `((64 + c/2) & 0x7f) << 8`. Center offset, saturation and dead band are not translated.
- **Ramp direction** follows the wiki's explicit formula `(end < start) ? 0x40 : 0x00`; its prose says the opposite. Not yet verified on hardware.

## Periodic fade level

The wave definition carries an envelope whose fade level defaults to full scale (`0x7f`). With a lower amplitude the force started at the amplitude and ramped up toward full scale, so every periodic effect grew while playing. Found on hardware with the debug `wf1` command: writing the amplitude to `F1` address 9 (fade level) stopped it. The fade level now equals the amplitude in the `F0` definition (`body[15]`) and is rewritten after every amplitude change. A host-supplied envelope (experimental option) is left alone. Constant and Ramp are unchanged.

## Emulated device control

The wheel's own `F3` codes for Enable/Disable Actuators and Pause/Continue are unknown (adapt-ffb-joy does not implement them either), so they use the verified primitives:

- The backend remembers which effects the host started and when.
- Disable and Pause send `F3` Stop All; starts that arrive meanwhile are remembered, not sent.
- Enable and Continue restart the remembered effects with `F2` Start, skipping finite effects that have already ended. A restarted effect begins again from its start.
- Stop All, Free and Stop forget the effect; Reset re-enables output.

If the real codes are captured they can replace this without any host-visible change.

## Autocenter

Linux turns autocenter off by running a Spring effect with gain 0. Condition effects take no gain on the wire, so an effect with gain 0 is simply not played, and starts when the gain is raised.

## Host and tool notes

- Linux `hid-pidff` drops periodic effects if the descriptor has no Set Envelope report, so the Wheel descriptor includes it. The report is ignored unless the experimental option is on.
- `fftest` does not stop an effect before starting the next one; exit it between tests, or earlier effects keep playing.
- Test at low master gain with the wheel held and clear of pinch points.

## Experimental envelope (`SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE`)

Uses a wave template with fade time 0 and translates Set Envelope to `F1` writes. The addresses (periodic: attack level 5, attack time 6, fade time 8, fade level 9; constant: 4, 5, 7, 8) are inferred from the numbering above; only periodic fade level (9) has been confirmed on hardware.

## Tests

Backend tests mock only the transport and check the exact `F0`/`F1`/`F2`/`F3` bytes, startup, durations, live gain, constant, condition and ramp mappings, device-control emulation and the fade-level behaviour. They do not establish physical force; use the debug serial port (`docs/DEBUG_SERIAL.md`) to compare what Linux sent with what the wheel received.
