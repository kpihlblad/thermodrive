---
description: Build the AEO (Adaptive Energy Optimization) variant
agent: build
---

Build the AEO speed-policy variant from `/home/kalle/pico/thermodrive`.

Run:

```bash
cmake -B build -S .
cmake --build build-aeo
```

Resulting UF2: `build-aeo/thermodrive.uf2`.
