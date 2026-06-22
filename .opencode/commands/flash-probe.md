---
description: Flash thermodrive with the connected debug probe
agent: build
---

Flash the thermodrive firmware using the connected picoprobe via SWD.

First ensure `build/thermodrive.elf` (or the variant you want) exists.
If it does not, run the appropriate build command first.

Then run from `/home/kalle/pico/thermodrive`:

```bash
openocd -f openocd.cfg -c "program build/thermodrive.elf verify reset exit"
```

To flash a variant (e.g. DISCOVER), change the .elf path:

```bash
openocd -f openocd.cfg -c "program build-disc/thermodrive.elf verify reset exit"
```

Report the OpenOCD result and whether verification succeeded.
