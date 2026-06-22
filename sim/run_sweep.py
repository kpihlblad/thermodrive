"""
run_sweep.py — Parametric sweep: food load × insulation quality.
For each (food, UA) pair we run TWO variants:
  A) Mixed:    NORMAL (32 h, ~0.5 doors/h) → QUIET (16 h, max 2 doors)
  B) QUIET-only: QUIET for 48 h with normal door rate (~0.5 doors/h, no budget)
"""

import numpy as np
import pandas as pd
from run_simulation import run, compute_stats, plot_results, TARGET_RUN_MIN
import matplotlib.pyplot as plt
import itertools

FOOD_LOADS = [1.0, 10.0]               # near-empty / near-full
UA_VALUES  = [1.5, 2.0, 2.5, 3.0]      # good / good-medium / medium / mediocre

HOURS = 48
SCHEDULE_MIXED = [(0, "NORMAL"), (32 * 3600, "QUIET")]
SCHEDULE_QUIET = [(0, "QUIET")]
MODE_COLORS = {"NORMAL": "#2ecc71", "FREEZE": "#3498db",
               "QUIET": "#f39c12", "DEFROST": "#e74c3c"}

VARIANTS = [
    ("mixed",    SCHEDULE_MIXED, 2),           # max 2 door events in QUIET portion
    ("quietall", SCHEDULE_QUIET, 999999),      # no budget — normal door rate throughout
]

rows = []
seed = 42

for food, ua in itertools.product(FOOD_LOADS, UA_VALUES):
    for variant_name, schedule_template, door_budget in VARIANTS:
        print(f"\n=== food={food} kg  UA={ua} W/K  [{variant_name}] ===")
        df, rt, sched = run(
            hours=HOURS,
            food_mass=food,
            base_ua=ua,
            door_rate=0.5,
            quiet_door_budget=door_budget,
            mode_schedule=schedule_template,
            seed=seed,
        )
        seed += 1
        df.attrs["food_mass"] = food
        df.attrs["base_ua"] = ua
        stats = compute_stats(df, rt)

        # Max box temperature (for QUIET safety check)
        max_box = df["T_bottom"].max()

        row = {"food_kg": food, "ua_WperK": ua, "variant": variant_name,
               "T_box_max": max_box}
        row.update(stats)
        rows.append(row)

        run_mean = np.mean(rt['durations_min']) if rt['durations_min'] else 0
        title = (f"{food} kg  UA={ua} W/K  [{variant_name}]  —  "
                 f"{run_mean:.1f} min mean run, max box {max_box:.1f}°C")
        fig = plot_results(df, rt, HOURS, title,
                           schedule=sched, mode_colors=MODE_COLORS)
        fname = f"plots/sweep_f{food}_ua{ua}_{variant_name}.png"
        fig.savefig(fname, dpi=150)
        print(f"  → {fname}  ({len(rt['durations_min'])} runs, "
              f"mean {np.mean(rt['durations_min']):.1f} min, "
              f"median {np.median(rt['durations_min']):.1f} min, "
              f"duty {stats['duty_frac']*100:.0f}%, "
              f"max {max_box:.1f}°C)")
        plt.close(fig)

# === Summary table ===
summary = pd.DataFrame(rows)
print("\n\n" + "=" * 110)
print("SUMMARY — 48h sweep (food × UA × variant)")
print("=" * 110)
print(f"Target runtime: {TARGET_RUN_MIN} min")
print()

show = summary[["food_kg", "ua_WperK", "variant",
                "T_box_mean", "T_box_max", "T_evap_mean",
                "run_median", "run_mean",
                "rms_dev", "n_runs", "duty_frac", "fan_frac",
                "total_kwh", "n_door_events"]].copy()
show.columns = ["Food", "UA", "Mode", "T_box", "T_max", "T_evap",
                "Run_med", "Run_mean",
                "RMS_dev", "Runs", "Duty", "Fan",
                "kWh", "Doors"]
for c in ["T_box", "T_max", "T_evap"]:
    show[c] = show[c].map("{:.1f}°C".format)
for c in ["Run_med", "Run_mean", "RMS_dev"]:
    show[c] = show[c].map("{:.1f}m".format)
for c in ["Duty", "Fan"]:
    show[c] = (show[c] * 100).map("{:.0f}%".format)
show["kWh"] = show["kWh"].map("{:.2f}".format)

print(show.to_string(index=False, justify="right"))
print()

# Side-by-side compare per (food, UA)
print("\nMixed vs QUIET-only comparison:")
print(f"{'Food/UA':12} {'Mode':>9} {'Box':>6} {'Max':>6} {'Runs':>5} {'Med':>7} {'Duty':>5} {'kWh':>5}")
for food in FOOD_LOADS:
    for ua in UA_VALUES:
        sub = summary[(summary.food_kg == food) & (summary.ua_WperK == ua)]
        for _, r in sub.iterrows():
            print(f"{food}kg/UA{ua:<5} {r['variant']:>9} "
                  f"{r['T_box_mean']:>5.1f}°C {r['T_box_max']:>5.1f}°C "
                  f"{r['n_runs']:>5d} {r['run_median']:>5.1f}m "
                  f"{r['duty_frac']*100:>4.0f}% {r['total_kwh']:>4.2f}")
        print()
