#!/usr/bin/env python3
"""
Feedback Tester for Linux
Native replacement for Microsoft's old Managed DirectInput Feedback sample.

Uses Tkinter for the GUI and python-evdev for Linux EV_FF force feedback.
No effect is sent to the controller until the user presses Play.
"""

from __future__ import annotations

import tkinter as tk
from tkinter import messagebox, ttk

try:
    import evdev
    from evdev import ecodes, ff
    EVDEV_IMPORT_ERROR = None
except Exception as exc:  # show a useful in-app error if the package is missing
    evdev = None
    ecodes = None
    ff = None
    EVDEV_IMPORT_ERROR = exc


APP_TITLE = "Feedback Tester — Linux v5"
REPEAT_COUNT = 0x7FFF  # long-running repeated playback; Stop interrupts it
MAGNITUDE_MAX = 32767
DURATION_MAX_MS = 60000

# Linux EV_FF codes. Effects are offered only when the device advertises support.
EFFECT_DEFINITIONS = [
    ("Constant force", "FF_CONSTANT", "constant", None),
    ("Ramp force", "FF_RAMP", "ramp", None),
    ("Sine wave", "FF_PERIODIC", "periodic", "FF_SINE"),
    ("Square wave", "FF_PERIODIC", "periodic", "FF_SQUARE"),
    ("Triangle wave", "FF_PERIODIC", "periodic", "FF_TRIANGLE"),
    ("Sawtooth up", "FF_PERIODIC", "periodic", "FF_SAW_UP"),
    ("Sawtooth down", "FF_PERIODIC", "periodic", "FF_SAW_DOWN"),
    ("Spring", "FF_SPRING", "condition", None),
    ("Damper", "FF_DAMPER", "condition", None),
    ("Friction", "FF_FRICTION", "condition", None),
    ("Inertia", "FF_INERTIA", "condition", None),
    ("Rumble", "FF_RUMBLE", "rumble", None),
]

def _ecode(name: str, fallback: int | None = None) -> int | None:
    """Resolve a python-evdev code name, tolerating older package versions."""
    if ecodes is None:
        return fallback
    return getattr(ecodes, name, fallback)


def _clamp(value: int, low: int, high: int) -> int:
    return max(low, min(high, int(value)))


class FeedbackTester:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title(APP_TITLE)
        self.root.geometry("1020x760")
        self.root.minsize(900, 650)

        self.device = None
        self.device_path_by_label: dict[str, str] = {}
        self.supported_codes: set[int] = set()
        self.effect_modes: dict[str, dict] = {}
        self.effect_id: int | None = None
        self.effect_active = False
        self._confirmed_force_warning = False
        self._scale_records: dict[str, dict] = {}
        self._category_widgets: dict[str, list[tk.Widget]] = {}
        self._last_autocenter_setting: int | None = None
        self._uploaded_effect_type: int | None = None
        self._live_update_job: str | None = None
        self._closing = False

        # Defaults are deliberately conservative so the first test is gentle.
        defaults = {
            # Linux EV_FF replay length is finite (up to 65535 ms), so emulate
            # the original DirectInput infinite-duration effect with long repeats.
            "duration": 60000,
            # Match the original DirectInput sample's per-effect gain default.
            "effect_gain": 100,
            # Linux FF_GAIN is a separate, device-wide master control.
            "master_gain": 75,
            # Match the original DirectInput sample default (East / +X).
            # Linux fftest also uses 90 degrees (0x4000) for its X-axis sine test.
            "direction": 90,
            "constant_level": 4500,
            "ramp_start": 0,
            "ramp_end": 5000,
            "periodic_magnitude": 4500,
            "periodic_offset": 0,
            "periodic_period": 500,
            "periodic_phase": 0,
            "condition_positive_saturation": 10000,
            "condition_negative_saturation": 10000,
            "condition_positive_coefficient": -9000,
            "condition_negative_coefficient": 9000,
            "condition_deadband": 0,
            "condition_center": 0,
            "rumble_strong": 8000,
            "rumble_weak": 5000,
            "attack_time": 0,
            "attack_level": 0,
            "fade_time": 0,
            "fade_level": 0,
        }
        self.vars: dict[str, tk.IntVar] = {
            name: tk.IntVar(value=value) for name, value in defaults.items()
        }
        # Match the original sample: effects remain active until Stop is pressed.
        self.repeat_var = tk.BooleanVar(value=True)
        self.use_envelope_var = tk.BooleanVar(value=False)
        self.disable_autocenter_var = tk.BooleanVar(value=True)
        self.effect_name_var = tk.StringVar()
        self.device_label_var = tk.StringVar()
        self.status_var = tk.StringVar(value="Looking for force-feedback devices…")

        self._build_ui()
        self.root.protocol("WM_DELETE_WINDOW", self.close)

        if EVDEV_IMPORT_ERROR is not None:
            self._show_dependency_error()
        else:
            self.refresh_devices()

    def _build_ui(self) -> None:
        outer = ttk.Frame(self.root, padding=12)
        outer.pack(fill="both", expand=True)

        heading = ttk.Frame(outer)
        heading.pack(fill="x")
        ttk.Label(heading, text="Feedback Tester", font=("TkDefaultFont", 16, "bold")).pack(side="left")
        ttk.Button(heading, text="Refresh devices", command=self.refresh_devices).pack(side="right")

        device_row = ttk.Frame(outer)
        device_row.pack(fill="x", pady=(10, 6))
        ttk.Label(device_row, text="Controller:").pack(side="left")
        self.device_combo = ttk.Combobox(
            device_row, textvariable=self.device_label_var, state="readonly", width=64
        )
        self.device_combo.pack(side="left", fill="x", expand=True, padx=(8, 8))
        self.device_combo.bind("<<ComboboxSelected>>", self._on_device_selected)

        warning = ttk.Label(
            outer,
            text=("Force feedback can move a wheel or joystick unexpectedly. Keep a hand on the controller, "
                  "start gently, and keep the Stop button accessible."),
            wraplength=960,
            foreground="#9b3a16",
        )
        warning.pack(fill="x", pady=(2, 8))

        action_row = ttk.Frame(outer)
        action_row.pack(fill="x", pady=(0, 8))
        self.play_button = ttk.Button(action_row, text="Play effect", command=self.play_effect)
        self.play_button.pack(side="left")
        self.stop_button = ttk.Button(action_row, text="Stop", command=self.stop_effect, state="disabled")
        self.stop_button.pack(side="left", padx=(8, 0))
        ttk.Checkbutton(
            action_row,
            text="Repeat until Stop",
            variable=self.repeat_var,
            command=self._repeat_setting_changed,
        ).pack(side="left", padx=(16, 0))
        ttk.Checkbutton(
            action_row,
            text="Disable autocenter while connected",
            variable=self.disable_autocenter_var,
            command=self._autocenter_setting_changed,
        ).pack(side="left", padx=(16, 0))

        self.notebook = ttk.Notebook(outer)
        self.notebook.pack(fill="both", expand=True)

        self.general_tab = ttk.Frame(self.notebook, padding=12)
        self.effect_tab = ttk.Frame(self.notebook, padding=10)
        self.envelope_tab = ttk.Frame(self.notebook, padding=12)
        self.notebook.add(self.general_tab, text="General")
        self.notebook.add(self.effect_tab, text="Effect parameters")
        self.notebook.add(self.envelope_tab, text="Envelope")

        self._build_general_tab()
        self._build_effect_tab()
        self._build_envelope_tab()

        status = ttk.Label(outer, textvariable=self.status_var, relief="sunken", anchor="w", padding=5)
        status.pack(fill="x", pady=(8, 0))

    def _build_general_tab(self) -> None:
        self.general_tab.columnconfigure(0, weight=1)
        ttk.Label(
            self.general_tab,
            text=("Only effect types advertised by the selected Linux input device are offered. "
                  "Direction follows the Linux convention: 0° down, 90° left, 180° up, 270° right."),
            wraplength=900,
        ).grid(row=0, column=0, sticky="w", pady=(0, 12))

        self.effect_combo = ttk.Combobox(
            self.general_tab, textvariable=self.effect_name_var, state="readonly", width=32
        )
        self.effect_combo.grid(row=1, column=0, sticky="w", pady=(0, 14))
        self.effect_combo.bind("<<ComboboxSelected>>", self._on_effect_changed)

        self.general_scales = ttk.LabelFrame(self.general_tab, text="General parameters", padding=10)
        self.general_scales.grid(row=2, column=0, sticky="ew")
        self.general_scales.columnconfigure(1, weight=1)
        self._add_scale(self.general_scales, "Effect duration (ms/repeat)", "duration", 100, DURATION_MAX_MS, "general", 100)
        self._add_scale(self.general_scales, "Effect gain (%)", "effect_gain", 0, 100, "general", 1)
        self._add_scale(self.general_scales, "Device master gain (%)", "master_gain", 0, 100, "general", 1)
        ttk.Label(
            self.general_scales,
            text=("Effect gain scales only the effect generated here, matching the original Windows app. "
                  "Device master gain is the wheel-wide Linux FF_GAIN setting."),
            wraplength=850,
        ).pack(fill="x", padx=4, pady=(6, 4))
        self._add_scale(self.general_scales, "Direction (degrees)", "direction", 0, 359, "general", 1)

        self.device_info_label = ttk.Label(
            self.general_tab, text="No device selected.", wraplength=900, justify="left"
        )
        self.device_info_label.grid(row=3, column=0, sticky="w", pady=(14, 0))

    def _build_effect_tab(self) -> None:
        # Three-column layout keeps the different effect families visible without
        # making the window excessively tall.
        for column in range(3):
            self.effect_tab.columnconfigure(column, weight=1, uniform="effect_columns")

        col1 = ttk.Frame(self.effect_tab)
        col2 = ttk.Frame(self.effect_tab)
        col3 = ttk.Frame(self.effect_tab)
        col1.grid(row=0, column=0, sticky="nsew", padx=(0, 6))
        col2.grid(row=0, column=1, sticky="nsew", padx=6)
        col3.grid(row=0, column=2, sticky="nsew", padx=(6, 0))

        self._add_group(col1, "Constant force", "constant", [
            ("Magnitude", "constant_level", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
        ])
        self._add_group(col1, "Ramp force", "ramp", [
            ("Start level", "ramp_start", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
            ("End level", "ramp_end", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
        ])

        self._add_group(col2, "Periodic force", "periodic", [
            ("Magnitude", "periodic_magnitude", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
            ("Offset", "periodic_offset", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
            ("Period (ms)", "periodic_period", 10, 5000, 10),
            ("Phase (degrees)", "periodic_phase", 0, 359, 1),
        ])

        self._add_group(col3, "Conditional force", "condition", [
            ("Positive saturation", "condition_positive_saturation", 0, MAGNITUDE_MAX, 100),
            ("Negative saturation", "condition_negative_saturation", 0, MAGNITUDE_MAX, 100),
            ("Positive coefficient", "condition_positive_coefficient", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
            ("Negative coefficient", "condition_negative_coefficient", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
            ("Dead band", "condition_deadband", 0, MAGNITUDE_MAX, 100),
            ("Center offset", "condition_center", -MAGNITUDE_MAX, MAGNITUDE_MAX, 100),
        ])
        self._add_group(col3, "Rumble", "rumble", [
            ("Strong motor", "rumble_strong", 0, 32767, 100),
            ("Weak motor", "rumble_weak", 0, 32767, 100),
        ])

        ttk.Label(
            self.effect_tab,
            text="Some drivers accept only a subset of these parameters; rejected settings are reported below.",
            wraplength=940,
        ).grid(row=1, column=0, columnspan=3, sticky="w", pady=(12, 0))

    def _build_envelope_tab(self) -> None:
        ttk.Checkbutton(
            self.envelope_tab,
            text="Use attack/fade envelope (for constant, ramp, and periodic effects)",
            variable=self.use_envelope_var,
            command=self._envelope_setting_changed,
        ).grid(row=0, column=0, sticky="w", pady=(0, 14))

        self.envelope_group = ttk.LabelFrame(self.envelope_tab, text="Envelope parameters", padding=10)
        self.envelope_group.grid(row=1, column=0, sticky="ew")
        self.envelope_group.columnconfigure(1, weight=1)
        self._add_scale(self.envelope_group, "Attack time (ms)", "attack_time", 0, 10000, "envelope", 50)
        self._add_scale(self.envelope_group, "Attack level", "attack_level", 0, MAGNITUDE_MAX, "envelope", 100)
        self._add_scale(self.envelope_group, "Fade time (ms)", "fade_time", 0, 10000, "envelope", 50)
        self._add_scale(self.envelope_group, "Fade level", "fade_level", 0, MAGNITUDE_MAX, "envelope", 100)

        ttk.Label(
            self.envelope_tab,
            text="Envelope support depends on the device/driver. The envelope is ignored for condition and rumble effects.",
            wraplength=900,
        ).grid(row=2, column=0, sticky="w", pady=(12, 0))

    def _add_group(self, parent, title, category, entries) -> None:
        group = ttk.LabelFrame(parent, text=title, padding=7)
        group.pack(fill="x", pady=(0, 8))
        group.columnconfigure(1, weight=1)
        self._category_widgets.setdefault(category, []).append(group)
        for label, key, low, high, resolution in entries:
            self._add_scale(group, label, key, low, high, category, resolution, compact=True)

    def _add_scale(
        self, parent, label: str, key: str, low: int, high: int,
        category: str, resolution: int = 1, compact: bool = False
    ) -> None:
        row = ttk.Frame(parent)
        row.pack(fill="x", pady=2)
        text_label = ttk.Label(row, text=label, width=19 if compact else 22)
        text_label.pack(anchor="w" if compact else "center")
        var = self.vars[key]
        value_label = ttk.Label(row, text=str(var.get()), width=7, anchor="e")
        value_label.pack(side="right", padx=(4, 0))
        scale = tk.Scale(
            row,
            from_=low,
            to=high,
            orient="horizontal",
            showvalue=False,
            resolution=resolution,
            variable=var,
            length=155 if compact else 540,
            command=lambda raw, k=key, value=value_label: self._scale_changed(k, value, raw),
            highlightthickness=0,
            bd=0,
        )
        scale.pack(side="left", fill="x", expand=True)
        scale._label_widget = text_label  # small convenience for enabled/disabled states
        self._scale_records[key] = {
            "scale": scale,
            "label": text_label,
            "value_label": value_label,
            "category": category,
        }
        if category in {"constant", "ramp", "periodic", "condition", "rumble", "envelope"}:
            self._category_widgets.setdefault(category, []).append(scale)
            self._category_widgets.setdefault(category, []).extend([text_label, value_label])

    def _scale_changed(self, key: str, label_widget: ttk.Label, raw: str) -> None:
        try:
            label_widget.configure(text=str(int(round(float(raw)))))
        except (TypeError, ValueError, tk.TclError):
            pass

        # Linux FF_GAIN is global to the physical device. The old Windows
        # application's Effect.Gain is per-effect, so it is emulated in
        # _build_effect() by scaling force values before upload.
        if key == "master_gain":
            if self.device is not None and _ecode("FF_GAIN") in self.supported_codes:
                try:
                    self._write_master_gain()
                    self.status_var.set(
                        f"FF_GAIN command sent: {self.vars['master_gain'].get()}% (driver acceptance does not confirm motor response)."
                    )
                except OSError as exc:
                    self.status_var.set(f"Could not update device master gain: {exc}")
            return

        if key == "effect_gain" and not self.effect_active:
            self.status_var.set(
                f"Effect gain set to {self.vars['effect_gain'].get()}%; it will be used on Play."
            )
            return

        if self.effect_active:
            # Some legacy wheels/drivers accept EVIOCSFF updates to an existing
            # effect ID but do not actually change the force being rendered.
            # Re-upload under a fresh ID and restart instead of relying on the
            # driver's in-place update path.
            self._queue_live_update()

    def _queue_live_update(self) -> None:
        """Debounce effect recreation while the user drags a slider."""
        if self.device is None or self.effect_id is None or not self.effect_active:
            return
        if self._live_update_job is not None:
            try:
                self.root.after_cancel(self._live_update_job)
            except tk.TclError:
                pass
        self._live_update_job = self.root.after(120, self._apply_live_update)

    def _apply_live_update(self) -> None:
        """Apply changed controls by uploading a fresh effect ID and restarting.

        This deliberately avoids EVIOCSFF updates to an existing ID. The Linux
        API supports in-place updates, but some legacy wheel drivers accept the
        ioctl without applying the new values to the active hardware effect.
        """
        self._live_update_job = None
        if self.device is None or self.effect_id is None or not self.effect_active:
            return

        old_id = self.effect_id
        old_type = self._uploaded_effect_type
        play_count = REPEAT_COUNT if self.repeat_var.get() else 1
        new_id = None
        try:
            effect = self._build_effect(effect_id=-1)
            new_id = self.device.upload_effect(effect)

            # Stop the old effect only after the replacement has been accepted.
            self.device.write(ecodes.EV_FF, old_id, 0)
            try:
                self.device.write(ecodes.EV_FF, new_id, play_count)
            except Exception:
                # Preserve the last known working effect if the new one cannot
                # be started.
                try:
                    self.device.write(ecodes.EV_FF, old_id, play_count)
                except Exception:
                    pass
                try:
                    self.device.erase_effect(new_id)
                except Exception:
                    pass
                self.effect_id = old_id
                self._uploaded_effect_type = old_type
                self.effect_active = True
                raise

            self.effect_id = new_id
            self._uploaded_effect_type = effect.type
            self.effect_active = True
            try:
                self.device.erase_effect(old_id)
            except Exception:
                pass

            detail = self._effect_debug_summary()
            self.status_var.set(
                f"Recreated {self.effect_name_var.get()} (effect ID {new_id}). {detail}"
            )
            print(f"[FeedbackTester] Recreated effect id={new_id}: {detail}", flush=True)
        except Exception as exc:
            # If a replacement was uploaded but could not be activated, release
            # its slot unless it has become the current effect.
            if new_id is not None and new_id != self.effect_id:
                try:
                    self.device.erase_effect(new_id)
                except Exception:
                    pass
            self.status_var.set(f"Could not apply changed settings: {exc}")
            print(f"[FeedbackTester] Live replacement failed: {exc}", flush=True)

    def _envelope_setting_changed(self) -> None:
        self._refresh_control_states()
        if self.effect_active:
            self._queue_live_update()

    def _repeat_setting_changed(self) -> None:
        if self.effect_active:
            self._queue_live_update()

    def _show_dependency_error(self) -> None:
        self.device_combo.configure(state="disabled")
        self.play_button.configure(state="disabled")
        self.stop_button.configure(state="disabled")
        self.effect_combo.configure(state="disabled")
        self.status_var.set("Missing dependency: python-evdev.")
        ttk.Label(
            self.general_tab,
            text=(
                "python-evdev could not be imported.\n\n"
                "On Debian/Ubuntu, install it with:\n"
                "  sudo apt install python3-evdev python3-tk\n\n"
                "Then launch this app with the system python3."
            ),
            justify="left",
        ).grid(row=4, column=0, sticky="w", pady=(18, 0))

    def refresh_devices(self) -> None:
        if EVDEV_IMPORT_ERROR is not None or self._closing:
            return
        self._close_current_device(restore_autocenter=True)
        self.device_path_by_label.clear()
        labels = []

        try:
            paths = evdev.list_devices()
        except Exception as exc:
            self.status_var.set(f"Could not list /dev/input devices: {exc}")
            return

        for path in paths:
            probe = None
            try:
                probe = evdev.InputDevice(path)
                caps = probe.capabilities(absinfo=False)
                ff_codes = set(caps.get(ecodes.EV_FF, []))
                if not ff_codes:
                    continue
                label = f"{probe.name}  —  {path}"
                if label in self.device_path_by_label:
                    label = f"{probe.name}  —  {path} (duplicate)"
                self.device_path_by_label[label] = path
                labels.append(label)
            except (OSError, PermissionError):
                # Devices without writable permission can't accept EV_FF writes.
                continue
            except Exception:
                continue
            finally:
                if probe is not None:
                    try:
                        probe.close()
                    except Exception:
                        pass

        self.device_combo.configure(values=labels, state="readonly" if labels else "disabled")
        if not labels:
            self.effect_combo.configure(values=[], state="disabled")
            self.play_button.configure(state="disabled")
            self.stop_button.configure(state="disabled")
            self.device_info_label.configure(
                text=(
                    "No accessible force-feedback devices were found. Check that the controller is supported "
                    "by the Linux kernel and that your user has read/write permission for its /dev/input/event* file."
                )
            )
            self.status_var.set("No accessible force-feedback devices found.")
            return

        self.device_label_var.set(labels[0])
        self._on_device_selected()

    def _on_device_selected(self, _event=None) -> None:
        if self._closing or EVDEV_IMPORT_ERROR is not None:
            return
        label = self.device_label_var.get()
        path = self.device_path_by_label.get(label)
        self._close_current_device(restore_autocenter=True)
        if not path:
            return
        try:
            self.device = evdev.InputDevice(path)
            caps = self.device.capabilities(absinfo=False)
            self.supported_codes = set(caps.get(ecodes.EV_FF, []))
            self._last_autocenter_setting = None
            if self.disable_autocenter_var.get() and _ecode("FF_AUTOCENTER") in self.supported_codes:
                self._write_autocenter(0)
            names = sorted(
                ecodes.bytype.get(ecodes.EV_FF, {}).get(code, str(code))
                if isinstance(ecodes.bytype.get(ecodes.EV_FF, {}).get(code, str(code)), str)
                else str(ecodes.bytype.get(ecodes.EV_FF, {}).get(code, str(code))[0])
                for code in self.supported_codes
            )
            effect_count = getattr(self.device, "ff_effects_count", None)
            info = f"Device: {self.device.name}\nPath: {path}\nForce-feedback codes: {', '.join(names) or 'unknown'}"
            if effect_count is not None:
                info += f"\nHardware/driver effect slots: {effect_count}"
            self.device_info_label.configure(text=info)
            self._populate_effect_types()
            if not self.effect_modes:
                self.effect_combo.configure(values=[], state="disabled")
                self.play_button.configure(state="disabled")
                self.status_var.set("The selected controller exposes no usable effect type.")
            else:
                choices = list(self.effect_modes)
                self.effect_combo.configure(values=choices, state="readonly")
                self.effect_name_var.set(choices[0])
                self._on_effect_changed()
                self.play_button.configure(state="normal")
                self.status_var.set(f"Connected to {self.device.name}. No effect is playing.")
        except Exception as exc:
            self._close_current_device(restore_autocenter=True)
            self.device_info_label.configure(text=f"Could not open device:\n{exc}")
            self.status_var.set(f"Could not open selected controller: {exc}")

    def _populate_effect_types(self) -> None:
        self.effect_modes.clear()
        codes = self.supported_codes

        for label, effect_name, kind, waveform_name in EFFECT_DEFINITIONS:
            effect_code = _ecode(effect_name)
            if effect_code is None or effect_code not in codes:
                continue
            waveform = _ecode(waveform_name) if waveform_name else None
            if kind == "periodic":
                if waveform is None or waveform not in codes:
                    continue
                # The periodic waveforms are advertised separately by EV_FF.
            self.effect_modes[label] = {
                "label": label,
                "effect_type": effect_code,
                "kind": kind,
                "waveform": waveform,
            }

        # A few older drivers report FF_PERIODIC but not the waveform sub-code.
        # Offer sine only if the controller advertises periodic support and the
        # Python/kernel constants exist; upload may still be rejected by a driver.
        periodic_code = _ecode("FF_PERIODIC")
        sine_code = _ecode("FF_SINE")
        if periodic_code in codes and sine_code is not None and not any(
            item["kind"] == "periodic" for item in self.effect_modes.values()
        ):
            self.effect_modes["Periodic (sine; driver fallback)"] = {
                "label": "Periodic (sine; driver fallback)",
                "effect_type": periodic_code,
                "kind": "periodic",
                "waveform": sine_code,
            }

    def _on_effect_changed(self, _event=None) -> None:
        mode = self._current_mode()
        if (
            self.effect_id is not None
            and mode is not None
            and self._uploaded_effect_type is not None
            and mode["effect_type"] != self._uploaded_effect_type
        ):
            # Effect IDs are allocated for a particular FF type. Do not try to
            # morph an existing periodic slot into a different effect family.
            self._erase_current_effect()
        self._refresh_control_states()
        self.stop_button.configure(state="normal" if self.effect_active else "disabled")
        if self.effect_active:
            self._queue_live_update()

    def _current_mode(self) -> dict | None:
        return self.effect_modes.get(self.effect_name_var.get())

    def _refresh_control_states(self) -> None:
        mode = self._current_mode()
        active_category = mode["kind"] if mode else None
        for category, widgets in self._category_widgets.items():
            enabled = category == active_category
            if category == "envelope":
                enabled = bool(
                    self.use_envelope_var.get()
                    and mode
                    and mode["kind"] in {"constant", "ramp", "periodic"}
                )
            for widget in widgets:
                try:
                    # LabelFrame and Scale widgets both support the state option;
                    # labels use "disabled" to make inactive controls clear.
                    if isinstance(widget, ttk.LabelFrame):
                        widget.configure(state="normal" if enabled else "disabled")
                    elif isinstance(widget, tk.Scale):
                        widget.configure(state="normal" if enabled else "disabled")
                    else:
                        widget.configure(state="normal" if enabled else "disabled")
                except tk.TclError:
                    pass

        gain_supported = _ecode("FF_GAIN") in self.supported_codes
        try:
            self._scale_records["master_gain"]["scale"].configure(
                state="normal" if gain_supported else "disabled"
            )
            self._scale_records["master_gain"]["label"].configure(
                state="normal" if gain_supported else "disabled"
            )
        except (KeyError, tk.TclError):
            pass
        self._scale_records["duration"]["scale"].configure(state="normal")
        self._scale_records["duration"]["label"].configure(state="normal")
        self._scale_records["direction"]["scale"].configure(state="normal")
        self._scale_records["direction"]["label"].configure(state="normal")
        self._refresh_envelope_state()

    def _refresh_envelope_state(self) -> None:
        mode = self._current_mode()
        enabled = bool(
            self.use_envelope_var.get()
            and mode
            and mode["kind"] in {"constant", "ramp", "periodic"}
        )
        for key in ("attack_time", "attack_level", "fade_time", "fade_level"):
            record = self._scale_records.get(key)
            if record:
                state = "normal" if enabled else "disabled"
                record["scale"].configure(state=state)
                record["label"].configure(state=state)
                record["value_label"].configure(state=state)

    def _effect_gain_scale(self, value: int, low: int = -MAGNITUDE_MAX,
                           high: int = MAGNITUDE_MAX) -> int:
        """Apply the original DirectInput-style per-effect gain in software."""
        percent = _clamp(self.vars["effect_gain"].get(), 0, 100)
        return _clamp(round(int(value) * percent / 100.0), low, high)

    def _envelope(self):
        if not self.use_envelope_var.get():
            return ff.Envelope(0, 0, 0, 0)
        return ff.Envelope(
            _clamp(self.vars["attack_time"].get(), 0, 65535),
            self._effect_gain_scale(self.vars["attack_level"].get(), 0, MAGNITUDE_MAX),
            _clamp(self.vars["fade_time"].get(), 0, 65535),
            self._effect_gain_scale(self.vars["fade_level"].get(), 0, MAGNITUDE_MAX),
        )

    def _build_effect(self, effect_id: int = -1):
        mode = self._current_mode()
        if self.device is None or mode is None:
            raise RuntimeError("Select a force-feedback controller and effect first.")

        kind = mode["kind"]
        env = self._envelope() if kind in {"constant", "ramp", "periodic"} else ff.Envelope(0, 0, 0, 0)

        if kind == "constant":
            payload = ff.EffectType(
                ff_constant_effect=ff.Constant(
                    self._effect_gain_scale(
                        _clamp(self.vars["constant_level"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
                    ),
                    env,
                )
            )
        elif kind == "ramp":
            payload = ff.EffectType(
                ff_ramp_effect=ff.Ramp(
                    self._effect_gain_scale(
                        _clamp(self.vars["ramp_start"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
                    ),
                    self._effect_gain_scale(
                        _clamp(self.vars["ramp_end"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
                    ),
                    env,
                )
            )
        elif kind == "periodic":
            waveform = mode["waveform"]
            payload = ff.EffectType(
                ff_periodic_effect=ff.Periodic(
                    waveform,
                    _clamp(self.vars["periodic_period"].get(), 1, 65535),
                    self._effect_gain_scale(
                        _clamp(self.vars["periodic_magnitude"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
                    ),
                    self._effect_gain_scale(
                        _clamp(self.vars["periodic_offset"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
                    ),
                    int((_clamp(self.vars["periodic_phase"].get(), 0, 359) / 360.0) * 65535),
                    env,
                    0,
                    None,
                )
            )
        elif kind == "condition":
            positive_sat = self._effect_gain_scale(
                _clamp(self.vars["condition_positive_saturation"].get(), 0, MAGNITUDE_MAX),
                0, MAGNITUDE_MAX,
            )
            negative_sat = self._effect_gain_scale(
                _clamp(self.vars["condition_negative_saturation"].get(), 0, MAGNITUDE_MAX),
                0, MAGNITUDE_MAX,
            )
            positive_coeff = self._effect_gain_scale(
                _clamp(self.vars["condition_positive_coefficient"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            )
            negative_coeff = self._effect_gain_scale(
                _clamp(self.vars["condition_negative_coefficient"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            )
            deadband = _clamp(self.vars["condition_deadband"].get(), 0, MAGNITUDE_MAX)
            center = _clamp(self.vars["condition_center"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            # Linux condition effects carry one parameter block per axis.
            condition = ff.Condition(
                positive_sat,
                negative_sat,
                positive_coeff,
                negative_coeff,
                deadband,
                center,
            )
            condition_array_type = ff.Condition * 2
            condition_array = condition_array_type(condition, condition)
            payload = ff.EffectType(ff_condition_effect=condition_array)
        elif kind == "rumble":
            strong_level = self._effect_gain_scale(
                _clamp(self.vars["rumble_strong"].get(), 0, 32767), 0, 32767
            )
            weak_level = self._effect_gain_scale(
                _clamp(self.vars["rumble_weak"].get(), 0, 32767), 0, 32767
            )
            strong = round(strong_level * 65535 / 32767)
            weak = round(weak_level * 65535 / 32767)
            payload = ff.EffectType(ff_rumble_effect=ff.Rumble(strong, weak))
        else:
            raise RuntimeError(f"Unsupported effect family: {kind}")

        effect = ff.Effect()
        effect.type = mode["effect_type"]
        # -1 always requests a fresh kernel effect slot. Reusing the previous
        # ID can leave stale force parameters on some legacy wheel drivers.
        effect.id = int(effect_id)
        # Linux uses a 16-bit direction where 0=down, 90°=left, 180°=up, 270°=right.
        effect.direction = int((_clamp(self.vars["direction"].get(), 0, 359) / 360.0) * 65535)
        effect.ff_trigger = ff.Trigger(0, 0)
        duration = _clamp(self.vars["duration"].get(), 100, DURATION_MAX_MS)
        effect.ff_replay = ff.Replay(duration, 0)
        effect.u = payload
        return effect

    def _effect_debug_summary(self) -> str:
        """Return the force values that the app is about to send to the kernel."""
        mode = self._current_mode()
        if mode is None:
            return "No effect selected."
        kind = mode["kind"]
        gain = _clamp(self.vars["effect_gain"].get(), 0, 100)
        direction = _clamp(self.vars["direction"].get(), 0, 359)
        direction_note = f"direction {direction}°"
        if kind == "periodic":
            raw = _clamp(self.vars["periodic_magnitude"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            scaled = self._effect_gain_scale(raw)
            offset_raw = _clamp(self.vars["periodic_offset"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            offset_scaled = self._effect_gain_scale(offset_raw)
            return (f"effect gain {gain}%; sine magnitude {raw} -> {scaled}; "
                    f"offset {offset_raw} -> {offset_scaled}; period {self.vars['periodic_period'].get()} ms; "
                    f"{direction_note}")
        if kind == "constant":
            raw = _clamp(self.vars["constant_level"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            return (f"effect gain {gain}%; constant magnitude {raw} -> "
                    f"{self._effect_gain_scale(raw)}; {direction_note}")
        if kind == "ramp":
            start = _clamp(self.vars["ramp_start"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            end = _clamp(self.vars["ramp_end"].get(), -MAGNITUDE_MAX, MAGNITUDE_MAX)
            return (f"effect gain {gain}%; ramp {start}->{self._effect_gain_scale(start)}, "
                    f"{end}->{self._effect_gain_scale(end)}; {direction_note}")
        if kind == "rumble":
            strong = _clamp(self.vars["rumble_strong"].get(), 0, 32767)
            weak = _clamp(self.vars["rumble_weak"].get(), 0, 32767)
            return (f"effect gain {gain}%; rumble strong {strong}->{self._effect_gain_scale(strong, 0, 32767)}, "
                    f"weak {weak}->{self._effect_gain_scale(weak, 0, 32767)}; {direction_note}")
        return f"effect gain {gain}% ({kind}); {direction_note}"

    def _write_master_gain(self) -> None:
        """Set Linux FF_GAIN, a device-wide master gain (not per-effect gain)."""
        gain_code = _ecode("FF_GAIN")
        if self.device is not None and gain_code in self.supported_codes:
            gain_value = round(_clamp(self.vars["master_gain"].get(), 0, 100) * 65535 / 100)
            self.device.write(ecodes.EV_FF, gain_code, gain_value)

    def _write_autocenter(self, value: int) -> None:
        code = _ecode("FF_AUTOCENTER")
        if self.device is None or code not in self.supported_codes:
            return
        self.device.write(ecodes.EV_FF, code, _clamp(value, 0, 65535))
        self._last_autocenter_setting = value

    def _autocenter_setting_changed(self) -> None:
        if self.device is None or _ecode("FF_AUTOCENTER") not in self.supported_codes:
            return
        try:
            self._write_autocenter(0 if self.disable_autocenter_var.get() else 65535)
            self.status_var.set(
                "Autocenter disabled for testing." if self.disable_autocenter_var.get()
                else "Autocenter set to 100%."
            )
        except OSError as exc:
            self.status_var.set(f"Could not change autocenter: {exc}")

    def _erase_current_effect(self) -> None:
        if self.device is None or self.effect_id is None:
            self.effect_id = None
            self.effect_active = False
            self._uploaded_effect_type = None
            return
        try:
            self.device.write(ecodes.EV_FF, self.effect_id, 0)
        except Exception:
            pass
        try:
            self.device.erase_effect(self.effect_id)
        except Exception:
            pass
        self.effect_id = None
        self.effect_active = False
        self._uploaded_effect_type = None
        self.stop_button.configure(state="disabled")

    def play_effect(self) -> None:
        if self.device is None:
            messagebox.showwarning(APP_TITLE, "Select a force-feedback controller first.", parent=self.root)
            return
        if not self._confirmed_force_warning:
            accepted = messagebox.askokcancel(
                "Force-feedback safety warning",
                "This will physically activate the selected controller.\n\n"
                "Keep a hand on the wheel/joystick, make sure it cannot pinch anything, "
                "and start with low magnitudes. Press Stop to interrupt the effect.\n\n"
                "Continue?",
                parent=self.root,
            )
            if not accepted:
                return
            self._confirmed_force_warning = True

        try:
            # Always retire the previous effect and allocate a fresh kernel ID.
            # This guarantees Play uses the values currently shown in the UI.
            if self.effect_id is not None:
                try:
                    self.device.write(ecodes.EV_FF, self.effect_id, 0)
                except Exception:
                    pass
                try:
                    self.device.erase_effect(self.effect_id)
                except Exception:
                    pass
                self.effect_id = None
                self.effect_active = False
                self._uploaded_effect_type = None

            self._write_master_gain()
            effect = self._build_effect(effect_id=-1)
            effect_id = self.device.upload_effect(effect)
            play_count = REPEAT_COUNT if self.repeat_var.get() else 1
            self.device.write(ecodes.EV_FF, effect_id, play_count)
            self.effect_id = effect_id
            self._uploaded_effect_type = effect.type
            self.effect_active = True
            self.stop_button.configure(state="normal")
            playback = "repeating" if self.repeat_var.get() else f"{self.vars['duration'].get()} ms"
            detail = self._effect_debug_summary()
            self.status_var.set(
                f"Playing {self.effect_name_var.get()} on {self.device.name} ({playback}); "
                f"effect ID {effect_id}. {detail}"
            )
            print(f"[FeedbackTester] Started effect id={effect_id}: {detail}", flush=True)
        except Exception as exc:
            self.effect_active = False
            self.stop_button.configure(state="disabled")
            self.status_var.set(f"Could not start effect: {exc}")
            messagebox.showerror(
                APP_TITLE,
                "The controller/driver rejected this effect or parameter set.\n\n"
                f"Details: {exc}\n\n"
                "Try another effect type or lower the magnitude.",
                parent=self.root,
            )

    def stop_effect(self, update_status: bool = True) -> None:
        if self.device is None or self.effect_id is None:
            self.effect_active = False
            self.stop_button.configure(state="disabled")
            return
        effect_id = self.effect_id
        error = None
        try:
            self.device.write(ecodes.EV_FF, effect_id, 0)
        except Exception as exc:
            error = exc
        try:
            # Free the slot so the next Play always uploads a new effect.
            self.device.erase_effect(effect_id)
        except Exception as exc:
            if error is None:
                error = exc
        self.effect_id = None
        self._uploaded_effect_type = None
        self.effect_active = False
        self.stop_button.configure(state="disabled")
        if update_status:
            self.status_var.set("Effect stopped and unloaded." if error is None else f"Stopped; unload warning: {error}")

    def _close_current_device(self, restore_autocenter: bool = True) -> None:
        if self._live_update_job is not None:
            try:
                self.root.after_cancel(self._live_update_job)
            except tk.TclError:
                pass
            self._live_update_job = None
        if self.device is None:
            self.effect_id = None
            self.effect_active = False
            return
        try:
            if self.effect_active and self.effect_id is not None:
                self.device.write(ecodes.EV_FF, self.effect_id, 0)
        except Exception:
            pass
        try:
            if self.effect_id is not None:
                self.device.erase_effect(self.effect_id)
        except Exception:
            pass
        try:
            if (
                restore_autocenter
                and self._last_autocenter_setting == 0
                and _ecode("FF_AUTOCENTER") in self.supported_codes
            ):
                self.device.write(ecodes.EV_FF, _ecode("FF_AUTOCENTER"), 65535)
        except Exception:
            pass
        try:
            self.device.close()
        except Exception:
            pass
        self.device = None
        self.effect_id = None
        self.effect_active = False
        self._uploaded_effect_type = None
        self.supported_codes = set()
        self._last_autocenter_setting = None
        if hasattr(self, "stop_button"):
            self.stop_button.configure(state="disabled")

    def close(self) -> None:
        self._closing = True
        self._close_current_device(restore_autocenter=True)
        self.root.destroy()


def main() -> int:
    root = tk.Tk()
    FeedbackTester(root)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
