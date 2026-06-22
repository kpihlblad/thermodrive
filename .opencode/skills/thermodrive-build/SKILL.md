---
name: thermodrive-build
description: Build, validate, and flash the thermodrive Pico firmware across all variants (FIXED, AEO, DISCOVER, SCOPE).
compatibility: opencode
---

## Purpose

Use this skill when the task involves building, validating, flashing, or diagnosing the `thermodrive` Pico firmware.

## Project Facts

- Project path: `/home/kalle/pico/thermodrive`
- SDK path: `/home/kalle/pico/pico-sdk`
- Target: RP2040 Pico
- Output target: `thermodrive`
- Primary artifact: `thermodrive.uf2`
- Linked SDK libraries: `pico_stdlib`, `hardware_adc`, `hardware_flash`, `hardware_sync`, `hardware_pwm`, `hardware_pio`
- 1-Wire library: `onewire_library` (verbatim from pico-examples/pio/onewire, PIO-based)

## Build Commands

Default (AEO always):

```bash
cmake -B build -S .
cmake --build build
```

DISCOVER mode (enumerate 1-Wire devices):

```bash
cmake -B build-disc -S . -DTHERMODRIVE_MODE=1
cmake --build build-disc
```

SCOPE mode (ADC streaming CSV):

```bash
cmake -B build-scope -S . -DTHERMODRIVE_MODE=2
cmake --build build-scope
```

## Validation Checklist

- Confirm CMake config succeeds.
- Confirm build succeeds without compiler errors or warnings.
- Confirm `.uf2`, `.elf`, `.bin`, and `.hex` files exist in the build directory.
- Validate DISCOVER + SCOPE variants when changing shared code.
- Do not modify `pico-sdk` or workspace-level projects unless explicitly requested.

## Flashing

Use the debug probe (picoprobe via SWD) with:

```bash
openocd -f openocd.cfg -c "program build/thermodrive.elf verify reset exit"
```

Replace `build/` with e.g. `build-disc/` for variant builds.

If using the BOOTSEL method, use the generated `.uf2` file instead.

## Compile-time Knobs

| Define | Default | Description |
|---|---|---|
| `THERMODRIVE_MODE` | 0 | Run mode: 0=normal, 1=DISCOVER, 2=SCOPE |
| `THERMODRIVE_BROWNOUT_DV` | 118 | Brownout threshold in tenths of a volt |
| `THERMODRIVE_SOFTSTART_HOLD_S` | 10 | Seconds at 2000 RPM before ramping |
| `THERMODRIVE_BROWNOUT_COOLDOWN_S` | 300 | Seconds of lockout after brownout |
