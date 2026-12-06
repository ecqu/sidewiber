# Later adapt-ffb-joy Wheel research

## What was available for comparison

The locally supplied Wheel source archive is the user's `Adapt-FFB-Joy-Wheel-FFB-Patch-v6.zip`, plus the subsequent local periodic/gain and envelope patches already saved with the project. No local v7/v8 archive was present in the supplied files at the time of this comparison.

The official `tloimu/adapt-ffb-joy` repository README lists public firmware versions through `v0.5.0beta1` (November 2023) and describes `v0.4.0` as enabling future SideWinder FF Wheel support but not released on that page. It does not list a numbered v7 or v8 release:

- https://github.com/tloimu/adapt-ffb-joy

There is, however, a useful public contributor fork branch:

- https://github.com/ej113/adapt-ffb-joy/tree/micro_pinout_wheeltest2_LOG
- Wheel source: https://github.com/ej113/adapt-ffb-joy/blob/micro_pinout_wheeltest2_LOG/ffb-wheel.c
- Wheel header: https://github.com/ej113/adapt-ffb-joy/blob/micro_pinout_wheeltest2_LOG/ffb-wheel.h

This should not be called an official v8 release. The Wheel author published alpha1 firmware separately in discussion #54. A later commenter guessed that `micro_pinout_wheeltest2_LOG` was the alpha1 source branch, but the author did not confirm that exact branch identity. Treat it as a closely relevant experimental reference, not a proven version-number match. The source carries Saku Kekkonen and Ed Wilkinson copyright notices and an MIT-style license header.

## What the public experimental branch adds

Compared with the local v6 Wheel source:

- `FfbwheelSetConstantForce()` converts signed USB magnitude into a 7-bit Wheel magnitude plus a direction value (positive direction `0x00`, negative direction `0x7f`).
- `FfbwheelSetCondition()` adds mappings for positive and negative coefficients for Spring, Damper and Inertia. It uses only parameter block offset zero and assumes the relevant direction/block arrangement; this is a prototype mapping, not a fully general PID condition implementation.
- `FfbwheelSetPeriodic()` is empty in this branch. The local v6 source and later local periodic patch are more complete for periodic waveforms.
- `FfbwheelSetEnvelope()` and `FfbwheelSetRampForce()` are also empty in this branch.

The accompanying upstream discussion reports an Assetto Corsa proof of concept based on streamed signed constant force and variable damper coefficients, with Spring/Inertia and device gain/control commands also working. The author explicitly describes the scope as limited to games using a similar small set of DirectInput effects; it is not a full implementation for older arcade-style games.

Discussion: https://github.com/tloimu/adapt-ffb-joy/discussions/54

A later discussion comment describes Spring/Damper/Inertia response curves as four coordinate pairs `(xi, yi)`, which opens a path for a fuller condition implementation. It also discusses neutral/center coordinate values and saturation/extrapolation.

## How to combine the sources

Do not replace the local v6 periodic implementation with the experimental fork wholesale. A sensible future merge is:

1. Keep the local v6 periodic waveform F0/F1 code, checksum handling, and subsequent periodic/gain fixes.
2. Port the experimental branch's signed Constant Force mapping as a separate Wheel backend operation.
3. Port the positive/negative coefficient mapping for Spring/Damper/Inertia behind explicit effect-type checks, then extend it using the documented four-point curve model only after tests.
4. Add and test the appropriate HID reports/usages before advertising each new effect to Linux.
5. Keep Friction, dynamic envelopes and Periodic phase disabled until separately implemented and hardware-verified. Ramp can be implemented from the Wheel wiki even though the public alpha1 C handler is empty; Inertia can use the alpha1 one-axis condition mapping.

## Current RP2040 correction: why Sine upload failed

The Step 3 Wheel descriptor exposed waveform effect types and Set Periodic, but omitted Set Envelope. Linux's `drivers/hid/usbhid/hid-pidff.c` explicitly clears `FF_PERIODIC` when it cannot find the Set Envelope report. This causes a confusing symptom: `fftest` may print the waveform names from the Set Effect effect-type usages, yet a periodic upload still fails with `EINVAL`.

Step 3.1 adds the Set Envelope report to the Wheel descriptor. The Wheel backend accepts but currently ignores the dynamic envelope values; the F0 waveform defaults already contain full-level attack/fade endpoints. This is only the descriptor prerequisite for basic periodic uploads, not a full envelope port.

Kernel source reference:

- https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux.git/+/035ec4a71cb8020a927c123bbe75c2f88d614986/drivers/hid/usbhid/hid-pidff.c

Relevant logic: `pidff_init_fields()` calls `PIDFF_FIND_FIELDS(set_envelope, PID_SET_ENVELOPE, 1)` and clears `FF_PERIODIC` when that report is missing.

## Remaining source gap

The user's remembered v7/v8 work may be a local patch series or unpublished ZIP rather than a numbered public upstream release. It was not present in the supplied archive/library search. If those exact sources are found, compare them before implementing the experimental fork's constant/condition code; they may contain later fixes to the prototype.


## User clarification about the missing v7/v8 work

The user clarified on 2026-12-04 that v7 and v8 were their own development
revisions on top of the original `adapt-ffb-joy`, not public upstream releases.
They include fixes beyond the uploaded v6 source, but the user cannot currently
re-upload those files. Therefore the exact v7/v8 changes are not known and must
not be described as recovered or reproduced. The public `ej113` alpha1 branch
is a separate experimental reference only.

## RP2040 Step 3.2 Constant Force port

The RP2040 Wheel profile now selectively ports the public alpha1 Constant Force
path while retaining the user's v6-derived periodic implementation:

- Wheel effect usage ordering: Constant, Square, Sine, Triangle, Saw Up, Saw Down.
- Set Constant HID output report is added to the Wheel descriptor.
- Constant F0 packet uses MIDI effect type `0x06` and the alpha1 structure.
- Signed Set Constant magnitude maps to F1 address `0x06`; sign maps to F1
  address `0x09` (`0x00` positive, `0x7f` negative).
- The RP2040 implementation applies PID per-effect gain to the 7-bit magnitude;
  that scaling is an explicit extension of the minimal alpha1 handler.

The Set Constant upload and MIDI packet construction pass host regression
tests. The user later confirmed that Constant Force upload/play works on the
Wheel. The alpha1 condition handler was subsequently ported for Spring, Damper
and Inertia in Steps 3.3 and 3.4.


## RP2040 Step 3.4 Ramp and Inertia additions

The Step 3.4 port adds Wheel Ramp and Inertia while retaining the v6-derived
periodic implementation and the public alpha1 Constant/Spring/Damper pieces:

- Ramp is advertised as the ninth Wheel PID effect usage and uses Wheel MIDI
  effect type `0x05`. Its F0 payload uses the special Ramp layout documented
  in the Wheel wiki. Set Ramp values update F1 start (`0x07`), end (`0x0b`),
  midpoint (`0x0a`) and direction (`0x02`).
- Inertia is advertised as the tenth Wheel PID effect usage and uses Wheel MIDI
  effect type `0x0a`. It shares the four-point condition F0 layout and the
  alpha1 positive/negative coefficient updates used for Spring/Damper. Only
  parameter block offset 0 (steering) is translated.
- Friction remains hidden: the wiki describes its short F0 template, but the
  inspected references do not provide a reliable Set Condition/live-update
  mapping for it.

The Wheel wiki contains a direction ambiguity for Ramp: prose says increasing
uses `0x40` and decreasing `0x00`, while its explicit formula says
`(end < start) ? 0x40 : 0x00`. Step 3.4 follows the explicit formula and marks
the direction bit for physical verification. Host tests establish packet bytes
only; they do not prove the mechanical response.
