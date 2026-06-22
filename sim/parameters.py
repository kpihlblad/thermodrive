"""
parameters.py — All tunable physical and control parameters for the 100 L marine fridge simulator.
"""

from dataclasses import dataclass
import numpy as np

@dataclass
class SimParams:
    # === Thermal model ===
    UA: float = 2.5              # W/K — overall heat leak, mediocre boat insulation
    C_box: float = 46860         # J/K — box (5 kJ) + 10 kg water equivalent food (41.86 kJ)
    C_box_base: float = 5000     # J/K — empty box (plastic liner + air)
    C_evap: float = 1500         # J/K — alum plate + refrigerant effective mass
    T_amb: float = 25.0          # °C — ambient temperature
    N_zones: int = 5             # number of vertical air zones

    # === Evaporator heat transfer ===
    h_natural: float = 4.0       # W/m²K — natural convection
    fan_boost: float = 8.0       # W/m²K — fan-on extra convection (low-CFM fridge fan)
    A_evap: float = 0.45         # m² — effective evaporator area

    # === Frost / defrost ===
    frost_rate: float = 0.8      # g/h when T_evap < 0 and compressor running
    frost_melt_rate: float = 4.5 # g/h when fan on + compressor off (fan-only defrost)
    defrost_exit_temp: float = 5.0   # °C — T_evap must stay above this
    defrost_min_time_s: int = 300    # 5 minutes minimum defrost

    # === Compressor (BD35F 101Z0204) ===
    superheat: float = 5.0       # K — Te = T_evap - superheat
    Tc_rated: float = 55.0       # °C — datasheet rating condensing temp
    Tc_rise: float = 12.0        # K — Tc ≈ T_amb + Tc_rise (fan-cooled condenser)

    # === Auxiliary power (always on / fan) ===
    P_idle: float = 0.5          # W — Pico + sensors continuous draw
    P_fan: float = 2.0           # W — fan power when running

    # === Inter-zone mixing (replaces old strat_k / mix_rate) ===
    # Conductance (W/K) between adjacent vertical zones.
    # Natural = weak convection through free air; Boost = fan overrides it.
    k_exchange_natural: float = 20.0   # W/K — natural inter-zone mixing
    k_exchange_boost: float = 500.0    # W/K — fan-forced inter-zone mixing

    # === Sensor noise (std dev) ===
    noise_evap: float = 0.15
    noise_box: float = 0.15

    # === Simulation ===
    dt: float = 2.0              # seconds per step (Euler)
    rpm_levels: tuple = (2000, 2500, 3000, 3500)  # resistor-grid discrete speeds

params = SimParams()


# === BD35F performance tables (from datasheet 101Z0204) ===
# Te grid (°C), RPM grid
TE_GRID = np.array([-29, -25, -20, -15, -10, -5, 0, 5, 10, 15])
RPM_GRID = np.array([2000, 2500, 3000, 3500])

# Cooling capacity Q (W) — shape (len(TE), len(RPM))
Q_COOLING = np.array([
    [17.7, 21.3, 24.5, 28.5],   # -29
    [23.8, 29.9, 32.9, 35.9],   # -25
    [32.9, 41.9, 46.1, 50.3],   # -20
    [43.7, 55.4, 62.5, 69.8],   # -15
    [56.5, 71.1, 82.2, 93.9],   # -10
    [71.8, 89.8, 106 , 122 ],   # -5
    [89.8, 112 , 133 , 147 ],   # 0
    [111 , 139 , 152 , 147 ],   # 5   (approx)
    [136 , 152 , 147 , 147 ],   # 10
    [136 , 152 , 147 , 147 ],   # 15 (extrapolated flat)
])

# Power input (W) — same shape
POWER_INPUT = np.array([
    [19.0, 23.9, 30.4, 36.0],
    [22.9, 29.7, 34.6, 41.3],
    [27.7, 36.3, 41.2, 48.9],
    [32.2, 42.4, 48.7, 57.3],
    [36.7, 48.1, 56.5, 66.2],
    [41.3, 53.8, 64.5, 75.4],
    [46.2, 59.7, 72.0, 82.2],
    [51.6, 66.1, 72.0, 82.2],
    [57.8, 69.1, 72.0, 82.2],
    [57.8, 69.1, 72.0, 82.2],   # 15
])
