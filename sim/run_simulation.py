"""
run_simulation.py — Closed-loop AEO simulation with configurable load, UA, door rate.
"""

import numpy as np
import pandas as pd
import matplotlib.pyplot as plt
from fridge_simulator import FridgeSimulator
from controller import FridgeController
from parameters import params

TARGET_RUN_MIN = 30.0


def run(hours=48, food_mass=10.0, base_ua=2.5, door_rate=0.5,
        quiet_door_budget=2, mode_schedule=None, seed=42):
    np.random.seed(seed)
    sim = FridgeSimulator()
    ctrl = FridgeController()

    # Configure simulator
    C_WATER = 4186  # J/kgK
    C_FOOD = food_mass * C_WATER
    C_BOX = params.C_box_base + C_FOOD  # 5 kJ empty box + food mass
    sim.C_zone = C_BOX / params.N_zones
    sim.set_base_ua(base_ua)

    sim.reset(26.0)

    N = params.N_zones
    data = []
    t_end = hours * 3600
    t = 0.0

    default_schedule = [(0, "NORMAL"), (int(hours * 0.67) * 3600, "QUIET")]
    schedule = mode_schedule or default_schedule
    mode_idx = 0
    modes_set = set()  # track which mode indices have been processed

    action = {"compressor_rpm": 0, "fan_on": True,
              "defrost_mode": False, "mode": "NORMAL"}
    obs = sim.step(action)
    data.append({
        "time_s": t, "time_h": t / 3600.0,
        "T_top": obs["T_top"], "T_bottom": obs["T_bottom"],
        "T_evap": obs["T_evap"],
        "rpm": obs["rpm_actual"], "power_W": obs["power_W"],
        "mode": ctrl.state, "aeo_state": "",
        "frost_g": obs["frost_g"], "ua_WperK": obs["ua_WperK"],
        "door_event": obs["door_event"], "fan": action["fan_on"],
        "warm_pool_C": obs["warm_pool_C"], "warm_pool_T": obs["warm_pool_T"],
    })
    t += params.dt

    run_tracker = {"start": None, "durations_min": [], "start_times_h": [],
                   "start_modes": []}

    while t < t_end:
        if mode_idx < len(schedule) and t >= schedule[mode_idx][0] and mode_idx not in modes_set:
            new_mode = schedule[mode_idx][1]
            ctrl.set_mode(new_mode)
            modes_set.add(mode_idx)
            if new_mode == "NORMAL":
                sim.set_door_rate(door_rate)
                sim.set_door_budget(999999)
            elif new_mode == "QUIET":
                sim.set_door_rate(door_rate)  # same timing, just capped
                sim.set_door_budget(quiet_door_budget)
            mode_idx += 1

        action = ctrl.step(obs, dt=params.dt)
        obs = sim.step(action)

        if action["compressor_rpm"] > 0 and run_tracker["start"] is None:
            run_tracker["start"] = t
            run_tracker["start_modes"].append(ctrl.state)
        elif action["compressor_rpm"] == 0 and run_tracker["start"] is not None:
            dur = (t - run_tracker["start"]) / 60.0
            run_tracker["durations_min"].append(dur)
            run_tracker["start_times_h"].append(run_tracker["start"] / 3600.0)
            run_tracker["start"] = None

        row = {
            "time_s": t, "time_h": t / 3600.0,
            "T_top": obs["T_top"], "T_bottom": obs["T_bottom"],
            "T_evap": obs["T_evap"],
            "rpm": obs["rpm_actual"], "power_W": obs["power_W"],
            "mode": ctrl.state, "aeo_state": action.get("aeo_state", ""),
            "frost_g": obs["frost_g"], "ua_WperK": obs["ua_WperK"],
            "door_event": obs["door_event"], "fan": action["fan_on"],
            "warm_pool_C": obs["warm_pool_C"], "warm_pool_T": obs["warm_pool_T"],
        }
        for i in range(N):
            row[f"T_zone{i}"] = sim.T_zones[i]
        data.append(row)
        t += params.dt

    df = pd.DataFrame(data)
    return df, run_tracker, schedule


def compute_stats(df, run_tracker):
    runs = run_tracker["durations_min"]
    off_states = df[df.rpm == 0]
    on_states = df[df.rpm > 0]

    stats = {
        "T_box_mean": df["T_bottom"].mean(),
        "T_evap_mean": df["T_evap"].mean(),
        "duty_frac": len(on_states) / max(len(df), 1),
        "fan_frac": df["fan"].mean(),
        "n_runs": len(runs),
        "run_mean": np.mean(runs) if runs else 0,
        "run_median": np.median(runs) if runs else 0,
        "run_max": max(runs) if runs else 0,
        "run_std": np.std(runs) if runs else 0,
        "rms_dev": np.sqrt(np.mean((np.array(runs) - TARGET_RUN_MIN)**2)) if runs else 0,
        "n_door_events": int(df["door_event"].sum()),
        "total_kwh": df["power_W"].sum() * params.dt / 3600 / 1000,
        "ua_range": (df["ua_WperK"].min(), df["ua_WperK"].max()),
    }
    return stats


def plot_results(df, run_tracker, hours, title="",
                 schedule=None, mode_colors=None):
    if schedule is None:
        schedule = [(0, "NORMAL"), (int(hours * 0.67) * 3600, "QUIET")]
    if mode_colors is None:
        mode_colors = {"NORMAL": "#2ecc71", "FREEZE": "#3498db",
                       "QUIET": "#f39c12", "DEFROST": "#e74c3c"}

    def shade_modes(ax):
        for i in range(len(schedule) - 1):
            t0 = schedule[i][0] / 3600
            t1 = schedule[i+1][0] / 3600
            m = schedule[i][1]
            ax.axvspan(t0, t1, alpha=0.06, color=mode_colors.get(m, "gray"))

    p = df.iloc[::max(1, len(df) // 1500)].copy()

    # Hourly energy
    df["hour"] = df.time_h.astype(int)
    wh_hour = df.groupby("hour")["power_W"].sum() * params.dt / 3600.0  # Wh

    fig, (ax_temp, ax_grad, ax_rpm, ax_energy, ax_dev) = plt.subplots(
        5, 1, figsize=(14, 14), sharex=True
    )

    ax_temp.plot(p.time_h, p.T_top, lw=0.6, label="Top")
    ax_temp.plot(p.time_h, p.T_bottom, lw=0.6, label="Bottom")
    ax_temp.plot(p.time_h, p.T_evap, lw=0.6, alpha=0.7, label="Evaporator")
    # Warm pool temperature trace (only when active)
    if "warm_pool_T" in p.columns:
        active = p.warm_pool_C > 100
        if active.any():
            ax_temp.plot(p.time_h.where(active), p.warm_pool_T.where(active),
                         lw=0.6, color="tab:orange", alpha=0.7, label="Warm item")
    ax_temp.axhline(3.0, color="tab:green", ls="--", lw=0.7, label="Target +3°C")
    ax_temp.axhline(0, color="tab:red", ls="-", lw=0.8, label="Min 0°C")
    ax_temp.axhline(8, color="tab:red", ls="-", lw=0.8, label="Max 8°C")
    # Warm-item event markers (where warm_pool_C jumps up)
    if "warm_pool_C" in df.columns:
        warm_events = df[df["warm_pool_C"] > df["warm_pool_C"].shift(1).fillna(0)]
        if len(warm_events) > 0:
            ax_temp.scatter(warm_events.time_h, [20] * len(warm_events),
                            marker="v", color="tab:orange", s=30, zorder=5,
                            label="Warm item added")
    ax_temp.set_ylabel("Temperature (°C)")
    ax_temp.legend(ncol=6, fontsize=7)
    ax_temp.set_title(title or f"AEO  —  {hours}h")
    shade_modes(ax_temp)

    ax_grad.plot(p.time_h, (p.T_top - p.T_bottom).abs(), lw=0.5, color="tab:purple", label="|Top−Bottom|")
    ax_grad.axhline(1.0, color="tab:red", ls="--", lw=0.5, label="Fan threshold")
    doors = df[df.door_event > 0]
    if len(doors) > 0:
        ax_grad.vlines(doors.time_h, 0, 2, color="tab:orange", lw=1.0, alpha=0.5, label="Door open")
    ax_grad.fill_between(p.time_h, 0, 0.3, where=p.fan > 0, step="post",
                         color="tab:cyan", alpha=0.3, label="Fan ON")
    ax_grad.set_ylabel("Gradient (°C)")
    ax_grad.set_ylim(0, 2.5)
    ax_grad.legend(fontsize=7, ncol=4)

    ax_rpm.step(p.time_h, p.rpm, where="post", lw=0.8, color="tab:blue")
    ax_rpm.set_ylabel("RPM")
    ax_rpm.set_ylim(0, 3800)
    shade_modes(ax_rpm)
    for i in range(len(schedule) - 1):
        t0 = schedule[i][0] / 3600.0
        t1 = schedule[i+1][0] / 3600.0
        ax_rpm.text((t0 + t1) / 2, 3600, schedule[i][1],
                    fontsize=7, ha="center", va="top", style="italic",
                    color=mode_colors.get(schedule[i][1], "gray"))
    if len(doors) > 0:
        ax_rpm.vlines(doors.time_h, 0, 3800, color="tab:orange", lw=0.4, alpha=0.25)

    # -- Energy panel --
    ax_energy.bar(wh_hour.index, wh_hour.values, width=0.8, color="tab:orange", alpha=0.7)
    ax_energy.axhline(wh_hour.mean(), color="tab:red", ls="--", lw=0.6,
                      label=f'Mean {wh_hour.mean():.1f} Wh/h')
    ax_energy.set_ylabel("Energy (Wh/h)")
    ax_energy.legend(fontsize=7)
    ax_energy.set_ylim(0, None)
    shade_modes(ax_energy)

    # -- Deviation panel --
    runs = run_tracker["durations_min"]
    runs_t = run_tracker["start_times_h"]
    dev_times, dev_values = [], []
    for i, (st, dur) in enumerate(zip(runs_t, runs)):
        end_t = runs_t[i+1] if i+1 < len(runs_t) else hours
        dev = dur - TARGET_RUN_MIN
        dev_times.extend([st, end_t])
        dev_values.extend([dev, dev])

    if len(dev_times):
        ax_dev.axhline(0, color="black", lw=0.6)
        ax_dev.fill_between([0, hours], -60, 0, alpha=0.05, color="tab:green")
        ax_dev.fill_between([0, hours], 0, 120, alpha=0.05, color="tab:red")
        ax_dev.plot(dev_times, dev_values, drawstyle="steps-post", lw=1.0, color="tab:blue")
        ax_dev.axhline(5, color="gray", ls=":", lw=0.4)
        ax_dev.axhline(-5, color="gray", ls=":", lw=0.4)
    ax_dev.set_ylabel(f"Run dev from {TARGET_RUN_MIN}m (min)")
    ax_dev.set_xlabel("Time (h)")

    plt.tight_layout()
    return fig


def main():
    MC = {"NORMAL": "#2ecc71", "FREEZE": "#3498db",
          "QUIET": "#f39c12", "DEFROST": "#e74c3c"}
    df, rt, sched = run(food_mass=10.0, base_ua=2.5, door_rate=0.5)
    stats = compute_stats(df, rt)
    for k, v in stats.items():
        print(f"  {k}: {v}")
    fig = plot_results(df, rt, 48, "Test: 10 kg / UA 2.5 / 0.5 doors·h⁻¹",
                       schedule=sched, mode_colors=MC)
    fig.savefig("plots/simulation_results.png", dpi=150)
    print("plot → plots/simulation_results.png")


if __name__ == "__main__":
    main()
