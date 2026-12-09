from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text()
usb = (root / "usb_descriptors.c").read_text()
usb_ids = (root / "usb_profile_descriptors.h").read_text()
main = (root / "main.c").read_text()

assert 'project(sidewiber C CXX ASM)' in cmake
assert 'add_executable(sidewiber' in cmake
assert 'pico_set_program_name(sidewiber "Sidewiber")' in cmake
assert 'pico_set_program_version(sidewiber "0.5.6")' in cmake
assert 'pico_add_extra_outputs(sidewiber)' in cmake
assert 'SIDEWIBER_INPUT_PROFILE' in cmake
assert 'SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC' in cmake
assert '"Sidewiber"' in usb
# The manufacturer string carries the project identity; product strings carry
# only the controller model so Linux does not display "Sidewiber Sidewiber ...".
assert 'text = "Sidewiber"' in usb
assert 'text = "Force Feedback Pro"' in usb
assert 'text = "Force Feedback Wheel"' in usb
assert 'text = "Precision Pro"' in usb
assert '"GamePads" : "GamePad"' in usb
assert '"Sidewiber FFB Pro"' not in usb
assert '"Sidewiber FFB Wheel"' not in usb
assert '"Sidewiber Precision Pro"' not in usb
assert '"Sidewiber GamePads"' not in usb

readme = (root / "README.md").read_text()
for source_url in (
    "https://github.com/NolanNicholson/picowinder",
    "https://github.com/luckplat/PicoWinder-FFB-PRO",
    "https://github.com/tloimu/adapt-ffb-joy",
    "https://github.com/necroware/gameport-adapter",
    "https://github.com/torvalds/linux/blob/master/drivers/input/joystick/sidewinder.c",
):
    assert source_url in readme
assert "assets/hardware" not in readme
assert not (root / "assets").exists()
assert '.bcdDevice = 0x0050' in usb
assert '#define SIDEWIBER_USB_VID            0xcafeu' in usb_ids
assert 'SIDEWIBER_USB_PID_FFP        0x4004u' in usb_ids
assert 'SIDEWIBER_USB_PID_WHEEL      0x4005u' in usb_ids
assert 'SIDEWIBER_USB_PID_PRECISION  0x4007u' in usb_ids
assert 'SIDEWIBER_USB_PID_GAMEPAD    0x4008u' in usb_ids
assert 'Sidewiber 0.5.6 AUTO DISCOVERY' in main
assert (root / "VERSION").read_text().strip() == "0.5.6"
