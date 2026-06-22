cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(thermodrive C CXX ASM)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

pico_sdk_init()

# ---- 1-Wire PIO library (verbatim from pico-examples/pio/onewire) ---------
add_subdirectory(src/onewire_library)

# ---- Build-time configuration --------------------------------------------

# Speed-selection policy is now always AEO (Adaptive Energy Optimization).
# Setpoints live in src/modes.c (per-mode table).

# Setpoints now live in src/modes.c (per-mode table). The legacy single
# THERMODRIVE_SETPOINT_C_TENTHS is no longer used by the firmware.

# Brownout threshold, tenths of a volt (e.g. 118 = 11.8 V on a 12V system)
set(THERMODRIVE_BROWNOUT_DV "118" CACHE STRING
    "Brownout threshold in tenths of a volt (DC bus)")

# Soft-start: hold at min speed for this many seconds before ramping
set(THERMODRIVE_SOFTSTART_HOLD_S "10" CACHE STRING
    "Seconds to hold at 2000 RPM at every compressor start")

# Brownout cooldown
set(THERMODRIVE_BROWNOUT_COOLDOWN_S "300" CACHE STRING
    "Seconds to lock out after a brownout event")

# Diagnostic mode (mutually exclusive with normal operation):
#   0 = normal      (default)
#   1 = DISCOVER    (enumerate 1-Wire devices, print ROM IDs, halt)
#   2 = SCOPE       (cycle compressor through speeds, stream ADC over USB)
set(THERMODRIVE_MODE "0" CACHE STRING
    "Run mode: 0=normal, 1=discover, 2=scope")
set_property(CACHE THERMODRIVE_MODE PROPERTY STRINGS "0" "1" "2")

# ---- Target ---------------------------------------------------------------

add_executable(thermodrive
    src/main.c
    src/bd35f.c
    src/aeo.c
    src/modes.c
    src/ds18b20.c
    src/battery.c
    src/failsafe.c
    src/buzzer.c
    src/persist.c
    src/scope_mode.c
    src/light.c
    src/fan.c
    src/buttons.c
    src/lcd.c
    src/onewire_library/onewire_library.c
)

target_include_directories(thermodrive PRIVATE src)

target_compile_definitions(thermodrive PRIVATE
    THERMODRIVE_MODE=${THERMODRIVE_MODE}
    THERMODRIVE_BROWNOUT_DV=${THERMODRIVE_BROWNOUT_DV}
    THERMODRIVE_SOFTSTART_HOLD_S=${THERMODRIVE_SOFTSTART_HOLD_S}
    THERMODRIVE_BROWNOUT_COOLDOWN_S=${THERMODRIVE_BROWNOUT_COOLDOWN_S}
)

target_link_libraries(thermodrive
    pico_stdlib
    hardware_adc
    hardware_clocks
    hardware_flash
    hardware_i2c
    hardware_sync
    hardware_pwm
    hardware_pio
    onewire_library
)

pico_add_extra_outputs(thermodrive)

# Useful for debugging via picoprobe / minicom
pico_enable_stdio_usb(thermodrive 1)
pico_enable_stdio_uart(thermodrive 1)
