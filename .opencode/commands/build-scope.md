---
description: Build the SCOPE diagnostic mode (ADC streaming)
agent: build
---

Build the SCOPE variant from `/home/kalle/pico/thermodrive`.

This mode cycles the compressor through OFF → 2000 → 2500 → 3000 → 3500 → OFF
(15 s per step) while streaming T-line voltage and Vbat ADC readings as CSV
over USB at ~1 kHz.

Run:

```bash
cmake -B build-scope -S . -DTHERMODRIVE_MODE=2
cmake --build build-scope
```

Resulting UF2: `build-scope/thermodrive.uf2`.

Capture with:

```bash
minicom -C scope.csv -D /dev/ttyACM0 -b 115200
```
