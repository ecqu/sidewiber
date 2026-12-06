# Sidewiber Force Feedback — Wheel backend notes

> These notes preserve the implementation progression. Earlier statements about
> features not yet included describe earlier development stages; later sections
> supersede them. The current build is the complete 0.5.0 Wheel backend described
> by the full document.

## Scope

The Wheel force-feedback output path is derived from the supplied
`Adapt-FFB-Joy-Wheel-FFB-Patch-v6` sources and subsequent validated Wheel
changes. It is implemented as a separate backend from the FFB Pro path.

It keeps FFP and Wheel command formats separate. FFP continues to use the
existing B5/C5 engine. The Wheel backend emits F0 SysEx, F1 parameter changes,
F2 effect operations and selected F3 device controls through the shared
nonblocking UART transport.

## Included Wheel behavior

| Host PID operation | Wheel-side behavior | Confidence/source status |
|---|---|---|
| Create effect | Allocates Wheel effect ID 2..40; maps five advertised periodic types | Ported from v6 mapping |
| Device startup | F3 Reset, four F1 setup messages, F3 Reset | Same sequence as v6 `FfbwheelEnableInterrupts()` |
| Set Effect | F0 waveform SysEx; finite duration uses 2 ms time units and packed 7-bit bytes | F0 packet layout ported from `cmd_f0_wave_t` |
| Set Periodic | F1 amplitude, period and Y-offset updates | Magnitude/gain mapping and period/Y-offset previously exercised in user's AVR Wheel work |
| Set Effect gain change | Recalculates amplitude from cached raw magnitude and emits F1 if needed | Ported from v6 live-gain behavior |
| Device Gain | F1 device gain 0..127 from USB gain 0..255 | Previously physically confirmed by user on AVR Wheel firmware |
| Start / Start Solo / Stop | F2 Start / Stop; Start Solo first sends F3 Stop-All | F2 encoding from v6 |
| Free block | F2 Free; Free-All sends F3 Stop-All and F2 Free for ID 0x7f | Mirrors v6 `FfbHandle_BlockFree` dispatch intent |
| Device Stop-All / Reset | F3 0x6a / full startup sequence after Reset | Retained by v4 regression-isolation notes; Reset replays Wheel configuration |

The Wheel backend does not send the F1 periodic-phase update. The saved v6
regression-isolation notes explicitly rolled that feature back because the
phase mapping was not physically verified. F3 Enable, Disable, Pause and
Continue are also not emitted; Reset and Stop-All are retained.

## Step 3.1 Linux PID descriptor correction

The Wheel HID descriptor includes the Set Envelope output report even though
the Wheel backend does not yet translate attack/fade values. This is a Linux
HID-PID requirement: `hid-pidff` clears `FF_PERIODIC` if the descriptor has no
Set Envelope report. Without it, `fftest` can still print waveform names
(Square/Sine/Triangle/Saw) from the Set Effect type usages, but a periodic
effect upload fails with `EINVAL`. The Wheel F0 waveform template already
uses full-level attack/fade endpoints, so ignoring the host's default full-level
envelope report preserves the current basic periodic implementation.

This correction does not add Constant, Ramp, Spring, Damper, Inertia, Friction
or Rumble support. Those reports/effect usages remain unadvertised until their
Wheel mappings are implemented and tested.

## Correct duration packing

The AVR helper `UsbUint16ToMidiUint14_Time()` returns a packed representation:
low 7-bit MIDI byte in bits 0..6 and high 7-bit MIDI byte in bits 8..14. The
F0 SysEx struct is serialized as little-endian bytes. The RP2040 backend must
therefore serialize the high duration byte from `duration14 >> 8`, not
`duration14 >> 7`. The host test checks 500 ms as bytes `7a 01` and infinite
duration as `00 00`.

## Startup timing

The original AVR project called Wheel initialization after successful device
identification. The RP2040 Wheel profile has compile-time selection rather
than runtime identification, so `main.c` waits for the first parity-valid
Wheel input packet. It then notifies the backend from the main loop (not the
PIO ISR), which queues the startup MIDI sequence once. A host FFB request can
also trigger the same sequence if it arrives first. A later host Device Reset
clears the local effect allocation and replays the full initialization stream,
not just the F3 Reset command. The transport handles the 100 ms post-F3 reset
guard and 1 ms gaps without blocking USB servicing.

## Build

On CachyOS/Fish:

```fish
set -gx PICO_SDK_PATH /home/q/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5
cmake -S . -B build-wheel-ffb-step32 -DSIDEWIBER_INPUT_PROFILE=WHEEL
cmake --build build-wheel-ffb-step32 -j (nproc)
```

The UF2 is `build-wheel-ffb-step32/sidewiber.uf2`.

## Step 3.2 host-test status

`./tests/run-host-tests.sh` passes with both GCC
and Clang. It covers the FFP input regressions, Wheel input regressions, FFP
FFB engine/MIDI tests and Wheel FFB packet tests. The Wheel FFB tests use a
mocked transport and verify F0/F1/F2/F3 bytes, startup dispatch, finite duration
conversion, periodic live gain, Constant Force sign/magnitude/direction and
gain scaling, effect allocation/free, and unsupported effect rejection.

No Pico SDK or ARM cross compiler is available in the creation environment, so
this package does not include a new UF2. A full RP2040 build and all physical
Wheel FFB behavior must be checked on the user's CachyOS setup and hardware.

## Step 3.1 periodic physical test (previously completed)

The user has confirmed that the periodic sine/other waveform and rumble effects
physically move the Wheel on the RP2040 firmware. That is the hardware-tested
baseline carried forward into Step 3.2.

## Step 3.2 first Constant Force physical test

1. Build the `WHEEL` profile and flash its UF2.
2. Use the documented USB → 12 V → GamePort connection order.
3. Confirm Wheel input and the previously working periodic/rumble effects.
4. Confirm Linux now advertises Constant Force and `fftest` accepts its upload.
5. Use Linux FeedbackTester with a very low magnitude and low device gain.
6. Test a short positive constant force, stop it, then a short negative force.
   Keep a firm hand on the wheel and clear pinch points.

That restriction applied to the earlier Step 3.2 validation image. Later
sections document the subsequent Ramp, Spring, Damper and Inertia additions.
Friction, periodic phase updates and non-reset F3 enable/disable/pause/continue
controls remain excluded from the current backend.


## Step 3.2 — signed Constant Force

Step 3.2 adds Constant Force to the Wheel profile. This is based on the public
`ej113/adapt-ffb-joy` `micro_pinout_wheeltest2_LOG` alpha1 reference branch,
not on a claim that the branch is the user's missing private v7/v8 revision.
The user's clarification is recorded: v7/v8 were local development revisions
on top of the original project and are not currently available for comparison.

### HID descriptor

The Wheel effect type list is now ordered as Constant, Square, Sine, Triangle,
Saw Up and Saw Down. The descriptor also includes the PID Set Constant output
report. This lets Linux expose `FF_CONSTANT` rather than rejecting that effect
at upload time. Existing periodic usages are shifted by one in the Wheel-only
PID effect-type array; the backend mapping was updated to match. The FFP
profile's descriptors and mapping are unchanged.

### Wheel MIDI mapping

The constant F0 payload uses the alpha1 `FFW_MIDI_Effect_ConstantForce_t`
layout: common header, unknown2, attack level/time, magnitude, fade time/level,
and force direction. The initial template sets full-level magnitude, neutral
attack/fade, and positive direction. The finite duration uses the same packed
7-bit time serialization as the periodic F0 packet.

The PID Set Constant report contains a signed little-endian 16-bit magnitude.
The implementation clamps it to -255..255 and maps its absolute value to
0..127 by halving. Positive direction maps to Wheel `0x00`; negative maps to
`0x7f`. Updates are sent as F1 attribute `0x06` (magnitude) and `0x09` (force
direction). Unlike the minimal alpha1 reference, this RP2040 port also applies
the per-effect Set Effect gain to the signed magnitude, using the same 0..255
gain model as its periodic handler.

This mapping is now covered by host packet tests, including positive,
negative, zero, and changed per-effect gain. Host packet tests do not establish
physical output. The first hardware test should use very low device gain and
short, small-magnitude constant force in both directions. Keep a firm hand on
the wheel and clear pinch points.

### Explicitly not included

- Ramp force.
- Spring, Damper, Inertia and Friction.
- Dynamic attack/fade translation.
- Periodic phase updates.
- Unverified F3 enable/disable/pause/continue controls.
- Any assumed or reconstructed content from the missing private v7/v8 files.


## Step 3.3 — Spring and Damper condition effects

Step 3.3 advertised Spring and Damper in the Wheel-only HID effect-type list
and added the PID Set Condition output report to the Wheel descriptor. At that
stage it did not add Inertia or Friction. Step 3.4 subsequently adds Inertia,
while Friction remains unadvertised.

The Wheel-side MIDI mapping is adapted from Ed Wilkinson's public
`ej113/adapt-ffb-joy` `micro_pinout_wheeltest2_LOG` alpha1 reference:

- Spring maps to Wheel effect type `0x08`; Damper maps to `0x09`.
- The F0 condition template carries the Wheel's known coefficient defaults
  and `unknown4 = 3e 3f 3e 3f` bytes.
- For Set Condition parameter block offset 0, positive coefficient maps to
  F1 address `0x06` using `(((63 - coefficient / 2) & 0x7f) << 8) | 0x007d`.
- Negative coefficient maps to F1 address `0x03` using
  `((64 + coefficient / 2) & 0x7f) << 8`.
- Parameter block offset 1 is ignored. The reference explicitly assumes the
  first condition block represents steering when one or two blocks are sent.
- Center-point offset, positive/negative saturation, and dead band are not
  translated. This is a limited one-axis prototype, not a complete PID
  condition-effect implementation.

The descriptor exposes the Spring/Damper types so Linux can upload them. The
user subsequently confirmed that `fftest` accepted and started Spring and
Damper requests on the RP2040 build. This confirms host upload/play integration;
the detailed physical force curve still needs evaluation. The public alpha1
code is a separate reference and is not the missing private v7/v8 revision
from the user's earlier development. The working Step 3.2 periodic, rumble and
Constant Force code is retained.

### Step 3.3 build and test

Use a new build directory to preserve previous firmware images:

```fish
set -gx PICO_SDK_PATH /home/q/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5
cmake -S . -B build-wheel-ffb-step33 -DSIDEWIBER_INPUT_PROFILE=WHEEL
cmake --build build-wheel-ffb-step33 -j (nproc)
```

The UF2 is `build-wheel-ffb-step33/sidewiber.uf2`.

Host tests pass with GCC and Clang. They verify the condition F0 template,
Spring/Damper F1 coefficient updates, ignore behavior for parameter block
offset 1, and the previous FFP/Wheel regression paths. Physical Spring/Damper
force and feel remain to be verified at low gain with the wheel securely held
and clear of pinch points.

### Isolating effects with Linux fftest

`fftest` starts an effect when a number is selected; it does not automatically
stop the previously selected effect before starting the next one. This is
consistent with Linux's multiple-simultaneous-effect model. For an isolated
Spring or Damper test, exit `fftest` after the test to send the stop events for
its allocated effects, then start a fresh test session. Otherwise earlier
Periodic, Constant or Rumble effects may continue alongside the selected
condition effect. This is host utility behavior, not by itself evidence of a
Wheel firmware fault.


## Step 3.4 — Ramp and Inertia

Step 3.4 appends Ramp and Inertia to the Wheel-only HID effect type list,
preserving the existing first eight usage indices. The Wheel descriptor already
contains Set Ramp and Set Condition reports; this step enables their respective
new effect usages and routes their report data to the Wheel backend.

### Ramp waveform

Ramp maps to Wheel MIDI effect type `0x05`, which is also used for the Wheel's
sawtooth types. The backend distinguishes it by USB PID effect type (usage 9),
so a Set Periodic report for a sawtooth cannot be misapplied to Ramp.

The Wheel wiki documents the Ramp F0 layout as start level `y1`, ramp delta,
end level `y2`, envelope endpoints and midpoint. Set Ramp's signed start/end
values are scaled by the PID per-effect gain, converted from signed force
coordinates to Wheel 0..127 positions, and translated into F1 updates:

- `0x07`: ramp start level
- `0x0b`: ramp end level
- `0x0a`: midpoint offset
- `0x02`: direction flag

**Direction requires hardware verification.** The Wheel wiki prose says
increasing is `0x40` and decreasing is `0x00`, while its explicit formula says
`(end < start) ? 0x40 : 0x00`. The Step 3.4 implementation follows the
explicit formula. The first test should use a short, low-magnitude Ramp with
clearly increasing and decreasing endpoints.

### Inertia condition

Inertia maps to Wheel MIDI effect type `0x0a` and uses the same F0 condition
structure and positive/negative coefficient F1 mapping as the Step 3.3
Spring/Damper implementation. As with those effects, only parameter block
offset 0 is translated; center offset, saturation and dead-band are not.

### Friction remains excluded

The Wheel wiki documents a distinct short F0 friction structure, but the
available source does not establish a sufficiently reliable live coefficient
update mapping. Friction therefore remains unadvertised rather than exposing
an effect that cannot be meaningfully controlled.

### Step 3.4 tests and build

Host tests cover effect-usage indices, Inertia F0 and positive/negative F1
coefficients, Ramp F0 defaults, Ramp F1 start/end/midpoint/direction packets,
and the previous FFP/Wheel regression paths. Both GCC and Clang host suites
pass. These tests validate host-to-Wheel packet generation, not physical Ramp
or Inertia force behavior.

Build with the same CachyOS/Pico SDK settings in a new directory:

```fish
set -gx PICO_SDK_PATH /home/q/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5
cmake -S . -B build-wheel-ffb-step34 -DSIDEWIBER_INPUT_PROFILE=WHEEL
cmake --build build-wheel-ffb-step34 -j (nproc)
```

The UF2 is `build-wheel-ffb-step34/sidewiber.uf2`. The user's
previous build instructions needed `CMAKE_POLICY_VERSION_MINIMUM=3.5` for the
Pico SDK 2.0.0 picotool sub-build.

For the first physical test, keep master gain low and test Ramp and Inertia
separately. Ramp must be tested in both directions. Inertia should be tested
with a small steering movement and confirmed to feel acceleration-dependent,
not merely like a static Spring or velocity Damper. Exit `fftest` between
separate tests because it leaves earlier uploaded effects playing until its
cleanup path runs.
