![FeedbackTester](feedbacktester.png)


# Feedback Tester for Linux — v5

A native Linux replacement for Microsoft's Windows Forms / DirectInput Feedback Tester. It uses Tkinter and Linux EV_FF through `python-evdev`.

## v5: correct default direction for a steering wheel

Version 4 defaulted the force direction to 0° (down/Y). That was a poor default for a conventional one-axis steering wheel, whose force actuator normally acts along the horizontal X axis. Two source comparisons identify the better default:

- The original Windows program initializes its direction selector to **East** (`Tag = "2,0"`, i.e. positive X).
- The Linux `fftest` sine example sets `direction = 0x4000`, documented in its source as **along X axis**. In this application’s angle convention, that is 90°.

Version 5 therefore defaults to **90°**. If force direction feels reversed or ineffective on a particular wheel, stop the effect and try **270°**. The app now prints the direction in its terminal diagnostic line.

The Linux convention shown in the GUI is: 0° down, 90° left, 180° up, 270° right. For a single-axis wheel, 90° and 270° both lie along the horizontal X axis, with opposite polarity.

## Effect parameter handling

- Pressing **Play** stops and unloads the previous effect, then uploads a fresh effect using the values currently visible in the controls.
- Changing a parameter while an effect is running uploads a replacement effect under a fresh ID, stops the old ID, starts the new ID, and frees the old slot.
- Effect gain is applied in software to the effect's force parameters before upload. For a sine effect, terminal output shows the requested magnitude and scaled magnitude, e.g. `sine magnitude 4500 -> 0` at 0% gain.
- Direction, duration, waveform, and repeat changes also recreate the running effect.
- A reported effect ID of `0` is valid: Linux effect slots are zero-indexed, and the first free slot is commonly reused after the previous effect is unloaded.

## Gain controls

- **Effect gain (%)** is the original application's per-effect gain, approximated by scaling the effect's force values before upload. At 0%, the generated sine/constant/ramp/rumble force levels should be zero.
- **Device master gain (%)** sends Linux `FF_GAIN`, a device-wide setting. A driver may accept the event without that proving a perceptible motor response.

## Device support

The supplied `fftest` output reported Constant, Periodic, Ramp, Rumble, Gain, and Autocenter. It rejected Spring and Damper with `EINVAL`; those effects should not be assumed to work on this controller/driver combination.

## Requirements

- Linux kernel with a force-feedback driver exposing `/dev/input/event*`.
- Python 3, Tkinter, and `python-evdev`.

On Arch/CachyOS:

```bash
sudo pacman -S --needed tk python-evdev
```

Then from this folder:

```bash
./run.sh
```

Or install the packages using:

```bash
./install-cachyos.sh
```

## Diagnostic test

1. Close older FeedbackTester instances.
2. Select **Sine wave**.
3. Set **Direction** to 90°, **Effect gain** to 0%, and **Device master gain** to 100%. Leave periodic magnitude at 4500 and offset at 0.
4. Press **Play**. The terminal should report `sine magnitude 4500 -> 0` and `direction 90°`. The wheel should produce no sine force.
5. Stop, set Effect gain to 100%, and press Play again. It should report `sine magnitude 4500 -> 4500`.
6. If the force axis/direction is still not right, stop and retry at 270°. Keep one hand on the wheel and keep Stop accessible.

The application reports what it submits to the Linux input API; it cannot confirm the wheel firmware actually renders those values. Physical testing on the target wheel is still required.

## Safety

Force feedback can move the wheel unexpectedly. Keep a hand on the wheel, clear pinch points, start with low force values, and keep Stop accessible.
