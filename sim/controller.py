"""
controller.py — AEO (calm variant) + mode state machine.

NORMAL/AEO mode — tuned for low noise and long runs:
  - Cold start: ideal = 2250 RPM (quantises to 2500, not 3500)
  - Warm start: ideal = cut_out_speed − 500 RPM, floor 2000
  - Ramp: error-based — only escalate if T_box is not dropping over the last
    3 minutes. When ramping, +5 RPM/min. When dropping, hold.
  - Default deadband target: cut-out 1.5°C, cut-in 4.5°C (3°C band).
  - Adaptive: if median recent run < 15 min, step deadband toward 1.0/5.0.
    If median recent run > 35 min, step back toward 2.0/4.0 (less swing).
  - Normal cap: 3000 RPM.
  - 3500 RPM ONLY triggered by high-temperature warning (T_box > 5.5°C
    sustained for 120 s while running). Latches until T_box < 5.0°C.
  - Soft-start: 2000 (30 s) → 2500 (60 s) → 3000 (60 s) → target

FREEZE and QUIET use hysteresis; DEFROST forces fan + compressor off.
Freeze guard (T_box ≤ 0.5 or T_evap ≤ −28) overrides everything.
"""

import numpy as np
from parameters import params


class FridgeController:
    def __init__(self):
        self.state = "NORMAL"
        self.defrost_timer = 0.0
        self.last_rpm = 0
        self._fan_on = False
        self._comp_on = False

        # AEO persistent state (calm tuning)
        self._aeo_state = "COLD_START"     # COLD_START / WARM_START / RUNNING / OFF
        self._aeo_ideal_rpm = 2250.0       # continuous RPM target (quantises to 2500)
        self._cut_out_speed = 2250.0       # RPM at last cut-out
        self._run_time_s = 0.0             # seconds since run started
        self._soft_start_step = 0          # 0…3 = 2000…3500
        self._soft_start_timer = 0.0
        self._fan_debounce_t = 60.0        # starts ready to transition
        self._recent_runs = []             # recent run durations (min) — for adaptive band

        # Error-based ramp tracker: short window for ramp decisions
        self._ramp_history = []            # (t_seconds_since_run_start, T_box) — last ~3 min
        self._stall_3500 = False           # latched only by high-T warning (>5.5°C)
        self._hot_timer_s = 0.0            # accumulates while T_box > 5.5; latches at 120 s

        # Adaptive deadband current values (stepped, not jumpy)
        self._cut_out_cur = 1.5            # current cut-out target
        self._cut_in_cur = 4.5             # current cut-in target

    def _quantise_rpm(self, rpm):
        levels = np.array(params.rpm_levels)
        return int(levels[np.argmin(np.abs(levels - rpm))])

    def _aeo_soft_start(self, dt):
        """Gentle soft-start: 30s @ 2000, 60s @ 2500, 60s @ 3000, then target.

        Caps at 3000 RPM during soft-start; only the stall path can reach 3500.
        """
        LEVELS = [2000, 2500, 3000, 3500]
        HOLDS = [30.0, 60.0, 60.0, 60.0]
        step = self._soft_start_step
        if step >= len(LEVELS):
            return None

        # Soft-start ceiling: never step into 3500 here. If the stall has fired,
        # _aeo_step bypasses soft-start anyway.
        target_rpm = self._quantise_rpm(self._aeo_ideal_rpm)
        if not self._stall_3500 and target_rpm > 3000:
            target_rpm = 3000
        target_idx = np.where(np.array(LEVELS) == target_rpm)[0]
        target_idx = int(target_idx[0]) if len(target_idx) else 2
        if step > target_idx:
            return None

        self._soft_start_timer += dt
        if self._soft_start_timer >= HOLDS[step]:
            self._soft_start_step += 1
            self._soft_start_timer = 0.0
        return LEVELS[step]

    def _update_adaptive_band(self):
        """Step the deadband one 0.25°C notch toward 1.0/5.0 (short runs)
        or back toward 2.0/4.0 (long runs). Default target is 1.5/4.5.

        Hard bounds:
          cut_out ∈ [1.0, 2.0]   (margin above 0.5°C freeze guard)
          cut_in  ∈ [4.0, 5.0]   (margin below 5.5°C QUIET cap)
        """
        if len(self._recent_runs) < 2:
            return
        median_run = float(np.median(self._recent_runs[-5:]))
        STEP = 0.25
        if median_run < 15.0:
            # Short runs — widen the band one notch
            self._cut_out_cur = max(1.0, self._cut_out_cur - STEP)
            self._cut_in_cur = min(5.0, self._cut_in_cur + STEP)
        elif median_run > 35.0:
            # Long runs — narrow the band one notch back toward default
            self._cut_out_cur = min(2.0, self._cut_out_cur + STEP)
            self._cut_in_cur = max(4.0, self._cut_in_cur - STEP)
        # Else: stay where we are

    def _aeo_step(self, T_box, dt):
        SET_CUT_OUT = self._cut_out_cur
        SET_CUT_IN = self._cut_in_cur

        if self._aeo_state == "COLD_START":
            # Calm cold-start: 2250 → quantises to 2500 (not 3500).
            self._aeo_ideal_rpm = 2250.0
            self._stall_3500 = False
            rpm = self._aeo_soft_start(dt)
            if rpm is None:
                self._aeo_state = "RUNNING"
                self._run_time_s = 0.0
                self._ramp_history = [(0.0, T_box)]
                return self._quantise_rpm(self._aeo_ideal_rpm)
            return rpm

        if self._aeo_state == "WARM_START":
            # Bias the next start downward: cut_out − 500, floor 2000.
            self._aeo_ideal_rpm = max(2000.0, self._cut_out_speed - 500.0)
            self._stall_3500 = False
            rpm = self._aeo_soft_start(dt)
            if rpm is None:
                self._aeo_state = "RUNNING"
                self._run_time_s = 0.0
                self._ramp_history = [(0.0, T_box)]
                return self._quantise_rpm(self._aeo_ideal_rpm)
            return rpm

        if self._aeo_state == "RUNNING":
            self._run_time_s += dt

            # Update short-window ramp history
            self._ramp_history.append((self._run_time_s, T_box))
            ramp_cutoff = self._run_time_s - 180.0    # 3 min
            self._ramp_history = [(t, T) for (t, T) in self._ramp_history if t >= ramp_cutoff]

            # === Error-based RPM ramp ===
            # Only raise ideal RPM if T_box hasn't been dropping over the last
            # ~3 minutes. If it IS dropping, hold the current speed.
            if len(self._ramp_history) >= 2 and self._run_time_s > 180.0:
                T_old = self._ramp_history[0][1]
                if (T_old - T_box) < 0.2:
                    self._aeo_ideal_rpm += 5.0 * (dt / 60.0)

            # Cap normal-operation ideal at 3000 RPM. Only a high-temperature
            # warning lets it rise to 3500.
            if not self._stall_3500:
                self._aeo_ideal_rpm = min(self._aeo_ideal_rpm, 3000.0)

            # High-temperature warning → 3500 RPM (last resort).
            # T_box must stay above 5.5°C for 120 s of sustained running
            # before latching — door spikes don't trigger it.
            # Latches until cut-out; clears at 5.0°C if we manage to recover.
            if T_box > 5.5:
                self._hot_timer_s += dt
                if self._hot_timer_s >= 120.0:
                    self._stall_3500 = True
                    self._aeo_ideal_rpm = 3500.0
            else:
                self._hot_timer_s = 0.0
                if self._stall_3500 and T_box < 5.0:
                    self._stall_3500 = False
                    self._aeo_ideal_rpm = min(self._aeo_ideal_rpm, 3000.0)

            if T_box <= SET_CUT_OUT:
                self._cut_out_speed = self._aeo_ideal_rpm
                self._aeo_state = "OFF"
                # Record run duration and re-evaluate adaptive band
                self._recent_runs.append(self._run_time_s / 60.0)
                self._recent_runs = self._recent_runs[-5:]
                self._update_adaptive_band()
                self._stall_3500 = False
                self._ramp_history = []
                self._hot_timer_s = 0.0
                return 0

            return self._quantise_rpm(self._aeo_ideal_rpm)

        if self._aeo_state == "OFF":
            if T_box >= SET_CUT_IN:
                self._aeo_state = "WARM_START"
                self._soft_start_step = 0
                self._soft_start_timer = 0.0
                return self._aeo_step(T_box, dt)
            return 0

        return 0

    def step(self, obs, dt=2.0):
        T_box = (obs["T_top"] + obs["T_bottom"]) / 2.0
        T_evap = obs["T_evap"]
        T_top = obs["T_top"]
        T_bottom = obs["T_bottom"]
        grad = abs(T_top - T_bottom)

        # === Fan logic (with 60 s debounce) ===
        # Fan runs whenever compressor is on (forced convection on evap is
        # essential for adequate heat transfer with a plate evaporator).
        # With compressor off, fan turns on for gradient mixing or defrost.
        desired = False
        if self.state == "DEFROST":
            desired = True
        elif self.last_rpm > 0:
            desired = True
        elif grad > 1.2:
            desired = True
        elif (T_bottom - T_evap) > 5.0:
            desired = True
        elif grad < 0.8:
            desired = False
        # else: hold previous state (hysteresis band 0.8–1.2)

        if desired != self._fan_on:
            self._fan_debounce_t += dt
            if self._fan_debounce_t >= 60.0:
                self._fan_on = desired
                self._fan_debounce_t = 0.0
        else:
            self._fan_debounce_t = min(self._fan_debounce_t + dt, 60.0)
        fan_on = self._fan_on

        # === Freeze guard (overrides everything) ===
        if T_box <= 0.5 or T_evap <= -28:
            return {"compressor_rpm": 0, "fan_on": fan_on,
                    "defrost_mode": False, "mode": self.state,
                    "aeo_state": self._aeo_state}

        rpm = 0
        defrost_mode = False

        if self.state == "NORMAL":
            rpm = self._aeo_step(T_box, dt)

        elif self.state == "FREEZE":
            rpm = 3500 if T_evap > -7.0 else 3000

        elif self.state == "QUIET":
            # Quiet first. Stay at 2000 RPM unless box at risk of exceeding 6.5°C.
            # Wide band: cut-in 5.5°C, cut-out 1.0°C (4.5°C deadband)
            #   → long runs at low RPM, long off-times → quiet.
            # Cut-out at 1.0°C leaves 0.5°C margin above the freeze guard.
            # Escalation kicks in if box approaches/exceeds 6.5°C target cap:
            #   T > 6.5°C → 2500 RPM
            #   T > 7.0°C → 3000 RPM (recovery from disturbance)
            if T_box > 5.5:
                self._comp_on = True
            elif T_box < 1.0:
                self._comp_on = False
            if not self._comp_on:
                rpm = 0
            elif T_box > 7.0:
                rpm = 3000   # recovery
            elif T_box > 6.5:
                rpm = 2500   # cap protection
            else:
                rpm = 2000   # quiet

        elif self.state == "DEFROST":
            rpm = 0
            defrost_mode = True
            if T_evap > params.defrost_exit_temp:
                self.defrost_timer += dt
            if self.defrost_timer >= params.defrost_min_time_s:
                self.state = "NORMAL"
                self.defrost_timer = 0.0
                self._reset_aeo()

        if rpm > 0:
            rpm = self._quantise_rpm(rpm)
        self.last_rpm = rpm

        return {
            "compressor_rpm": rpm,
            "fan_on": fan_on,
            "defrost_mode": defrost_mode,
            "mode": self.state,
            "aeo_state": self._aeo_state,
        }

    def _reset_aeo(self):
        self._aeo_state = "WARM_START"   # Pico stayed alive → warm start
        self._aeo_ideal_rpm = max(2000.0, self._cut_out_speed - 500.0)
        self._soft_start_step = 0
        self._soft_start_timer = 0.0
        self._run_time_s = 0.0
        self._ramp_history = []
        self._stall_3500 = False
        self._hot_timer_s = 0.0

    def set_mode(self, mode):
        self.state = mode
        if mode == "NORMAL":
            self._reset_aeo()
        elif mode == "DEFROST":
            self.defrost_timer = 0.0
