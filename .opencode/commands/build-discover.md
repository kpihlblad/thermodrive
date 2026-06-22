---
description: Build the DISCOVER mode for DS18B20 ROM enumeration
agent: build
---

Build the DISCOVER variant from `/home/kalle/pico/thermodrive`.

This mode enumerates all 1-Wire devices and prints their 64-bit ROM codes
over USB serial, so you can identify each sensor before hard-coding it.

Run:

```bash
cmake -B build-disc -S . -DTHERMODRIVE_MODE=1
cmake --build build-disc
```

Resulting UF2: `build-disc/thermodrive.uf2`.

After discovery, edit `src/sensor_config.h` with the uint64_t ROM codes.
