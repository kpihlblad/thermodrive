---
name: thermodrive-firmware
description: Modify the thermodrive firmware behavior, control strategy, sensor config, 1-Wire driver, or GPIO assignments safely.
compatibility: opencode
---

## Purpose

Use this skill when changing firmware behavior in `main.c`, sensor config, speed policies, or any `src/*.c`/`src/*.h` module.

## Architecture

```
main.c  (top-level state machine: BOOT → SOFTSTART → RUNNING → OFF/BROWNOUT)
  │
  ├── bd35f.c       — 4-level one-hot MOSFET driver (OFF/2000/2500/3000/3500)
  ├── aeo.c         — Adaptive Energy Optimization (always on)
  ├── ds18b20.c     — DS18B20 multi-sensor driver on PIO 1-Wire
  ├── battery.c     — ADC brownout latch with 5-min cooldown
  ├── failsafe.c    — T-line voltage supervisor (mech thermostat sense)
  ├── buzzer.c      — Non-blocking morse pattern player
  ├── persist.c     — Log-structured 4-sector flash store (512 slots)
  └── scope_mode.c  — ADC streaming diagnostic mode
```

## Key Behaviors

- **Soft-start always**: every compressor cycle begins at 2000 RPM for 10 s (override with `THERMODRIVE_SOFTSTART_HOLD_S`). Prevents BMS brownout loop.
- **Brownout lockout**: when VSYS < 11.8 V, compressor OFF for 5 min. Counter persisted in flash.
- **Watchdog**: 4 s timeout, kicked every loop (10 ms). `watchdog_enable_caused_reboot()` detected at boot → increments `watchdog_reboots` in flash, plays morse W.
- **Mech failsafe**: parallel mechanical thermostat shorts T-C (2000 RPM). Sensed via ADC0 with 47k/47k divider. If T is low but we're commanding OFF, plays morse M.
- **Boot diagnostics**: morse F = cold boot, W = watchdog reboot, B = brownout recovery, M = mech active, S = sensor fault, D = driver fault.

## Configuration

Prefer CMake cache options instead of editing source defaults:

```bash
cmake -B build -S . -DTHERMODRIVE_BROWNOUT_DV=118
```

Source fallbacks in `main.c` or `CMakeLists.txt`.

## Sensor Configuration

After physical sensor discovery, edit `src/sensor_config.h` with the uint64_t ROM codes:

```c
#define SENSOR_ROM_EVAP    ((uint64_t)0x002800AABBCCDDEE28ull)
#define SENSOR_ROM_BOTTOM  ((uint64_t)0x002800112233445528ull)
#define SENSOR_ROM_TOP     ((uint64_t)0x002800998877665528ull)
```

Leave any unused role as `0xFFFFFFFFFFFFFFFFull`.

## Editing Rules

- Keep one-hot invariant in `bd35f.c`: always set all gates low before raising one.
- Preserve soft-start sequence unless explicitly changing start behavior.
- Preserve watchdog (4 s) and main loop idle (10 ms) margin.
- After changing any `src/*.c` file, validate all four build variants.
- If timing constants change, update `AGENTS.md` and `README.md`.
- `scope_mode.c` is a noreturn diagnostic mode — keep it isolated.
