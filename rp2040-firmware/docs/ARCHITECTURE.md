# Firmware architecture

## Startup and USB ownership

1. RP2040 starts with USB detached in production AUTO mode.
2. PIO/DMA captures the normal GamePort packet.
3. `sidewinder_detect.c` classifies the packet length and uses the ID exchange when needed to disambiguate models.
4. A profile-specific validator must accept the packet before the firmware commits a supported profile.
5. The selected runtime reader and USB descriptors are configured, then TinyUSB is initialized.
6. The PIO reader polls the controller on its own (trigger, 16 or more clocks, then a configurable idle of `SIDEWIBER_RETRIGGER_US` counted from the final clock edge, then the next trigger). The main loop sends the matching HID report(s) whenever a new valid packet, a stale-flag change or a filtered-output change is pending, not on a fixed schedule.

Invalid or unsupported controllers remain unenumerated. The FreeStyle Pro identification path is intentionally fail-closed until a matching input/USB implementation exists.

## Module map

| Module | Responsibility |
|---|---|
| `main.c` | Startup, discovery state machine, PIO/DMA reader setup, USB attach and input polling |
| `sidewinder_detect.c/.h` | Packet-length/model classification and identification validation |
| `device_profile.c/.h` | Active controller profile and chained GamePad count |
| `input_device.c/.h` | Controller-specific packet decoding, including per-pad checksum and axes/buttons |
| `retrigger_gap.h` | Converts the retrigger gap in microseconds into the PIO gap-loop count |
| `input_filter.c/.h` | FFB Pro/Wheel report smoothing and snapshot generation |
| `usb_descriptors.c` | Runtime-selected USB device, configuration, interface and string descriptors |
| `usb_profile_descriptors_*.c` | Profile-specific HID/USB descriptor sets |
| `ffb_backend.c/.h` | Dispatch between the physical-device FFB backends and input-only profiles |
| `ffb_engine.c/.h`, `ffb_midi.c/.h` | FFB Pro PID state and SideWinder MIDI commands |
| `ffb_wheel_backend.c/.h` | Wheel-specific PID report translation and MIDI packets |
| `ffb_transport.c/.h` | Nonblocking, paced serial transport to the GamePort device; coalesces parameter updates |
| `link_timing.h` | Overflow-safe age of a timestamp written by the PIO interrupt |
| `debug_serial.c/.h`, `debug_text.h` | Optional debug serial port (MIDI trace, host reports, statistics, commands) |
| `vendor/*.pio` | PIO state machines for FFB handshake, packet readers and detection |

## SideWinder GamePad chain framing

Every classic GamePad contributes a 15-bit section. The 3-bit capture mode stores three data lines per clock, so a single controller appears as five triplets. The 1-bit fallback stores one D0 bit per clock, so a single controller appears as fifteen samples.

| Pads | 3-bit triplets | 1-bit samples | Total data bits |
|---:|---:|---:|---:|
| 1 | 5 | 15 | 15 |
| 2 | 10 | 30 | 30 |
| 3 | 15 | 45 | 45 |
| 4 | 20 | 60 | 60 |

The 15-bit sections are unpacked independently. Each section's even-XOR parity is checked before it is accepted. For a pad at offset `p = pad_index * 15`, the two digital axes are formed from the four direction bits:

```text
X = bit(p + 3) - bit(p + 2)
Y = bit(p + 0) - bit(p + 1)
```

The ten following bits map to A, B, C, X, Y, Z, left trigger, right trigger, Start and M. The decoded report is a separate `sidewiber_report_t` for every GamePad.

A chain of two GamePads has been tested physically. The host tests exercise one through four pads. Three- and four-pad physical chains remain to be verified. The 45- and 60-bit packet lengths retain the identification checks needed to avoid confusing a FreeStyle Pro packet with a three/four-pad chain.

## USB presentation

One physical RP2040 is one USB device. A GamePad chain is represented as a composite USB HID device with one HID interface and interrupt-IN endpoint per GamePad. Linux should consequently create a separate input/joystick device for each interface, not separate USB devices.

The same device PID (`CAFE:4008`) is used for one through four pads. Interface strings distinguish `GamePad 1` through `GamePad 4`.

## FFB isolation

Only the FFB Pro and FFB Wheel profiles select a force-feedback backend. Precision Pro and GamePad are input-only. The backend dispatcher rejects unsupported profiles so they cannot accidentally send MIDI actuator commands to an unrelated controller.

The FFB Pro and Wheel use separate USB PID report/descriptor configurations and separate backend translations. Keep their code paths independent when extending the GamePad or Precision Pro input paths.

## Runtime behavior

**Link quality.** Every frame handled by the PIO interrupt is valid or invalid. A leaky bucket (invalid +3, valid -1) flags the link bad above roughly 25% invalid frames. Frames only count as fresh while the link is good. Wheel frames where every line reads the same level, and FFB Pro frames that fail parity once a controller has proven its frames pass, are treated as invalid; this is what an unplugged port reads.

**Unplug.** With no fresh frame for 0.5 s the HID report is neutral (buttons and hat released, X/Y centered). After 2 s (`SIDEWIBER_DISCONNECT_MS`), and a 150 ms confirmation, the device detaches from USB and restarts into full discovery. This is gated on having seen a valid frame since boot so a controller that never worked cannot cause a restart loop. Timestamps shared with the interrupt are aged with `sw_age_us()`, which cannot wrap when the interrupt updates the stamp mid-read.

**Host gone.** On USB suspend the backend sends Stop All; on unmount it discards queued traffic and resets the device (FFB Pro) or sends Stop All (Wheel). Remote wakeup fires only on a new button, hat or direction press.

**FFB queue.** `ffb_transport_enqueue_coalesced()` lets a newer parameter update overwrite an older, still-unsent message for the same effect and parameter. Any plain enqueue (define, start, stop, free, reset) is an ordering barrier, and a message already leaving the UART is never modified.

**Watchdog.** Enabled before discovery and fed in both main loops; the longest blocking step is the 0.4 s FFB Pro handshake.

**Report hand-off.** The interrupt writes the live report under a sequence counter; the USB task retries a copy that overlapped an update.

## Build-time options

| CMake option | Purpose |
|---|---|
| `SIDEWIBER_INPUT_PROFILE=AUTO` | Normal automatic identification and delayed USB enumeration |
| `SIDEWIBER_INPUT_PROFILE=FFP` | Force the FFB Pro profile for recovery/testing |
| `SIDEWIBER_INPUT_PROFILE=WHEEL` | Force the FFB Wheel profile for recovery/testing |
| `SIDEWIBER_AUTO_DIAGNOSTIC=ON` | Temporary HID discovery monitor (`CAFE:4006`) |
| `SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=ON` | Early CDC-only serial monitor (`CAFE:400A`) |
| `SIDEWIBER_FFP_RISING_EDGE_READER=ON` | Select the tested FFB Pro rising-edge runtime reader |
| `SIDEWIBER_WHEEL_RISING_EDGE_READER=ON` | Select the tested Wheel rising-edge runtime reader |
| `SIDEWIBER_WATCHDOG`, `SIDEWIBER_RESTART_ON_DISCONNECT` | Both ON by default; see Runtime behavior |
| `SIDEWIBER_DEBUG_SERIAL=ON` | Add a USB serial port to the FFB Pro, Wheel and Precision Pro |
| `SIDEWIBER_FFP_RUNTIME_PARITY`, `SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE` | Experimental, OFF by default |

Use a new build directory after changing options. Both diagnostic personalities must be OFF for the production HID firmware.
