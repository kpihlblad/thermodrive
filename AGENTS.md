# AGENTS.md — thermodrive

Notes for AI coding agents (and future me) about this project. The project
itself is empty so far — this file captures the design before any code is
written, forked out of the `gas-reminder` discussions.

## Purpose

Replace the simple bimetallic / NTC thermostat on a marine icebox with a
Pico-driven controller that:

1. Reads 2–3 **DS18B20** 1-Wire temperature sensors:
   - one bonded to the **evaporator** (ice-up / icing rate detection)
   - one or two in the **box air** (mean box temperature, gradient)
2. Drives a **Secop / Danfoss BD35F** DC compressor controller via its `T`
   (thermostat) input by selecting one of four discrete speed levels.

The BD35F has no PWM speed input — speed is selected by a resistor (or
current sink) between the `T` and `C` terminals on the controller.

## BD35F speed table (from datasheet)

| R(T–C) | Current at T | Compressor RPM |
|---|---|---|
| 0 Ω (short) | 5 mA | 2000 (slowest) |
| 277 Ω | 4 mA | 2500 |
| 692 Ω | 3 mA | 3000 |
| 1523 Ω | 2 mA | 3500 (fastest) |

Inferred controller model: `T` is fed from an internal voltage source of
≈ 5.5 V through ≈ 1.1 kΩ source impedance. Selecting external resistance
from `T` to `C` divides the voltage and sets the current. **No external
power required for the T input** — the BD35F sources its own.

User decision: **low resistance = low speed** is the desired mapping. The
controller "wakes up" already at minimum speed when shorted, ramps up when
resistance is added. This matches energy-efficient operation in a marine
fridge — quiet, low current, long compressor life.

## Switching topology

```
                    BD35F controller
                    ┌────────┐
                    │   T  ──┼────┬────────┬────────┬────────
                    │        │    │        │        │
                    │   C  ──┼┐   R_A      R_B      R_C
                    └────────┘│   277 Ω    692 Ω    1523 Ω
                              │   │        │        │
                              │  D│       D│       D│
                              │  ┌┴┐      ┌┴┐      ┌┴┐
                              │  │Q│      │Q│      │Q│  AO3400A (SOT-23)
                              │  │A│      │B│      │C│  or BS170 (TO-92)
                              │  └┬┘      └┬┘      └┬┘
                              │  S│       S│       S│
                              │   │        │        │
                              │   ●────────●────────●──── GND (= BD35F C)
                              │   │
                              │   ├──── 10k pulldowns on each gate ── GND
                              │   │
                              │  GPIO_A   GPIO_B   GPIO_C  (from Pico
                              │                             via 220 Ω
                              │                             gate resistors)
                              │
                              └─── common with Pico GND
```

### How speed is selected

Only **one MOSFET on at a time** (or none).

| GPIO_A | GPIO_B | GPIO_C | Effective R | Speed |
|---|---|---|---|---|
| 0 | 0 | 0 | open (no path) | **OFF** — compressor stops |
| 1 | 0 | 0 | 277 Ω | 2500 RPM |
| 0 | 1 | 0 | 692 Ω | 3000 RPM |
| 0 | 0 | 1 | 1523 Ω | 3500 RPM |
| — | — | — | (short T–C externally) | 2000 RPM |

To get the **2000 RPM (lowest)** state, either:

- **Option 1 (recommended):** add a 4th MOSFET `Q_LOW` with `R = 0 Ω`
  (i.e. drain straight to source). Drives a hard short. Simpler logic, all
  four speeds handled the same way.
- **Option 2:** route GPIO_LOW directly to the T input via the MOSFET only,
  no resistor. Same thing, just emphasizes that one channel has no R.

Pick **Option 1** with `R_LOW = 0 Ω` for symmetry and one-hot encoding.

### Why MOSFETs and not BJTs

- We need the on-state resistance to be **much less** than 277 Ω so it
  doesn't shift the 2500 RPM speed. AO3400A has Rds(on) ≈ 30 mΩ at
  Vgs = 4.5 V, BS170 has ~5 Ω at Vgs = 10 V (still tens of mΩ at 3.3 V
  for logic-level parts).
- A BJT in saturation has Vce(sat) ≈ 0.2 V at the 2–5 mA we're sinking,
  which would shift the apparent T-to-C voltage by 0.2 V → measurable RPM
  drift. MOSFET drop is microscopic.
- Both BD35F T and Pico GPIO are in the 3.3–5.5 V range, so logic-level
  N-channel MOSFETs are a perfect fit.

### Transistor pick

- **AO3400A** (SOT-23, N-ch, 30 V / 5.7 A, Vgs(th) ≈ 1.4 V) — Electrokit
  art. 41018597, 0.80 SEK each at 100+ pcs. Tiny, modern, logic-level.
- Through-hole alternative: **BS170** (TO-92) — Electrokit art. 40320170,
  1.60 SEK. Hand-solderable on a breadboard prototype.

### Gate resistors and pulldowns

- **220 Ω series** between each Pico GPIO and the corresponding gate.
  Limits gate-charge inrush so the Pico's GPIO doesn't see a momentary
  short into the gate capacitance (~few hundred pF). Not strictly required
  at our switching speed (no PWM — just on/off at fridge-cycle timescale),
  but good hygiene.
- **10 kΩ pulldown** from each gate to GND. Ensures the MOSFET is off
  while the Pico GPIO is floating (boot-up window, reset, code crash).
  This is essential — we do NOT want a stuck MOSFET to hold the compressor
  at one speed if the firmware locks up. (A second-line safeguard is the
  hardware watchdog, see below.)

## Sensor wiring (DS18B20)

```
   +3.3V ──── 4.7 kΩ ──┬─── DQ (Pico GPIO_1WIRE, e.g. GPIO16)
                       │
                       ●─── DQ line to all DS18B20 sensors (parasitic or
                            normal power; recommend normal power on the
                            evaporator sensor because of long cable runs)
   3.3V ──── VDD of each sensor (3-wire mode)
   GND  ──── GND of each sensor
```

Notes:

- Three sensors on one bus is well within DS18B20 spec; each has a unique
  64-bit ROM ID. Discover them at boot, store ID-to-role mapping in code
  or in flash.
- Marine-cable length: keep DQ < 3 m if possible. Beyond that, lower the
  pull-up (e.g. 2.2 kΩ) and consider shielded twisted pair.
- The evaporator sensor needs **thermal contact** (epoxy / thermal
  adhesive) and **electrical isolation** from the evaporator metal if the
  evaporator is grounded to the boat's 12V negative — avoid ground loops.

## Control strategy — AEO (Adaptive Energy Optimization)

We implement the Secop/Danfoss AEO algorithm in firmware. The real AEO is
a feature of the *high-speed electronic unit* variant; we reproduce it on
top of the basic resistor-table controller by computing the target speed
in software and quantising to our 4 discrete steps (2000 / 2500 / 3000 /
3500 RPM).

### AEO rules (from BD35F datasheet)

1. **Cold start** (after power-cut, first boot): start at **3250 RPM**.
2. **Warm start** (after a thermostat cut-out, Pico stayed alive):
   `start_speed = previous_cutout_speed − 300 RPM`.
3. **Ramp** during a run: `+9.4 RPM / minute`.
4. **Cut-out speed** = `start_speed + 9.4 × runtime_minutes`.
5. **Target runtime** ≈ 24 minutes.
6. **Safety**: if the box hasn't reached setpoint in **48 minutes**, jump
   to **max speed** (3500 RPM) until it does.

### Quantisation

We can only command 2000, 2500, 3000, or 3500 RPM. So:

```
   ideal_rpm  ──>   commanded_rpm
   < 2250                2000
   2250 – 2749           2500
   2750 – 3249           3000
   ≥ 3250                3500
```

Internally we keep a continuous float `ideal_rpm` that follows the AEO
rules; we only quantise at the moment we drive the MOSFETs. This preserves
the slow ramp behaviour and the cut-out memory across cycles.

### State machine

```
                        ┌──────────────┐
        ┌── power-on ──>│ COLD_START   │  ideal=3250, soft-start sequence
        │               └──────┬───────┘
        │                      │
        │                      ▼
   ┌────┴────┐         ┌──────────────┐
   │   OFF   │<────────│   RUNNING    │ ramp +9.4 rpm/min
   │ (cut-   │ box <   │              │
   │  out)   │ setpt   │  runtime ≥48m │
   └────┬────┘ −0.5°C  │  → ideal=3500│
        │              └──────┬───────┘
        │ box >               │ runtime ≥ ~24m typical
        │ setpt+0.5°C         │
        │                     │
        ▼                     │
   ┌──────────────┐           │
   │ WARM_START   │<──────────┘
   │ ideal =      │   record cut_out_speed
   │ last_cutout  │
   │  − 300       │
   └──────┬───────┘
          │
          ▼
       RUNNING

   any state ──(Vbat < 11.8 V)──> BROWNOUT_LOCKOUT (see below)
   any state ──(evap < −28 °C)──> drop one quantised level
   any state ──(mech thermostat closed AND Pico command = OFF)
             ──> warn (probable Pico thermostat error, mech is taking over)
```

### Worked examples (from the datasheet)

- start=3250, run=15min → cut_out = 3250 + 9.4×15 ≈ **3390** RPM
- next start=3090, run=20min → cut_out = 3090 + 9.4×20 ≈ **3280** RPM
- next start=2980, run=30min → cut_out = 2980 + 9.4×30 ≈ **3260** RPM

Notice the *cut-out speed* converges to a steady-state matched to the
average load. That is the whole point of AEO.

## Brown-out resilience (CRITICAL on this boat)

### The problem

The boat has:

- A **BMS with a two-way MOSFET gate** (charge + discharge through the
  same FET pair).
- A **DC-DC solar charger** that can pull the battery rail high enough to
  spook the BMS into a protection trip.
- A **BD35F compressor** with a large inrush current at start.

Failure mode chain we want to avoid:

```
   Pico starts compressor at high speed (e.g. AEO cold-start at 3250)
         │
         ▼
   Compressor draws inrush → battery rail sags
         │
         ▼
   Pico's 5 V rail browns out → Pico resets
         │
         ▼
   MOSFET gates pulled low → compressor stops
         │
         ▼
   Battery recovers → Pico boots → AEO sees "cold start" → 3250 again
         │
         ▼
   ↻  loop forever, BMS never sees a clean low-voltage event,
       solar charger keeps masking the dip
```

End result: warm beer, destroyed food, grumpy crew.

### Mitigations (in firmware + hardware)

1. **Big input cap on the 5 V buck output** (470 µF low-ESR + 100 nF).
   Buys the Pico ~50–100 ms of ride-through during compressor inrush —
   long enough to either survive the sag or detect it cleanly.

2. **Soft-start sequence in software**, *always*, regardless of AEO
   state:
   - Step 0: command OFF, wait 1 s.
   - Step 1: command 2000 RPM (R = 0 Ω). Hold for **10 seconds**.
   - Step 2: ramp up one quantised step every 30 s until reaching the
     AEO `ideal_rpm` (quantised).
   This overrides the AEO start speed for the first ~minute of every
   compressor cycle. Yes, it costs a tiny bit of AEO optimality, but it
   eliminates the inrush brownout loop.

3. **Brownout latch** (`BROWNOUT_LOCKOUT` state). Watch VSYS via ADC. If
   it drops below **11.8 V** (12 V system) or **23.6 V** (24 V system) at
   any time, immediately:
   - command compressor OFF,
   - sound the alarm,
   - set a flag in flash (`brownout_count++`),
   - enter a **5-minute hard cooldown** before allowing any restart.
   This forces the rail to *stay* low long enough for the BMS to actually
   trip and protect the bank. The cooldown also prevents thrashing.

4. **Persistent state in flash** (the RP2040 has 2 MB of QSPI flash). Reserve
   the top **four 4-kB sectors** for a log-structured wear-levelled state store
   (`src/persist.c`):
   - 32-byte records, 128 slots/sector × 4 sectors = **512 slots total**
   - Each record holds: `last_cutout_rpm`, `brownout_count`,
     `total_runtime_min`, `total_starts`, `watchdog_reboots`, plus magic
     and CRC32.
   - New writes append into the first blank slot; once all four sectors
     are full, the sector with the lowest-seq records is erased.

   Why four sectors and not two? A misbehaving firmware that writes one
   record per boot (watchdog reboot loop, brownout ping-pong) can spin
   for **512 boots** before forcing the first erase, versus 256 with a
   two-sector layout. Flash cost: 16 kB out of 2 MB — negligible.

   Endurance: W25Q16 = 100 000 erase cycles/sector. At a pessimistic
   100 writes/day → 100 × 512 = 51 200 days/sector = **~140 years**.

5. **Hardware watchdog with reboot accounting.** Use the RP2040's
   built-in watchdog (`hardware_watchdog`):
   - `watchdog_enable(4000, pause_on_debug=true)` early in `main()`.
   - `watchdog_update()` every loop iteration (loop sleeps 10 ms; ample
     margin).
   - **Crucially**: capture `watchdog_enable_caused_reboot()` BEFORE any
     other SDK init. This flag is the only reliable way to distinguish
     "firmware hung and reset" from "fresh power-on". On a watchdog
     reboot:
       1. bump `persist_data_t.watchdog_reboots`,
       2. persist immediately (so a reboot loop accumulates the audit
          trail rather than losing it on the next reset),
       3. play the **W** morse alarm on the buzzer so the failure mode
          is audible from the cabin.

   The MOSFET gate pulldowns are still the last line of defence: a
   watchdog reset drops all GPIOs to high-Z, and the pulldowns then
   turn the compressor OFF. The watchdog itself can never command a
   speed — it can only kill the controller and let the hardware default
   take over.

6. **Boot-time diagnostic beep**. The piezo announces:
   - Power-on / cold start: morse **F** (`··—·`) — "Freezer" — one chirp.
   - Watchdog reboot: morse **W** (`·——`) — "Watched-out".
   - Brownout recovery: morse **B** (`—···`) — three slow beeps.
   - Mech-thermostat failsafe active: morse **M** (`——`) — two long.
   - Sensor fault: morse **S** (`···`) — three short.
   - Driver fault: morse **D** (`—··`) — commanded ON but T-line did not pull low.
   This makes it possible to diagnose at the panel without a laptop.

## Mechanical thermostat as parallel failsafe

The user keeps the old bimetallic thermostat **wired in parallel with the
Pico's MOSFETs**, across the BD35F `T` and `C` terminals.

```
   T ────┬─────────┬─────────┬─────────┬───────────────┐
         R=0       R=277     R=692     R=1523          │
         │         │         │         │               │
        [Q_L]    [Q_A]     [Q_B]     [Q_C]    (mech thermostat,
         │         │         │         │      closes when warm)
         │         │         │         │               │
   C ────┴─────────┴─────────┴─────────┴───────────────┘
                                            ↑
                                            └── shorts T-C when box warm
```

### Why this is safe

- The mechanical thermostat is a bimetallic switch: **closed when warm,
  open when cold**.
- When closed, it shorts T-C — same as `R = 0` — which is **2000 RPM**,
  the slowest and most efficient speed.
- This means: if the Pico is dead, crashed, browned-out, or factory-
  reset, the mechanical thermostat will still cool the box at the
  cheapest possible speed. Worst case: slightly less efficient, but the
  food stays cold.
- If the Pico is alive and the mech is also calling for cool, the
  parallel short still results in 2000 RPM — no conflict. The Pico can
  *only* command equal or faster; the mech sets the floor.

### Sensing the mechanical thermostat from the Pico

The BD35F's `T` line voltage tells us what is happening on the T-C link:

| Effective R(T-C) | V(T) approx |
|---|---|
| open (no one calling) | 5.5 V |
| 1523 Ω | 3.2 V |
| 692 Ω | 2.1 V |
| 277 Ω | 1.1 V |
| 0 Ω (short — mech closed or Q_L on) | 0 V |

Wire `T` through a **resistive divider** (e.g. 22 kΩ / 47 kΩ to GND) to
one of the Pico's ADC inputs (GPIO26 / ADC0). The divider:

- caps the worst-case input at `5.5 × 47 / (22+47) ≈ 3.75 V` — within
  the RP2040 ADC's 3.3 V range only marginally; bump the divider to
  47 k / 47 k for `≈2.75 V` peak to be safe, or add a 3.0 V zener
  clamp.
- pulls negligible current (< 100 µA) from the BD35F T input — won't
  shift the speed.

In firmware:

- Sample T every 1 s.
- If `V(T) ≈ 0 V` AND we are commanding OFF (all gates low), the mech
  thermostat must be closed — log it, beep the "M" warning, and keep
  the Pico's MOSFETs all off (let the mech own the cycle).
- If `V(T) ≈ 0 V` AND we are commanding non-zero RPM through any of our
  MOSFETs, that is expected — no warning.
- If `V(T) > 4.5 V` AND we are commanding ON, our MOSFET driver has
  failed (or wiring fault) — sound the **S** alarm.

### Setting the mechanical thermostat

Tune the mechanical thermostat to **a few degrees warmer than the Pico's
software setpoint**. That way:

- In normal operation, the Pico hits the setpoint first; the mechanical
  switch never closes (because the box never gets that warm).
- If the Pico dies, the box drifts warmer until the mechanical switch
  closes, then cooling resumes — at minimum speed via the parallel short.
- The Pico's "M" alarm beeps once an hour to remind you that something
  needs attention.

This is the cleanest possible failsafe on this hardware. It costs one
extra resistor divider + one Pico ADC input + a handful of LOC.

## Operating modes

The firmware exposes five mutually-exclusive operating modes. Exactly one
is active at any moment. The mode controller (`src/modes.c`) is the sole
source of truth for the target temperatures, the RPM ceiling, and the
fan policy — `main.c` is a thin coordinator above it.

### Precedence

Highest wins. `FAULT > DEFROST > ICE > NIGHT > DAY`.

- **FAULT** must always win — safety.
- **DEFROST** is an explicit user command; the user knows ice is melting.
- **ICE** is a long-running user latch; it beats automatic NIGHT.
- **NIGHT** is an automatic comfort mode; it beats default DAY.

### Per-mode parameters

| Mode | Regulates on | Target | Evap floor | Max RPM | Fan | Backlight |
|---|---|---|---|---|---|---|
| **DAY** | box-air (BOTTOM) | +3.0 °C | −25 °C | 3500 | gradient + passive defrost (evap > 0 °C) | dim green |
| **NIGHT** | box-air (BOTTOM) | +5.5 °C | −20 °C | **2000** (noise cap) | gradient + passive defrost | very dim blue |
| **ICE** | **evaporator** | −7.0 °C (band −6…−8) | −8.0 °C | 3500 | **gradient only** | cyan |
| **DEFROST** | n/a — compressor OFF | n/a | n/a | 0 | **forced ON** | amber |
| **FAULT** | n/a — compressor OFF | n/a | n/a | 0 | gradient only | red |

### Box freeze guard (applies always, even in ICE)

`box_ct ≤ 0 °C` forces compressor OFF. We never freeze the food
compartment, even when the user has explicitly asked us to keep ice
solid in the freezer compartment.

### Mode-by-mode rationale

- **DAY**: regulates on the box sensor. Evap floor of −25 °C is fine
  because a healthy plate-evaporator system can easily reach that and
  it gives the policy a wide working range.
- **NIGHT**: same box-regulation but warmer target (+5.5 °C) and **hard
  RPM cap at 2000**. The user explicitly wants quiet, so we trade a
  longer cycle for lower noise.
- **ICE**: regulates the *evaporator* into a −6 …−8 °C band. The box-air
  sensors are *only* used for the freeze guard. Fan policy is
  gradient-only — running the fan continuously would push warm box air
  over the evaporator and force the compressor to work harder. We let
  the air stratify naturally between cycles and only spin the fan up
  when the bottom↔top spread exceeds the gradient threshold.
- **DEFROST**: compressor off, fan forced on. Warm box air melts the
  ice on the evaporator. Auto-exits when `evap_ct ≥ +5 °C` or after
  `DEFROST_MAX_S` (45 minutes), whichever first. Cancellable by
  pressing the defrost button again. Refused outright while ICE mode
  is latched — the user has to release ICE first.
- **FAULT**: compressor off, gradient-only fan, red backlight, alarm
  beeps throttled to once per minute. Self-clears when the underlying
  fault condition is absent for `FAULT_CLEAR_S` seconds.

### Inputs that drive mode

- **DAY ↔ NIGHT** — automatic, light sensor + hysteresis + 4-sample
  ring buffer (`src/light.c`). Dusk doesn't flicker the LCD.
- **ICE** — latched by the ICE momentary push button. Press toggles.
- **DEFROST** — armed by the DEFROST momentary push button. Press again
  cancels.
- **FAULT** — driven by `failsafe_tick()` (driver fault) and the sensor
  read path (`box_ct == DS_TEMP_INVALID`). Self-clears.

### Hardware user controls

- **ICE button**  GPIO13, momentary SPST to GND, internal pull-up.
- **DEFROST button** GPIO12, same wiring.
- Both are debounced in firmware with a vertical-counter integrator
  (`src/buttons.c`).

### LCD (Waveshare LCD1602 RGB BLWBBA)

I2C0 on GP4 (SDA) / GP5 (SCL), 5 V on VCC. RGB backlight colour follows
mode. Layout:

```
 ┌────────────────┐
 │ DAY      3.0 C │   ← mode + box temp
 │ evap -22.4  2500│  ← evaporator temp + commanded RPM
 └────────────────┘
```

DEFROST mode replaces the second line with a countdown:
`DEFROST 12m34s`. FAULT mode prints `FAULT - check`.

The LCD is treated as a non-essential display. If `lcd_init()` fails
(unplugged, broken), every later call becomes a no-op and the fridge
keeps running.

## Capacity adaptation summary

| Mechanism | Owned by | Time-scale |
|---|---|---|
| **AEO ramp**: +9.4 RPM/min during a run | Firmware | seconds |
| **AEO start adapt**: −300 RPM per cycle | Firmware | per-cycle |
| **48-min stall → max speed** | Firmware | per-run |
| **Soft-start ramp**: 2000 → AEO target | Firmware | first 60 s of cycle |
| **Brownout lockout**: 5-min cooldown | Firmware + flash | per-event |
| **Mech thermostat parallel failsafe** | Hardware | always |
| **Persistent runtime + counters** | Flash | per-cycle |

## Power

The Pico powers itself off the boat 12V (same buck-converter pattern as
`gas-reminder`), but **continuously** here, not just when a solenoid is
live. Implications:

- Use a **higher-efficiency** buck (≥ 90 %) — this thing runs 24/7.
- Reverse-polarity protection is mandatory.
- The RP2040 watchdog (see "Hardware watchdog with reboot accounting"
  above) handles firmware hangs in software. A separate brown-out
  detector chip is **not** required because the brownout latch in
  `battery.c` plus the input-cap ride-through already cover voltage
  events. The MOSFET gate pulldowns are the last line of defence: a
  watchdog reset drops all GPIOs back to high-Z, and the pulldowns
  must then turn the compressor off.

## Project layout

```
thermodrive/
├── AGENTS.md              (this file)
├── README.md
├── context.md             (rolling conversation/state notes)
├── CMakeLists.txt         (Pattern B — local pico_sdk_import.cmake)
├── pico_sdk_import.cmake  (verbatim copy from SDK)
├── main.c                 (entry point, coordinator)
└── src/
    ├── pins.h             (single source of truth for GPIO assignments)
    ├── bd35f.c/.h         (4-level MOSFET driver: OFF/2000/2500/3000/3500)
    ├── aeo.c/.h           (Adaptive Energy Optimization algorithm)
    ├── (policy + AEO consolidated; no separate policy_fixed)
    ├── modes.c/.h         (DAY/NIGHT/ICE/DEFROST/FAULT controller)
    ├── ds18b20.c/.h       (DS18B20 multi-sensor driver, role-based)
    ├── ow_rom.h           (1-Wire ROM command constants)
    ├── onewire_library/   (verbatim copy of pico-examples PIO 1-Wire lib)
    ├── sensor_config.h    (DS18B20 ROM-code-to-role mapping)
    ├── battery.c/.h       (VSYS ADC + brownout detector + 5-min lockout)
    ├── failsafe.c/.h      (mech thermostat sense + safety supervisor)
    ├── light.c/.h         (LDR/phototransistor, hysteresis, ring buffer)
    ├── fan.c/.h           (PC fan on/off, mode-driven)
    ├── buttons.c/.h       (debounced ICE + DEFROST momentary buttons)
    ├── lcd.c/.h           (Waveshare LCD1602 RGB I2C driver)
    ├── buzzer.c/.h        (alarm piezo, morse codes)
    ├── persist.c/.h       (log-structured 4-sector flash store)
    └── scope_mode.c/.h    (diagnostic CSV-over-USB scope mode)
```

## Open questions

- Confirm BD35F T-input polarity and source impedance on the bench before
  finalising the schematic. The numbers above were inferred from the
  datasheet table; the real silicon may differ slightly.
- Does the BD35F latch a fault if it sees `T` floating during the Pico
  reset window? If so, the OFF state should be a permanent shorted MOSFET
  rather than "all gates low".
- Are the 220 Ω gate resistors necessary at our switching speeds? Probably
  not — only one transition per minute or so. Keep them for noise hygiene.
- Marine-grade enclosure (IP65+) and connectors — important for the boat
  environment but out of scope for the firmware.

## Build infra

Reuse the `gas-reminder` patterns exactly:

- **Pattern B** CMake setup (local `pico_sdk_import.cmake`, no manual
  toolchain lines).
- SDK libraries: `pico_stdlib`, `hardware_gpio` (already in stdlib),
  `hardware_adc` (for battery), and `pio` + `hardware_pio` for the
  1-Wire DS18B20 driver (PIO is the cleanest way to do 1-Wire timing on
  the RP2040).
- Same OpenCode skill/command layout — port `pico-gas-reminder-build`,
  drop the `pico-gas-reminder-firmware` skill and replace with a
  `thermodrive-control` skill once the state machine takes shape.
