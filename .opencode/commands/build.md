---
description: Configure and build the thermodrive firmware (AEO always)
agent: build
---

Build the thermodrive Pico firmware from `/home/kalle/pico/thermodrive`.

Run:

```bash
cmake -B build -S .
cmake --build build
```

Verify that `build/thermodrive.uf2`, `build/thermodrive.elf`, `build/thermodrive.bin`, and `build/thermodrive.hex` exist.

Report any compiler or CMake errors exactly, then suggest the smallest fix.
