# thermodrive

Pico-driven controller for a marine icebox using a Secop/Danfoss **BD35F**
DC compressor. Replaces the bimetallic thermostat with a smarter
multi-speed strategy, while keeping the old mechanical thermostat as a
parallel hardware failsafe.

> Both build variants (FIXED and AEO) compile and link clean. The PIO
> 1-Wire driver is in place (verbatim from `pico-examples`), DS18B20 is
> wired up on top of it, log-structured flash persistence is live across
> four wear-levelled sectors, and the hardware watchdog distinguishes
> watchdog-caused reboots from clean boots. Bench testing is the
> remaining gate.

## Why this project exists

The boat has:

- A solar / DC-DC charger that sometimes elevates the bus voltage enough
  to spook the BMS.
- A BMS with a two-way MOSFET (charge + discharge) that can latch off.
- A BD35F compressor with a sizable inrush current at start.

A naive controller restarting the compressor at high speed after every
brownout would loop indefinitely and never let the BMS detect a clean
low-voltage event. **thermodrive** is designed around that:

1. **Always soft-start** at 2000 RPM, holding for ~10 s before ramping.
2. **Latch brownouts** for 5 minutes — force the rail to stay low so the
   BMS actually trips.
3. **Audible alarms** on every interesting transition so you can diagnose
   from the cabin without a laptop.
4. **Mechanical thermostat in parallel** as a hardware-only failsafe. If
   the Pico dies, the bimetallic switch shorts T-C and the compressor
   runs at the slowest (most efficient) speed until you fix the Pico.

## Speed-selection policy

Always **AEO** (Secop Adaptive Energy Optimization) — the 9.4 RPM/min
ramp, warm-start memory, 48-min stall detection and quantisation to the
four discrete BD35F speeds are built in. No compile-time switch remains.

## Hardware overview

See `AGENTS.md` for the gory details. Short version:

- **4 logic-level N-MOSFETs** (AO3400A or BS170), each in series with a
  resistor (0, 277, 692, 1523 Ω) between the BD35F's T and C terminals.
  Gates driven from GPIO 2–5, each with a 10 kΩ pulldown to GND.
- **3× DS18B20** on one 1-Wire bus (GPIO 16, 4.7 kΩ pull-up): box,
  evaporator, optional second box sensor.
- **ADC0 (GPIO 26)** senses the BD35F T-line voltage via a 47 k / 47 k
  divider — detects when the mechanical thermostat is shorting T-C.
- **ADC1 (GPIO 27)** senses the DC bus voltage via a 10:1 divider.
- **GPIO 15** drives a piezo through the same NPN circuit as
  `gas-reminder` (see that project's README for the schematic).

## Build

```bash
cmake -B build -S .
cmake --build build
```

Built artefacts land in `build/thermodrive.uf2` — flash via BOOTSEL or
the debug probe.

### Build-time knobs

| Variable | Default | Purpose |
|---|---|---|
| `THERMODRIVE_BROWNOUT_DV` | `118` | Brownout threshold, tenths of V |
| `THERMODRIVE_SOFTSTART_HOLD_S` | `10` | Seconds at 2000 RPM at start |
| `THERMODRIVE_BROWNOUT_COOLDOWN_S` | `300` | Brownout lockout duration |

## Alarms (morse on the piezo)

| Code   | Letter | Meaning                                                          |
|--------|--------|------------------------------------------------------------------|
| `··—·` | F      | Boot / cold start ("Freezer alive")                              |
| `·——`  | W      | Watchdog-caused reboot ("Watched-out")                           |
| `—···` | B      | Brownout latched                                                 |
| `——`   | M      | Mechanical thermostat is active (Pico is OFF but T is pulled low) |
| `···`  | S      | Sensor fault (DS18B20 read failed)                               |
| `—··`  | D      | Driver fault (commanded ON but T didn't pull low)                |

If you hear **W** instead of **F** at startup, the previous boot ended
in a watchdog reset — the persisted `watchdog_reboots` counter is the
audit trail. Repeated W chirps mean the firmware is stuck in a hang
loop; check the USB serial log.

## Flash persistence

A log-structured store occupies the **top four 4-kB sectors** of the
RP2040's QSPI flash (`src/persist.c`). Each record is 32 bytes — 128
slots × 4 sectors = **512 slots** total. Writes append into the first
blank slot; when all sectors fill, the sector with the lowest-seq
records is erased.

Persisted fields:

| Field              | Purpose                                       |
|--------------------|-----------------------------------------------|
| `last_cutout_rpm`  | AEO warm-start memory                         |
| `brownout_count`   | Lifetime brownout-latch events                |
| `total_runtime_min`| Lifetime compressor minutes                   |
| `total_starts`     | Lifetime compressor start count               |
| `watchdog_reboots` | Lifetime watchdog-caused reboots              |

**Why four sectors and not two?** A misbehaving firmware that writes
one record per boot (watchdog loop, brownout ping-pong) can spin for
512 boots before forcing the first flash erase, instead of 256.
Endurance at 100 writes/day works out to **~140 years** per sector
before approaching the W25Q16's 100 000-erase-cycle limit. Cost: 16 kB
out of 2 MB. Bargain.

Writes go through `flash_safe_execute()` — IRQs disabled around the
flash op so XIP stays consistent.

## Watchdog

The RP2040's hardware watchdog is armed in `main()` with a **4-second**
timeout and `pause_on_debug=true`. The main loop kicks it every 10 ms,
so we have a 400× margin under normal operation.

On every boot, `watchdog_enable_caused_reboot()` is read **before any
other SDK init** — this is the one reliable way to tell "firmware hung"
from "fresh power-on" because the SDK clears the flag once it kicks the
watchdog itself. If the flag was set, we bump `watchdog_reboots` in
flash immediately (so a reboot loop accumulates the count instead of
losing it on the next reset) and chirp the **W** morse code.

The MOSFET gate pulldowns are the hardware backstop: a watchdog reset
drops every GPIO to high-Z, the pulldowns turn the compressor OFF, and
the mechanical thermostat (in parallel across T-C) takes over at the
slowest speed until the firmware comes back.

## Status of the code

| Module                                    | State                                                 |
|-------------------------------------------|-------------------------------------------------------|
| `bd35f` (4-level MOSFET driver)           | **complete**                                          |
| `aeo` (AEO algorithm)                     | **complete** (compile-flagged off by default)         |
| `policy_fixed` (3-zone thermostat)        | **complete**                                          |
| `battery` (ADC + brownout latch)          | **complete**                                          |
| `failsafe` (T-line sense)                 | **complete**                                          |
| `buzzer` (morse piezo)                    | **complete** (now includes W for watchdog reboots)    |
| `ds18b20` + `onewire_library` (PIO 1-Wire) | **complete** — uses pico-examples PIO driver verbatim |
| `persist` (4-sector flash store)          | **complete**                                          |
| Watchdog reboot detection + counter       | **complete**                                          |
| `scope_mode` (CSV-over-USB diagnostics)   | **complete**                                          |
| OpenCode commands / skills                | **TBD**                                               |
| Bench-tested on real BD35F + sensors      | **TBD** (no hardware access yet)                      |

Both FIXED and AEO variants build clean. Ready for the bench as soon as
hardware shows up.
