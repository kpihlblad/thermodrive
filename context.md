# thermodrive — Conversation Context Dump

Dumped: 2026-05-14

---

## Goal

Scaffold the thermodrive project for Pico-based BD35F compressor control with failsafe, alarms, multi-sensor DS18B20 temperature sensing, flash persistence, and diagnostic modes (DISCOVER, SCOPE).

---

## Constraints & Preferences

- Boat environment: 12 V rail with spikes, solar/DC-DC charger masking BMS trips, compressor inrush can brown-out the Pico.
- BD35F controller variant likely the cheaper one without internal AEO.
- Hard guarantee required: parallel mechanical thermostat as backup, always-soft-start, brownout lockout, audible diagnostics.
- Do not use non-logic-level MOSFETs (2N7000) for 3.3 V-GPIO-driven switches; use BJT (BC547B) for the gas-reminder piezo, or AO3400A/BS170 for the BD35F MOSFETs.
- Identify DS18B20 sensors by connecting one at a time and dumping ROM ID via USB CDC serial.
- PIO 1-Wire **now in use** — swapped in the verbatim `pico-examples/pio/onewire/onewire_library` (BSD-3-Clause, mjcross). The bit-bang fallback was deleted because the PIO driver is the reference design Adafruit / Maxim point at and gives microsecond-accurate timing without disabling IRQs.
- Flash persistence uses log-structured wear levelling across **four** reserved 4 KB sectors (**512 slots total**, ~140 year endurance at 100 writes/day). Expanded from the original 2-sector design to give a misbehaving firmware (reboot loop / brownout ping-pong) 512 boots of headroom before the first sector erase.

---

## Done

### gas-reminder (sibling project)
- Built gas-reminder default firmware successfully (`cmake -B build && cmake --build build`).
- Confirmed Pico live via OpenOCD (CMSIS-DAPv2, RP2040 DPIDR 0x0bc12477, both cores, 4 breakpoints + 2 watchpoints).
- Validated gas-reminder NPN low-side piezo driver schematic — no short-circuit paths, adequate margins (2.6 mA base current, ~500 mA supportable collector current).
- Updated gas-reminder/README.md with full hardware diagram.

### thermodrive — project scaffolding
- Created AGENTS.md: full design document (AEO rules, 4-level MOSFET switching topology, brownout loop analysis, mech failsafe wiring + T-line voltage sensing, alarm morse codes).
- Created README.md: build instructions, compile-time knobs, alarm table.
- Created CMakeLists.txt: builds with `THERMODRIVE_AEO` (0=FIXED, 1=AEO) and `THERMODRIVE_MODE` (0=normal, 1=DISCOVER, 2=SCOPE); all safety features unconditional.
- Copied `pico_sdk_import.cmake` from gas-reminder.

### thermodrive — source modules (all compile-verified, FIXED + AEO variants)
- **bd35f.c/.h** — 4-level one-hot MOSFET driver (OFF, 2000, 2500, 3000, 3500 RPM).
- **aeo.c/.h** — Secop AEO algorithm (9.4 rpm/min ramp up, 48-min stall detection, last-cutout-RPM persistence).
- **policy_fixed.c/.h** — 3-zone thermostat with hysteresis and evaporator over-cool target.
- **battery.c/.h** — ADC brownout latch with 5-minute compulsory cooldown.
- **failsafe.c/.h** — T-line voltage supervisor via 47k/47k ADC divider (detects FS_OK / FS_MECH_ACTIVE / FS_DRIVER_FAULT).
- **buzzer.c/.h** — non-blocking morse pattern player; **patterns F/W/B/M/S/D** (boot, watchdog reboot, brownout, mech active, sensor fault, driver fault).
- **onewire_library/** — verbatim copy of `pico-examples/pio/onewire/onewire_library` (BSD-3-Clause, mjcross). PIO state machine clocked at 1 µs/instruction with side-set pin direction.
- **ow_rom.h** — verbatim 1-Wire ROM command constants (OW_SKIP_ROM, OW_MATCH_ROM, OW_SEARCH_ROM, …).
- **ds18b20.c/.h** — high-level multi-sensor driver on top of the PIO library. Owns a static `OW` struct; ROM codes stored as `uint64_t`. DISCOVER mode enumerates the bus and prints ROM codes + a quick temperature for sensor identification.
- **sensor_config.h** — ROM-code-to-role mapping as `uint64_t` macros (placeholder `0xFFFFFFFFFFFFFFFF` per role, edit after discovery).
- **persist.c/.h** — log-structured wear-levelled flash store: **four reserved 4 KB sectors** at top of 2 MB flash, 32-byte records, 128 slots/sector, **512 total**. Stores `last_cutout_rpm`, `brownout_count`, `total_runtime_min`, `total_starts`, `watchdog_reboots`. Writes go through `flash_safe_execute()`.
- **scope_mode.h/.c** — streaming ADC diagnostic mode (cycles compressor OFF/2000/2500/3000/3500/OFF, 15 s per step, streams T-line + Vbat as CSV at ~1 kHz via USB).
- **main.c** (now `src/main.c`) — top-level state machine (BOOT → SOFTSTART → RUNNING → OFF/BROWNOUT) with:
  - **`watchdog_enable_caused_reboot()` captured before any other SDK init** — distinguishes hung-firmware reset from clean power-on. On watchdog reboot: bump `pd.watchdog_reboots`, persist immediately, chirp morse W.
  - Hardware watchdog enabled at 4 s timeout, `pause_on_debug=true`. Main loop sleeps 10 ms → 400× margin.
  - Persist integration (load state at boot, save on cutout and brownout)
  - Warm-start support (skip soft-start if compressor was running recently)
  - DISCOVER mode dispatch (-DTHERMODRIVE_MODE=1)
  - SCOPE mode dispatch (-DTHERMODRIVE_MODE=2)
  - Normal mode with soft-start, brownout lockout, failsafe, policy, alarms

### This session (2026-05-14)

1. **Fan module (fan.c/fan.h)** — PC fan control with **minimum 30-second on-time**:
   - `fan_set(true/false)` — request on/off; off is deferred if < 30s elapsed.
   - `fan_tick()` — applies deferred off once minimum on-time expires.
   - Mode-driven policy: fan is forced ON during DEFROST, gradient-only during ICE/FAULT/DAY/NIGHT.
   - Integrated into `src/main.c`: `fan_tick()` called in fast loop (after `buttons_tick()`), mode changes call `fan_mode_change()`.
   - Based on PC fan theory: 4-pin fan, PWM driven by Pico at ~25 kHz, tacho on another GPIO (optional).

2. **moved main.c → src/main.c** — Project root `main.c` moved to `src/main.c` for consistency with other modules. Updated `CMakeLists.txt` (`main.c` → `src/main.c`) and includes within `src/main.c` (no more `src/` prefix needed since files now share the same directory).

3. **Project-level LSP / clangd setup** — so the editor can find pico-sdk headers:
   - Added `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` to `CMakeLists.txt` so CMake generates `build/compile_commands.json`.
   - Symlinked `build/compile_commands.json` → `thermodrive/compile_commands.json` (project root).
   - Created `.clangd` with `-target=arm-none-eabi` and newlib-inline include path.
   - LSP now understands `pico/stdlib.h` etc. — zero spurious errors.

4. **ADC config fix in battery.c** — Changed from `adc_set_round_robin(0x03)` to explicit `adc_select_input(ADC_VBAT)` before each read, because the ADC IRQ handler shares GPIO26 (T-line) and GPIO27 (Vbat). Round-robin overwrites the shared FIFO without enough context.

5. **GPIO reassignments in pins.h**:
   - BUZZER_GPIO → **GPIO14** (was GPIO15)
   - FAN_GPIO → **GPIO15** (was GPIO14, moved so BUZZER and FAN are non-conflicting)
   - VBAT_GPIO divider: changed from 100k/100k to **5.6 kΩ series + 3.3 V zener** clamp for proper ADC protection.

6. **ADC input protection documented** — Added section to `thermodrive-hardware` skill: every ADC input fed from the 12 V domain gets a 5.6 kΩ series resistor + 3.3 V zener (BZX55C3V3, Electrokit **40310015**) + 100 nF cap to GND. This protects the RP2040's 3.3 V max from load-dump transients on the boat rail.

7. **Zener article number verified** — BZX55C3V3 (DO-35, 3.3 V, 500 mW), Electrokit art. **40310015**, 0.25 SEK, 473 in stock. Not BZX84C3V3 (SOT-23) as originally guessed.

8. **Enums in C** — Learned that C enum values must fit in `int` range (at least −32768…65535 in practice; strictly −2³¹…2³¹−1 per standard). Our `bd35f_rpm_t` values (2000…3500) are well within that.

### Build verification
- ✅ Default (FIXED) variant builds clean: `cmake -B build && cmake --build build` — zero warnings.
- ✅ AEO variant builds clean: `cmake -B build-aeo -S . -DTHERMODRIVE_AEO=1 && cmake --build build-aeo` — zero warnings.
- ⏳ DISCOVER variant (`-DTHERMODRIVE_MODE=1`) — not explicitly built in this session but uses the same translation unit, so should be fine. Worth running once before flashing.
- ⏳ SCOPE variant (`-DTHERMODRIVE_MODE=2`) — same caveat.
- Firmware size: ~44 KiB text. Plenty of headroom in the 2 MB flash; data sectors live in the top 16 KiB.

### Honest audit (persist.c safety review)
- Sector offsets are 4 KiB-aligned and end exactly at `PICO_FLASH_SIZE_BYTES` — within SDK's `hard_assert` bounds.
- 32-byte slots never straddle a 256-byte page boundary (256 % 32 == 0).
- `do_program`'s `0xFF` padding is safe even when other slots in the same page are already written — NOR flash page program leaves `1` bits unchanged.
- `flash_safe_execute()` disables IRQs around erase/program; single-core firmware so no `flash_safe_execute_core_init()` needed.
- Four-sector design means three sectors always hold valid records during an erase — power-fail atomic.
- `seq` is `uint32_t` so wraparound is at ~117 000 years at 100 writes/day. Not a real concern; comment in `persist.c` notes the curiosity.

### OpenCode commands/skills
- `.opencode/commands/` and `.opencode/skills/` DO exist for thermodrive:
  - **thermodrive-build** skill — build, validate, and flash workflows
  - **thermodrive-firmware** skill — firmware behavior, timing, 1-Wire, sensor config, GPIO changes
  - **thermodrive-hardware** skill — 12 V power, BD35F driver, MOSFET selection, mechanical thermostat wiring

### Bench testing (requires hardware)
1. Build default firmware, flash via probe, verify USB CDC serial output.
2. DS18B20 discovery: connect one sensor at a time, build DISCOVER variant, dump ROM IDs, edit sensor_config.h, verify all three report temperatures.
3. T-line ADC sensing: connect known resistor codes (0 Ω / 277 Ω / 692 Ω / 1523 Ω) across T-C, verify failsafe_tick() returns correct state.
4. BD35F MOSFET driver: cycle through 4 speeds, measure T-C resistance with DMM, confirm one-hot switching and pulldowns.
5. Scope mode: run SCOPE variant, capture CSV output, verify T-line and Vbat readings at each compressor speed.

---

## Key Technical Decisions

| Decision | Choice | Rationale |
|---|---|---|
| Default policy | FIXED (THERMODRIVE_AEO=0) | AEO opt-in; safety scaffolding unconditional |
| Soft-start | 2000 RPM for 10 s always | Prevents BMS brownout loop from repeated high-inrush starts |
| Brownout latch | 11.8 V threshold, 5 min lockout | Clean low-voltage event visible to BMS; prevents solar-charger masking |
| Mech failsafe | Parallel thermostat shorts T-C (2000 RPM) | Hardware backup if Pico dies; sensed via ADC0 47k/47k divider |
| 1-Wire | **PIO** (pico-examples onewire_library, verbatim) | Reference implementation, µs-accurate timing without disabling IRQs |
| Flash storage | Log-structured, **four** 4 KB sectors, 32 B records | ~140 year endurance at 100 writes/day; 512 boots of reboot-loop headroom |
| Watchdog | RP2040 hardware WDT, 4 s timeout, 10 ms kicks | 400× margin; `watchdog_enable_caused_reboot()` bumps persisted counter + W morse chirp |
| Sensor config | Hard-code ROM IDs (`uint64_t`) after discovery | Deterministic sensor order |
| Fan min on-time | 30 seconds | Prevents short-cycling the PC fan |  

---

## Hardware Reference

### BD35F T-line model (from datasheet inference)
- Internal source: ~5.5 V through ~1.1 kΩ impedance
- Speed-resistor codes: OFF = open, 2000 = 1523 Ω, 2500 = 692 Ω, 3000 = 277 Ω, 3500 = 0 Ω

### MOSFET picks for BD35F driver
- AO3400A (SMD, electrokit 41018597) or BS170 (TH, electrokit 40320170)
- Both logic-level, Vgs(th) < 2 V

### Supply chain note
- electrokit.se is DEAD → use electrokit.com

### Pin assignments (pins.h)
- BD35F MOSFETs: GPIO2–GPIO5 (one per speed tap)
- T-line sense: ADC0 (GPIO26)
- Vbat sense: ADC1 (GPIO27) — via 5.6 kΩ + 3.3 V zener clamp
- DS18B20 data: GPIO6
- Buzzer: **GPIO14** (was GPIO15, swapped with FAN)
- Fan: **GPIO15** (was GPIO14, swapped with BUZZER)

### ADC input protection
- Every ADC input from 12V domain (VBAT_GPIO, LIGHT_GPIO, T-line on GPIO26):
  - 5.6 kΩ series resistor (limits zener current during transients)
  - 3.3 V zener to GND (BZX55C3V3 DO-35, Electrokit **40310015**)
  - 100 nF cap to GND (anti-aliasing)
- T-line on GPIO26 already has 47k/47k divider → output is ~2.75 V max, safe without clamp. Add clamp as belt-and-suspenders.

### BOM additions
- BZX55C3V3 (3.3 V zener, DO-35, 500 mW) — Electrokit art. 40310015, 0.25 SEK

---

## File Inventory

```
thermodrive/
├── AGENTS.md
├── CMakeLists.txt              (Pattern B; adds onewire_library subdir, links hardware_pio)
├── .clangd                     (arm-none-eabi target, newlib-include path for LSP)
├── compile_commands.json → build/compile_commands.json  (symlink for clangd)
├── README.md
├── context.md                  ← THIS FILE
├── pico_sdk_import.cmake
├── .opencode/
│   └── skills/
│       ├── thermodrive-build/
│       ├── thermodrive-firmware/
│       └── thermodrive-hardware/
└── src/
    ├── aeo.c / aeo.h
    ├── battery.c / battery.h
    ├── bd35f.c / bd35f.h
    ├── buzzer.c / buzzer.h      (now has BUZZ_WATCHDOG = morse W)
    ├── ds18b20.c / ds18b20.h    (PIO-based, uint64_t ROM codes)
    ├── failsafe.c / failsafe.h
    ├── fan.c / fan.h            (NEW — PC fan, 30 s minimum on-time)
    ├── main.c                   (moved from project root)
    ├── onewire_library/         (verbatim from pico-examples)
    │   ├── CMakeLists.txt
    │   ├── onewire_library.c
    │   ├── onewire_library.h
    │   └── onewire_library.pio
    ├── ow_rom.h                 (verbatim from pico-examples)
    ├── persist.c / persist.h    (4-sector log-structured store, 512 slots)
    ├── pins.h
    ├── policy_fixed.c / policy_fixed.h
    ├── scope_mode.c / scope_mode.h
    └── sensor_config.h          (uint64_t ROM codes per role)
```

(Files removed: `src/onewire.c`, `src/onewire.h`, `src/policy_fixed.c`, `src/policy_fixed.h`.)

### This session — consolidation (2026-05-15)
- **All floors/roofs/targets consolidated** into `mode_params_t` (box_min/max, evap_min/max, gradient_max_cdc, rpm_max) — single source of truth in `src/modes.c`.
- **AEO unconditional** — removed `THERMODRIVE_AEO` ifdef and cache var from CMakeLists.txt and all sources; always builds the AEO path.
- **policy_fixed deleted** — thermostat + AEO logic now lives together; `target_rpm_for` in main.c is a one-liner calling `aeo_ideal_rpm()` capped by mode rpm_max.
- **Fan near-roof rule** — if either box sensor ≥ box_max_cdc − 25 cdc, fan forced on (mixing). Gradient check still honoured when inside band. `gradient_max_cdc = -1` means always on (DEFROST).
- **Build clean** — zero warnings, zero errors.
- `ds18b20_read_cdc` / `FAN_*_CDC` naming adopted throughout (centidegrees Celsius).

---

## Immediate Next Steps (in order)

1. **Confirm DISCOVER + SCOPE variants build** (`cmake -B build-disc -DTHERMODRIVE_MODE=1 && cmake --build build-disc`).
2. **Bench-test** (hardware): DS18B20 discovery → ROM IDs into sensor_config.h → T-line ADC → MOSFET driver → Scope mode → watchdog hang test.

(End of file)
