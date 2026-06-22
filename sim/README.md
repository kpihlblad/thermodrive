# thermodrive — Python Fridge Simulator (100 L marine)

This subfolder contains a complete, self-contained thermal simulator + controller for developing and validating the Pico firmware **before** flashing hardware.

## Quick start

```bash
cd sim
python run_simulation.py          # 48 h closed-loop run + CSV + matplotlib plot
Rscript plot_results_ggplot.R     # nice ggplot2 multi-panel figure
```

## What you get

- Real Secop BD35F (101Z0204) performance tables (cooling capacity + power at 2000/2500/3000/3500 RPM)
- Resistor-grid RPM output (exactly what your older non-AEO electronic unit expects)
- 4 operating modes: NORMAL, FREEZE, QUIET, DEFROST (fan-only defrost supported)
- Stratification (top/bottom sensors) + fan mixing
- Sensor noise
- Clean separation between plant (`FridgeSimulator`) and controller (`FridgeController`)

## Files

| File | Purpose |
|------|---------|
| `parameters.py` | All tunable constants (UA, C_box, frost rates, noise, …) |
| `fridge_simulator.py` | Plant model with BD35F interpolation |
| `controller.py` | State machine returning discrete RPM levels |
| `run_simulation.py` | 48-hour demo + CSV export |
| `plot_results_ggplot.R` | ggplot2 publication-quality plots |
| `data/simulation_data.csv` | Fresh simulation output |
| `plots/` | Both matplotlib and ggplot2 figures |

## Next steps

1. Tune `parameters.py` (especially `UA`, `C_box`, `fan_boost`) until pull-down and cycling match your real Isotherm.
2. Improve mode switching logic in `controller.py`.
3. When happy, port only the controller logic to Pico C (the plant stays in Python for testing).

The simulator is ready for rapid controller development.
