cmake_minimum_required(VERSION 3.13)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(PICO_BOARD pico CACHE STRING "Board type")

# USB enumeration is delayed until automatic GamePort detection selects a
# supported controller. FFP/WHEEL can still be forced for diagnostics and
# recovery, but AUTO is the normal multi-device firmware mode. AUTO can select
# FFP, Wheel, Precision Pro or one-to-four chained classic GamePads; PP and
# GamePads are input-only. FreeStyle Pro remains detached.
set(SIDEWIBER_INPUT_PROFILE "AUTO" CACHE STRING "GamePort profile (AUTO, FFP, or WHEEL)")
set_property(CACHE SIDEWIBER_INPUT_PROFILE PROPERTY STRINGS AUTO FFP WHEEL)
option(SIDEWIBER_AUTO_DIAGNOSTIC "Enumerate a temporary FFP HID monitor while AUTO discovery continues" OFF)
option(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC "Enumerate CDC serial immediately and stream AUTO/GamePad discovery diagnostics" OFF)
if(SIDEWIBER_AUTO_DIAGNOSTIC AND SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    message(FATAL_ERROR "Select only one AUTO diagnostic interface")
endif()
option(SIDEWIBER_WATCHDOG
       "Reset the RP2040 if the main loop stalls (recovers wedged PIO/IRQ/USB without a replug)" ON)
set(SIDEWIBER_WATCHDOG_MS 2000 CACHE STRING "Hardware watchdog timeout in milliseconds")
option(SIDEWIBER_DEBUG_SERIAL
       "DEBUG: add a USB serial port to the FFP/Wheel/Precision Pro personalities that logs MIDI bytes, host output reports and frame statistics" OFF)
option(SIDEWIBER_RESTART_ON_DISCONNECT
       "Detach USB and restart (full re-discovery) when a controller that was streaming stops responding" ON)
set(SIDEWIBER_DISCONNECT_MS 2000 CACHE STRING "Milliseconds without a valid frame before restarting on disconnect")
option(SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE
       "EXPERIMENTAL: neutral Wheel wave template (fade time 0) and translate Set Envelope reports (unverified F1 addresses)" OFF)
option(SIDEWIBER_FFP_RUNTIME_PARITY
       "EXPERIMENTAL: reject FFB Pro runtime frames that fail the odd-parity/hat check" OFF)
option(SIDEWIBER_FFP_RISING_EDGE_READER
       "Use the experimental Necroware rising-edge FFB Pro runtime reader" OFF)
option(SIDEWIBER_WHEEL_RISING_EDGE_READER
       "Use the experimental Necroware rising-edge Wheel runtime reader" OFF)
# Minimum idle time between a packet's final clock edge and the next trigger.
# This is the main limit on the GamePort poll rate (0.5.6 used 2.1-3.1 ms).
# The per-device values (FFP, WHEEL, PP, GAMEPAD) set one device each;
# SIDEWIBER_RETRIGGER_US, when not empty, covers the devices without their own.
# With nothing given, config.h holds the defaults (known limits are noted there). Values are microseconds (resolution 9 PIO cycles).
set(SIDEWIBER_RETRIGGER_US "" CACHE STRING "Retrigger gap for every device without its own value, in microseconds (empty = the per-device defaults in config.h)")
set(SIDEWIBER_RETRIGGER_US_FFP "" CACHE STRING "Retrigger gap override for the FFB Pro (empty = SIDEWIBER_RETRIGGER_US)")
set(SIDEWIBER_RETRIGGER_US_WHEEL "" CACHE STRING "Retrigger gap override for the FFB Wheel (empty = SIDEWIBER_RETRIGGER_US)")
set(SIDEWIBER_RETRIGGER_US_PP "" CACHE STRING "Retrigger gap override for the Precision Pro (empty = SIDEWIBER_RETRIGGER_US)")
set(SIDEWIBER_RETRIGGER_US_GAMEPAD "" CACHE STRING "Retrigger gap override for classic GamePads (empty = SIDEWIBER_RETRIGGER_US)")
foreach(_sw_gap SIDEWIBER_RETRIGGER_US SIDEWIBER_RETRIGGER_US_FFP SIDEWIBER_RETRIGGER_US_WHEEL
                SIDEWIBER_RETRIGGER_US_PP SIDEWIBER_RETRIGGER_US_GAMEPAD)
    if(NOT "${${_sw_gap}}" STREQUAL "" AND NOT "${${_sw_gap}}" MATCHES "^[0-9]+$")
        message(FATAL_ERROR "${_sw_gap} must be a whole number of microseconds")
    endif()
    if(NOT "${${_sw_gap}}" STREQUAL "" AND "${${_sw_gap}}" GREATER 100000)
        message(FATAL_ERROR "${_sw_gap} must be at most 100000 us")
    endif()
endforeach()
# How the classic GamePad presents itself (see gamepad_options.h).
set(SIDEWIBER_GAMEPAD_DPAD "HAT" CACHE STRING "GamePad d-pad: HAT (Game Pad hat switch) or AXES (digital X/Y like the kernel driver)")
set_property(CACHE SIDEWIBER_GAMEPAD_DPAD PROPERTY STRINGS HAT AXES)
set(SIDEWIBER_GAMEPAD_BUTTON10 "SELECT" CACHE STRING "GamePad M button: SELECT (BTN_SELECT) or MODE (BTN_MODE like the kernel driver)")
set_property(CACHE SIDEWIBER_GAMEPAD_BUTTON10 PROPERTY STRINGS SELECT MODE)
string(TOUPPER "${SIDEWIBER_GAMEPAD_DPAD}" SIDEWIBER_GAMEPAD_DPAD)
string(TOUPPER "${SIDEWIBER_GAMEPAD_BUTTON10}" SIDEWIBER_GAMEPAD_BUTTON10)
if(NOT SIDEWIBER_GAMEPAD_DPAD MATCHES "^(HAT|AXES)$")
    message(FATAL_ERROR "SIDEWIBER_GAMEPAD_DPAD must be HAT or AXES")
endif()
if(NOT SIDEWIBER_GAMEPAD_BUTTON10 MATCHES "^(SELECT|MODE)$")
    message(FATAL_ERROR "SIDEWIBER_GAMEPAD_BUTTON10 must be SELECT or MODE")
endif()
string(TOUPPER "${SIDEWIBER_INPUT_PROFILE}" SIDEWIBER_INPUT_PROFILE_NORMALIZED)
if(NOT SIDEWIBER_INPUT_PROFILE_NORMALIZED STREQUAL "AUTO" AND
   NOT SIDEWIBER_INPUT_PROFILE_NORMALIZED STREQUAL "FFP" AND
   NOT SIDEWIBER_INPUT_PROFILE_NORMALIZED STREQUAL "WHEEL")
    message(FATAL_ERROR "SIDEWIBER_INPUT_PROFILE must be AUTO, FFP, or WHEEL")
endif()
if((SIDEWIBER_AUTO_DIAGNOSTIC OR SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC) AND
   NOT SIDEWIBER_INPUT_PROFILE_NORMALIZED STREQUAL "AUTO")
    message(FATAL_ERROR "AUTO diagnostics require SIDEWIBER_INPUT_PROFILE=AUTO")
endif()

# Required Pico SDK support files are bundled in vendor/.
include(${CMAKE_CURRENT_LIST_DIR}/vendor/pico_sdk_import.cmake)
project(sidewiber C CXX ASM)
pico_sdk_init()

add_executable(sidewiber
    main.c
    usb.c
    debug_serial.c
    usb_descriptors.c
    usb_profile_descriptors_ffp.c
    usb_profile_descriptors_wheel.c
    usb_profile_descriptors_precision.c
    usb_profile_descriptors_gamepad.c
    usb_profile_descriptors_diag.c
    ffb_transport.c
    ffb_midi.c
    ffb_engine.c
    ffb_backend.c
    ffb_wheel_backend.c
    device_profile.c
    input_device.c
    input_filter.c
    sidewinder_detect.c
)

target_include_directories(sidewiber PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/vendor
)

pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/ffb_handshake.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/read_joystick.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/read_joystick_rising.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/read_wheel.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/read_wheel_rising.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/sidewinder_probe.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/sidewinder_probe_diag.pio)
pico_generate_pio_header(sidewiber ${CMAKE_CURRENT_LIST_DIR}/vendor/read_extra_controllers.pio)

if(SIDEWIBER_INPUT_PROFILE_NORMALIZED STREQUAL "FFP")
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_FORCE_PROFILE_FFP=1)
    message(STATUS "Sidewiber profile: forced SideWinder FFB Pro (USB attaches after profile selection)")
elseif(SIDEWIBER_INPUT_PROFILE_NORMALIZED STREQUAL "WHEEL")
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_FORCE_PROFILE_WHEEL=1)
    message(STATUS "Sidewiber profile: forced SideWinder FFB Wheel (USB attaches after profile selection)")
else()
    message(STATUS "Sidewiber profile: automatic SideWinder identification; USB enumeration delayed")
endif()

if(NOT "${SIDEWIBER_RETRIGGER_US}" STREQUAL "")
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_RETRIGGER_US=${SIDEWIBER_RETRIGGER_US}u)
endif()
foreach(_sw_dev FFP WHEEL PP GAMEPAD)
    if(NOT "${SIDEWIBER_RETRIGGER_US_${_sw_dev}}" STREQUAL "")
        target_compile_definitions(sidewiber PRIVATE
            SIDEWIBER_RETRIGGER_US_${_sw_dev}=${SIDEWIBER_RETRIGGER_US_${_sw_dev}}u)
    endif()
endforeach()
if(SIDEWIBER_GAMEPAD_DPAD STREQUAL "HAT")
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_GAMEPAD_DPAD_HAT=1)
else()
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_GAMEPAD_DPAD_HAT=0)
endif()
if(SIDEWIBER_GAMEPAD_BUTTON10 STREQUAL "SELECT")
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_GAMEPAD_BUTTON10_SELECT=1)
else()
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_GAMEPAD_BUTTON10_SELECT=0)
endif()
message(STATUS "GamePad: d-pad=${SIDEWIBER_GAMEPAD_DPAD} button10=${SIDEWIBER_GAMEPAD_BUTTON10}")
message(STATUS "Retrigger gap (empty = default from config.h): all=[${SIDEWIBER_RETRIGGER_US}] FFP=[${SIDEWIBER_RETRIGGER_US_FFP}] WHEEL=[${SIDEWIBER_RETRIGGER_US_WHEEL}] PP=[${SIDEWIBER_RETRIGGER_US_PP}] GAMEPAD=[${SIDEWIBER_RETRIGGER_US_GAMEPAD}]")

if(SIDEWIBER_WATCHDOG)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_WATCHDOG=1
                               SIDEWIBER_WATCHDOG_MS=${SIDEWIBER_WATCHDOG_MS})
endif()

if(SIDEWIBER_DEBUG_SERIAL)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_DEBUG_SERIAL=1)
    message(STATUS "Debug serial enabled (FFP/Wheel/Precision Pro get an extra CDC port)")
endif()

if(SIDEWIBER_RESTART_ON_DISCONNECT)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_RESTART_ON_DISCONNECT=1
                               SIDEWIBER_DISCONNECT_MS=${SIDEWIBER_DISCONNECT_MS})
endif()

if(SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE=1)
    message(WARNING "EXPERIMENTAL: Wheel envelope translation uses unverified F1 addresses")
endif()

if(SIDEWIBER_FFP_RUNTIME_PARITY)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_FFP_RUNTIME_PARITY=1)
    message(WARNING "EXPERIMENTAL: FFB Pro runtime frames failing the parity check are dropped; if the stick stops responding, rebuild with SIDEWIBER_FFP_RUNTIME_PARITY=OFF")
endif()

if(SIDEWIBER_FFP_RISING_EDGE_READER)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_FFP_RISING_EDGE_READER=1)
    message(WARNING "EXPERIMENTAL: FFB Pro runtime input uses rising-edge PIO sampling; rebuild with SIDEWIBER_FFP_RISING_EDGE_READER=OFF to restore the known-good low-phase reader")
endif()

if(SIDEWIBER_WHEEL_RISING_EDGE_READER)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_WHEEL_RISING_EDGE_READER=1)
    message(WARNING "EXPERIMENTAL: Wheel runtime input uses rising-edge PIO sampling; rebuild with SIDEWIBER_WHEEL_RISING_EDGE_READER=OFF to restore the known-good low-phase reader")
endif()

if(SIDEWIBER_AUTO_DIAGNOSTIC)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_AUTO_DIAGNOSTIC=1)
    message(WARNING "AUTO DIAGNOSTIC: enumerates with the FFP USB identity while GamePort discovery continues; this is a temporary monitor, not a selected FFP device")
endif()

if(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    # The serial descriptor uses TinyUSB CDC descriptor constants. In normal
    # production builds CFG_TUD_CDC=0, so TinyUSB intentionally does not expose
    # the CDC class declarations through tusb.h. Do not compile the CDC-only
    # descriptor translation unit unless this diagnostic personality is used.
    target_sources(sidewiber PRIVATE usb_profile_descriptors_serial.c)
    target_compile_definitions(sidewiber PRIVATE SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=1)
    message(WARNING "AUTO SERIAL DIAGNOSTIC: CDC-only USB enumerates immediately at boot, before GamePort profile selection")
endif()

pico_enable_stdio_uart(sidewiber 0)
pico_enable_stdio_usb(sidewiber 0)

target_link_libraries(sidewiber PUBLIC
    pico_stdlib
    hardware_pio
    hardware_uart
    hardware_dma
    hardware_watchdog
    tinyusb_device
    tinyusb_board
)

# TinyUSB is built as a separate SDK target on some Pico SDK versions. Make
# sure its class-driver compilation sees the same CDC configuration as the
# application when early serial diagnostics are enabled.
if(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC AND TARGET tinyusb_device)
    get_target_property(_sidewiber_tinyusb_type tinyusb_device TYPE)
    if(_sidewiber_tinyusb_type STREQUAL "INTERFACE_LIBRARY")
        target_compile_definitions(tinyusb_device INTERFACE
            CFG_TUD_CDC=1
            CFG_TUD_CDC_RX_BUFSIZE=64
            CFG_TUD_CDC_TX_BUFSIZE=512
        )
    else()
        target_compile_definitions(tinyusb_device PUBLIC
            CFG_TUD_CDC=1
            CFG_TUD_CDC_RX_BUFSIZE=64
            CFG_TUD_CDC_TX_BUFSIZE=512
        )
    endif()
    target_compile_definitions(sidewiber PRIVATE
        CFG_TUD_CDC=1
        CFG_TUD_CDC_RX_BUFSIZE=64
        CFG_TUD_CDC_TX_BUFSIZE=512
    )
endif()

pico_set_program_name(sidewiber "Sidewiber")
pico_set_program_version(sidewiber "0.5.8")
pico_add_extra_outputs(sidewiber)
