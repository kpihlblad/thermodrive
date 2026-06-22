---
name: thermodrive-hardware
description: Review or update the thermodrive boat 12V power, BD35F MOSFET driver, DS18B20 wiring, mechanical thermostat failsafe, and piezo driver.
compatibility: opencode
---

## Purpose

Use this skill when the task involves hardware wiring, safety, 12V boat supply, BD35F T-C interface, MOSFET selection, or mechanical thermostat backup.

## Power System

- Pico powered continuously from boat 12V via automotive-rated buck converter (e.g. EKM006) feeding VSYS.
- Use 470 µF low-ESR + 100 nF on buck output for compressor-inrush ride-through.
- Reverse-polarity protection on the 12V input (series diode or P-channel MOSFET).
- Common ground: buck GND, Pico GND, BD35F C terminal, MOSFET sources, ADC divider returns, piezo NPN emitter.

## BD35F Speed Driver

- **Topology**: low-side N-channel MOSFETs switch speed-setting resistors between BD35F T and C terminals.
- **MOSFET picks**: AO3400A (SOT-23, Electrokit 41018597) for final build, BS170 (TO-92, Electrokit 40320170) for breadboard prototype.
- **Gate drive**: 220 Ω series resistor from Pico GPIO → gate. 10 kΩ pulldown gate → GND (safe default if GPIO floats).
- **One-hot invariant**: only one MOSFET on at a time (or none for OFF). Firmware always drops all gates before raising one.

### Speed Table (E24 resistor values)

| MOSFET | R(T-C) | RPM | GPIO |
|---|---|---|---|
| Q_LOW | 0 Ω (short) | 2000 | GPIO2 |
| Q_A   | 270 Ω       | 2500 | GPIO3 |
| Q_B   | 680 Ω       | 3000 | GPIO4 |
| Q_C   | 1.5 kΩ      | 3500 | GPIO5 |

### BD35F T-Line Model (inferred from datasheet)

- Internal source: ~5.5 V through ~1.1 kΩ impedance.
- T-C resistance sets the current (5-2 mA), which selects speed.
- Low R = low speed = energy efficient.
- No external power required for T input.

## Mechanical Thermostat Failsafe

- **Wiring**: bimetallic thermostat wired in parallel across T-C.
- **Behavior**: closes when warm, shorts T-C → 2000 RPM minimum.
- **Safety**: if Pico dies/crashes/browns-out, mech still cools the box at slowest speed.
- **Tune**: set mechanical thermostat ~2°C warmer than Pico's software setpoint.
- **Sensing**: T-line voltage via 47k/47k divider to ADC0 (GPIO26). 2.75 V max at ADC.
  - Optional: add 5.6k series + 3V3 zener + 100n cap for transient clamping (same pattern as VBAT sense).

### T-Line Voltage Table (at ADC pin after /2 divider)

| R(T-C) | V(T) approx | Meaning |
|---|---|---|
| open | 2.75 V | No one calling (OFF) |
| 1.5 kΩ | 1.60 V | 3500 RPM commanded |
| 680 Ω | 1.06 V | 3000 RPM commanded |
| 270 Ω | 0.55 V | 2500 RPM commanded |
| 0 Ω | 0.00 V | Mech or Q_L active |

## Sensors (DS18B20)

- **Bus**: 1-Wire on GPIO16, 4.7 kΩ pull-up to 3.3 V.
- **Power**: 3-wire mode (VDD from 3.3 V) recommended for long cable runs.
- **Evaporator sensor**: thermal epoxy + electrical isolation (evaporator may be grounded to boat negative).
- **Cable**: keep DQ < 3 m; below that use 2.2 kΩ pull-up and shielded twisted pair.
- **Discovery**: connect one sensor at a time, build DISCOVER variant, capture ROM code from USB serial.

## Piezo Buzzer

- Same circuit as gas-reminder: NPN low-side switch (BC547B or similar).
- Pin: GPIO15 via 1k base resistor. 10k pulldown on base.
- Active self-oscillating buzzer assumed (no PWM needed for pitch).

## Pin Assignments (pins.h)

| Function | GPIO | Notes |
|---|---|---|
| Q_LOW (2000 RPM) | 2 | N-ch MOSFET gate |
| Q_A (2500 RPM) | 3 | N-ch MOSFET gate |
| Q_B (3000 RPM) | 4 | N-ch MOSFET gate |
| Q_C (3500 RPM) | 5 | N-ch MOSFET gate |
| 1-Wire data | 16 | 4.7k pull-up to 3.3V |
| T-line sense | 26 | ADC0, 47k/47k divider |
| Vbat sense | 27 | ADC1, 10:1 divider + 5.6k series + 3V3 zener + 100n |
| Buzzer | 15 | NPN base via 1k |
| LED | 25 | Onboard Pico LED |

## ADC Input Protection

Every ADC input connected to the boat's electrical system MUST have transient clamping:

```
  Vbat ── 100k ──┬── 10k ── GND
                 │
                 ├── 5.6k ──┬── ADC pin (GPIO27)
                 │          │
               3V3 zener ── 100n ── GND
```

The 5.6 kΩ resistor limits zener current during load-dump transients; the 3.3 V zener (BZX55C3V3 DO-35, Electrokit **40310015**) clamps below 3.6 V abs max; the 100 nF cap provides anti-aliasing. Apply this same pattern to any analog input that originates from the 12V bus (T-line sense on GPIO26, light sensor on GPIO28 if it references the 12V rail).

## Safety Guidance

- No direct 12V connection to any RP2040 GPIO — always through a divider + clamp.
- Prefer a fused 12V feed with transient protection.
- 10 kΩ pulldowns on all MOSFET gates are the last line of defence: a Pico crash drops all GPIOs to high-Z, pulldowns turn compressor OFF.
- 5-minute brownout lockout prevents BMS thrashing from solar-charger-masked low-voltage events.
- 4 s hardware watchdog + persisted reboot counter ensures reboot loops are audible and auditable.
