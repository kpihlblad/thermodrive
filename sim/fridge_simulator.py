"""
fridge_simulator.py — 100 L marine fridge plant model with multi-zone air.
"""

import numpy as np
from scipy.interpolate import RegularGridInterpolator
from parameters import params, TE_GRID, RPM_GRID, Q_COOLING, POWER_INPUT


class FridgeSimulator:
    def __init__(self):
        N = params.N_zones
        self.T_zones = np.full(N, 25.0, dtype=np.float64)
        self.T_evap = 20.0
        self.frost_g = 0.0
        self.t = 0.0
        self.C_zone = params.C_box / N

        self.q_interp = RegularGridInterpolator(
            (TE_GRID, RPM_GRID), Q_COOLING,
            bounds_error=False, fill_value=0.0
        )
        self.p_interp = RegularGridInterpolator(
            (TE_GRID, RPM_GRID), POWER_INPUT,
            bounds_error=False, fill_value=0.0
        )
        self.q_max_per_rpm = {int(r): float(Q_COOLING[:, i].max())
                              for i, r in enumerate(RPM_GRID)}

        self.door_rate_h = 0.5  # events per hour
        self.door_budget = 999999  # max door events (per mode period)
        self.door_count = 0
        self.base_ua = params.UA

        # Warm thermal pool: persistent warm load from added items (beer, food)
        self.warm_pool_C = 0.0   # J/K — thermal capacity of warm pool
        self.warm_pool_T = 20.0  # °C — temperature of warm pool

        # Door pulse spread (smooth out the heat injection over realistic seconds)
        self._door_pulse_W = 0.0       # power injected per step (W)
        self._door_pulse_t_left = 0.0  # seconds remaining of pulse

    def reset(self, T_init=25.0):
        self.T_zones[:] = T_init
        self.T_evap = T_init - 3.0
        self.frost_g = 0.0
        self.t = 0.0
        self.warm_pool_C = 0.0
        self.warm_pool_T = 20.0
        self._door_pulse_W = 0.0
        self._door_pulse_t_left = 0.0
        for attr in ['_next_door_t']:
            if hasattr(self, attr):
                delattr(self, attr)

    def set_door_rate(self, events_per_hour):
        self.door_rate_h = events_per_hour

    def set_door_budget(self, budget):
        self.door_budget = budget
        self.door_count = 0

    def set_base_ua(self, ua):
        self.base_ua = ua
        self._ua_current = ua

    def _get_q_p(self, rpm):
        if rpm <= 0:
            return 0.0, 0.0
        Te = float(np.clip(self.T_evap - params.superheat, -29.0, 15.0))
        rpm_c = int(np.clip(rpm, RPM_GRID[0], RPM_GRID[-1]))
        Q_table = float(self.q_interp([[Te, float(rpm_c)]]))
        Q_table = min(Q_table, self.q_max_per_rpm[rpm_c])
        P = float(self.p_interp([[Te, rpm_c]]))

        Tc_act = params.T_amb + params.Tc_rise
        f = (params.Tc_rated - Te) / (Tc_act - Te) if Tc_act != Te else 1.0
        f = max(0.5, min(1.15, f))   # soft cap — datasheet already optimistic
        Q = min(Q_table * f, self.q_max_per_rpm[rpm_c])

        return Q, P

    def _add_warm_pool(self, mass_kg, T_init):
        new_C = mass_kg * 4186  # water-equivalent
        if self.warm_pool_C > 0:
            self.warm_pool_T = (self.warm_pool_C * self.warm_pool_T
                                + new_C * T_init) / (self.warm_pool_C + new_C)
        else:
            self.warm_pool_T = T_init
        self.warm_pool_C += new_C

    def _equilibrate_warm_pool(self, dt, fan_on):
        """Heat exchange between warm pool and bottom zone. Returns W into zone[0]."""
        if self.warm_pool_C <= 0:
            return 0.0
        k_eq = 2.0 + (3.0 if fan_on else 0.0)  # W/K
        dT = self.warm_pool_T - self.T_zones[0]
        Q = k_eq * dT  # W from pool → zone[0]
        # Cool the pool
        self.warm_pool_T -= (Q / self.warm_pool_C) * dt
        return Q

    def _queue_door_pulse(self, Q_pulse, duration_s):
        """Spread a heat pulse over `duration_s` seconds for realism.
        Real door openings exchange air over 5–15 seconds, not instantly."""
        self._door_pulse_W = Q_pulse / duration_s   # W to inject per step
        self._door_pulse_t_left = duration_s

    def _apply_disturbances(self, dt):
        if self.door_rate_h <= 0:
            return False
        if not hasattr(self, "_next_door_t"):
            mean_s = 3600.0 / self.door_rate_h
            self._next_door_t = np.random.uniform(mean_s * 0.5, mean_s * 2)
        if self.t < self._next_door_t:
            return False
        if self.door_count >= self.door_budget:
            return False

        # Pick event type. Q_pulse magnitudes calibrated so that a typical
        # 100 L fridge with 10 kg food sees ~0.3–1°C air-temperature dip per
        # event, matching real-world experience.
        r = np.random.random()
        if r < 0.60:
            # Quick grab (5 s door open): ~3–10 kJ air exchange
            Q_pulse = np.random.uniform(3000, 10000)
            self._queue_door_pulse(Q_pulse, 5.0)
        elif r < 0.90:
            # Loading groceries (15 s door open): ~10–25 kJ exchange
            Q_pulse = np.random.uniform(10000, 25000)
            self._queue_door_pulse(Q_pulse, 15.0)
        else:
            # Warm item added (beer, soda, fresh food) + door open ~10 s
            mass_kg = np.random.uniform(0.5, 2.0)
            T_init = np.random.uniform(18.0, 22.0)
            self._add_warm_pool(mass_kg, T_init)
            Q_pulse = np.random.uniform(3000, 8000)
            self._queue_door_pulse(Q_pulse, 10.0)

        self.door_count += 1
        mean_s = 3600.0 / self.door_rate_h
        self._next_door_t = self.t + np.random.uniform(mean_s * 0.5, mean_s * 2)
        return True

    def step(self, action, dt=None):
        if dt is None:
            dt = params.dt
        door_event = self._apply_disturbances(dt)

        rpm = action.get("compressor_rpm", 0)
        fan_on = action.get("fan_on", True)

        N = params.N_zones
        T = self.T_zones
        k_ex = params.k_exchange_boost if fan_on else params.k_exchange_natural

        Q_leak = (self.base_ua / N) * (params.T_amb - T)

        # Spread-out door pulse (W per zone)
        Q_door_per_zone = 0.0
        if self._door_pulse_t_left > 0:
            Q_door_per_zone = self._door_pulse_W / N
            self._door_pulse_t_left -= dt
            if self._door_pulse_t_left <= 0:
                self._door_pulse_W = 0.0
                self._door_pulse_t_left = 0.0
        Q_leak += Q_door_per_zone  # additive: door heat distributed like leak

        h = params.h_natural + (params.fan_boost if fan_on else 0.0)
        Q_to_evap = h * params.A_evap * (T[0] - self.T_evap)

        # Warm pool heat injection into zone[0]
        Q_warm = self._equilibrate_warm_pool(dt, fan_on)

        Q_evap, P_comp = self._get_q_p(rpm)

        if rpm > 0 and self.T_evap < 0:
            self.frost_g += params.frost_rate * (dt / 3600.0)
        elif rpm == 0 and fan_on and self.T_evap > 0 and self.frost_g > 0:
            melt = params.frost_melt_rate * (dt / 3600.0)
            self.frost_g = max(0.0, self.frost_g - melt)
            Q_to_evap *= 1.15

        dT_exchange = np.zeros(N)
        if N >= 2:
            dT_exchange[0] = k_ex * (T[1] - T[0])
            dT_exchange[-1] = k_ex * (T[-2] - T[-1])
            for i in range(1, N - 1):
                dT_exchange[i] = k_ex * (T[i-1] + T[i+1] - 2*T[i])
        dT_exchange /= self.C_zone

        self.T_evap += ((Q_to_evap - Q_evap) / params.C_evap) * dt

        Q_evap_arr = np.zeros(N)
        Q_evap_arr[0] = Q_to_evap
        Q_warm_arr = np.zeros(N)
        Q_warm_arr[0] = Q_warm  # warm items dump heat into bottom zone
        self.T_zones += ((Q_leak - Q_evap_arr + Q_warm_arr) / self.C_zone + dT_exchange) * dt

        P_total = P_comp + params.P_idle + (params.P_fan if fan_on else 0.0)

        obs = {
            "T_evap": self.T_evap + np.random.normal(0, params.noise_evap),
            "T_top": float(T[-1] + np.random.normal(0, params.noise_box)),
            "T_bottom": float(T[0] + np.random.normal(0, params.noise_box)),
            "power_W": P_total,
            "power_compressor_W": P_comp,
            "rpm_actual": rpm,
            "frost_g": self.frost_g,
            "ua_WperK": self.base_ua,
            "door_event": door_event,
            "warm_pool_C": self.warm_pool_C,
            "warm_pool_T": self.warm_pool_T,
        }

        self.t += dt
        return obs
