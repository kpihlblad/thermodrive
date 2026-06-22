---
description: Validate all four thermodrive firmware variants build cleanly
agent: build
---

Validate all supported firmware variants from `/home/kalle/pico/thermodrive`.

Default (AEO always):

```bash
cmake -B build -S . && cmake --build build
```

DISCOVER mode:

```bash
cmake -B build-disc -S . -DTHERMODRIVE_MODE=1 && cmake --build build-disc
```

SCOPE mode:

```bash
cmake -B build-scope -S . -DTHERMODRIVE_MODE=2 && cmake --build build-scope
```

For each build, verify that `.uf2`, `.elf`, `.bin`, and `.hex` artifacts exist.
Report any compiler errors or warnings.
