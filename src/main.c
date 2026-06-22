/*
 * thermodrive — Secop/Danfoss BD35F compressor controller on RP2040.
 *
 * Big picture
 * -----------
 *   sensors (DS18B20 ×3) ─┐
 *   light sensor ─────────┤
 *   buttons ──────────────┤        ┌──────────────────┐
 *   ice latch ────────────┼──►──── │ modes.c          │
 *                         │        │ DAY/NIGHT/ICE/   │
 *                         │        │ DEFROST/FAULT    │
 *                         │        └────────┬─────────┘
 *                         │                 │ mode_params_t
 *                         │                 ▼
 *                         │        ┌──────────────────┐
 *                         └────────► (policy + AEO consolidated) │
 *                                  │ → target RPM     │
 *                                  └────────┬─────────┘
 *                                           │
 *                                           ▼
 *                                  ┌──────────────────┐
 *                                  │ bd35f.c          │
 *                                  │ → MOSFET gates   │
 *                                  └──────────────────┘
 *
 *   battery.c, failsafe.c, persist.c, buzzer.c, lcd.c, fan.c run in
 *   parallel: battery + failsafe are safety supervisors that can force
 *   the compressor OFF irrespective of mode; lcd is a passive sink.
 *
 * Modes
 * -----
 *   See modes.h. The mode controller picks every parameter the speed
 *   policy uses (box target, evaporator floor, max RPM, fan policy,
 *   backlight). main.c is the *coordinator*, not the brain.
 *
 * Loop cadence
 * ------------
 *   Inner loop:     LOOP_SLEEP_MS (250 ms) — buzzer, watchdog, buttons,
 *                                            brownout sense, LCD refresh.
 *   Control tick:   CONTROL_TICK_MS (5 s)  — sensors, modes, policy,
 *                                            compressor state machine.
 *   Minute tick:    60 s — AEO speed ramp (only in AEO build).
 *
 *   The 5-s control tick is fine for a fridge thermal time constant of
 *   tens of minutes. Brownout, watchdog, and button presses react at
 *   250 ms.
 */

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"
#include <stdio.h>
#include <stdlib.h>

#include "pins.h"
#include "bd35f.h"
#include "ds18b20.h"
#include "aeo.h"
#include "battery.h"
#include "failsafe.h"
#include "buzzer.h"
#include "persist.h"
#include "scope_mode.h"
#include "light.h"
#include "fan.h"
#include "buttons.h"
#include "modes.h"
#include "lcd.h"


/* ---- Compile-time switches ------------------------------------------- */

#ifndef THERMODRIVE_MODE
#define THERMODRIVE_MODE 0
#endif
#define BUILD_MODE_NORMAL    0
#define BUILD_MODE_DISCOVER  1
#define BUILD_MODE_SCOPE     2

#ifndef THERMODRIVE_SOFTSTART_HOLD_S
#define THERMODRIVE_SOFTSTART_HOLD_S  10
#endif

/* ---- Cadence --------------------------------------------------------- */

#define CONTROL_TICK_MS     5000
#define LOOP_SLEEP_MS        250
#define WATCHDOG_MS         4000
#define WARN_REPEAT_MS    (60u * 1000u)   /* throttle warning beeps */

/* ---- Fan policy -------------------------------------------------------
 * The fan blows directly ON the evaporator. Logic driven by mode flags:
 *
 *   DEFROST  → fan forced ON (warm box air melts the evaporator)
 *   ICE      → fan_gradient_only=true. Fan stays OFF unless the
 *              bottom↔top spread exceeds FAN_GRADIENT_CDC, in which
 *              case it runs just long enough to even things out.
 *              We avoid running the fan continuously in ICE because
 *              airflow warms the evaporator and fights the ice target.
 *   DAY/NIGHT → fan runs on gradient OR when evap is above 0 °C
 *               (opportunistic passive defrost).
 *   FAULT    → gradient-only (best-effort safe equalisation).
 * Fan also turns on if either box sensor is within 25 cdc of box_max
 * (near-roof mixing to protect the allowed range).
 */
#define FAN_NEAR_ROOF_MARGIN_CDC  25

/* ---- App-level state machine ----------------------------------------- */

typedef enum {
    APP_BOOT,         /* waiting for buzzer to clear */
    APP_OFF,          /* idle, may start compressor */
    APP_SOFTSTART,    /* compressor at 2000 RPM during inrush window */
    APP_RUNNING,      /* policy-driven speed */
    APP_BROWNOUT,     /* battery rail too low; in cooldown */
} app_state_t;

/* ---- Helpers --------------------------------------------------------- */

/* Pick the right policy for the active mode.
 *
 * ICE mode regulates on the evaporator (we want it -6…-8 °C). Every other
 * mode regulates on the box temperature.
 *
 * AEO build: speed selection is the AEO ramp, capped by the mode's
 * max_rpm. AEO doesn't know about modes intrinsically; the cap is the
 * only thing main.c needs to enforce. NIGHT therefore still gets the
 * 2000 RPM ceiling under AEO too.
 *
 * The "freeze guard" for ICE is implemented inside the evap policy.
 */
static int target_rpm_for(const mode_params_t *p)
{
    if (!p->compressor_allowed) return 0;
    int aeo = aeo_ideal_rpm();
    if (aeo > p->rpm_max) aeo = p->rpm_max;
    return aeo;
}

static void render_lcd(app_state_t state,
                       app_mode_t  mode,
                       int box_ct, int top_ct, int evap_ct,
                       int rpm)
{
    if (!lcd_present()) return;

    /* Line 0: mode + box temperature (and freezer if known) */
    char line0[17];
    if (box_ct == INT32_MIN) {
        snprintf(line0, sizeof(line0), "%-7s  --.- C", modes_name(mode));
    } else {
        int whole = box_ct / 100;
        int frac  = (box_ct < 0 ? -box_ct : box_ct) % 100 / 10;
        snprintf(line0, sizeof(line0), "%-7s %3d.%dC",
                 modes_name(mode), whole, frac);
    }

    /* Line 1: evaporator temp + RPM (or DEFROST timer / FAULT message) */
    char line1[17];
    if (mode == MODE_DEFROST) {
        uint32_t left = modes_defrost_seconds_remaining();
        snprintf(line1, sizeof(line1), "DEFROST %2um%02us",
                 (unsigned)(left / 60), (unsigned)(left % 60));
    } else if (mode == MODE_FAULT) {
        snprintf(line1, sizeof(line1), "FAULT - check  ");
    } else if (evap_ct == INT32_MIN) {
        snprintf(line1, sizeof(line1), "evap --.-  %4d", rpm);
    } else {
        int whole = evap_ct / 100;
        int frac  = (evap_ct < 0 ? -evap_ct : evap_ct) % 100 / 10;
        snprintf(line1, sizeof(line1), "evap %3d.%dC%4d",
                 whole, frac, rpm);
    }
    (void)top_ct;  /* could show on a 4-row LCD later */

    lcd_set_cursor(0, 0); lcd_print(line0);
    lcd_set_cursor(0, 1); lcd_print(line1);

    /* Backlight by mode */
    switch (mode) {
    case MODE_FAULT:   lcd_color_alarm();   break;
    case MODE_DEFROST: lcd_color_defrost(); break;
    case MODE_ICE:     lcd_color_ice();     break;
    case MODE_NIGHT:   lcd_color_night();   break;
    case MODE_DAY:
    default:           lcd_color_normal();  break;
    }
    (void)state;
}

/* ---------------------------------------------------------------------- */

int main(void)
{
    /* CRITICAL: latch the watchdog-caused-reboot flag BEFORE any other
     * SDK initialisation. watchdog_enable_caused_reboot() reads a chip
     * scratch register that survives only a watchdog reset, so it's the
     * one reliable way to tell "firmware hung" from "fresh power-on". */
    const bool caused_by_watchdog = watchdog_enable_caused_reboot();

    stdio_init_all();
    sleep_ms(2000);   /* let USB CDC enumerate */

    if (!set_sys_clock_khz(48000, true))
        printf("warning: failed to set 48 MHz sys clock\n");

    printf("\nthermodrive boot. policy=AEO build=%d%s\n",
           THERMODRIVE_MODE,
           caused_by_watchdog ? " (WATCHDOG REBOOT)" : "");

#if THERMODRIVE_MODE == BUILD_MODE_DISCOVER
    ds18b20_init();
    while (true) {
        ds18b20_discover_print();
        sleep_ms(5000);
    }
#elif THERMODRIVE_MODE == BUILD_MODE_SCOPE
    scope_mode_run();   /* noreturn */
#endif

    /* ---- Normal operation: init every subsystem -------------------- */

    bd35f_init();         bd35f_set_speed(BD35F_OFF);
    buzzer_init();
    ds18b20_init();
    battery_init();
    failsafe_init();
    light_init();
    fan_init();           fan_set(false);
    buttons_init();
    modes_init();
    lcd_init();           /* OK if it fails; lcd_print becomes a no-op */

    /* Persisted state */
    persist_data_t pd = {0};
    bool have_state = persist_load(&pd);
    aeo_init(have_state ? pd.last_cutout_rpm : 0);

    if (have_state) {
        printf("persist: last_cutout=%u brownouts=%lu runtime=%lu wdt=%lu\n",
               pd.last_cutout_rpm,
               (unsigned long)pd.brownout_count,
               (unsigned long)pd.total_runtime_min,
               (unsigned long)pd.watchdog_reboots);
    } else {
        printf("persist: blank (first boot)\n");
    }

    if (caused_by_watchdog) {
        pd.watchdog_reboots++;
        persist_save(&pd);
        printf("watchdog: lifetime wdt count=%lu\n",
               (unsigned long)pd.watchdog_reboots);
    }

    buzzer_play(caused_by_watchdog ? BUZZ_WATCHDOG : BUZZ_BOOT);
    watchdog_enable(WATCHDOG_MS, /*pause_on_debug=*/true);

    /* App state */
    app_state_t state = APP_BOOT;
    absolute_time_t state_entered = get_absolute_time();
    absolute_time_t next_tick     = make_timeout_time_ms(CONTROL_TICK_MS);
    absolute_time_t next_minute   = make_timeout_time_ms(60u * 1000u);
    absolute_time_t next_warn_ok  = nil_time;   /* throttle for warnings */

    if (have_state && pd.last_cutout_rpm > 0)
        aeo_on_warm_start();
    else
        aeo_on_cold_start();

    int box_ct = INT32_MIN;     /* DS_ROLE_BOTTOM */
    int top_ct = INT32_MIN;     /* DS_ROLE_TOP    */
    int evap_ct = INT32_MIN;    /* DS_ROLE_EVAP   */
    int commanded_rpm = 0;

    while (true) {
        watchdog_update();
        buzzer_tick();
        buttons_tick();
        fan_tick();

        /* Button edges (cheap, debounced) */
        if (btn_ice_pressed_edge()) {
            modes_on_ice_button();
            buzzer_play(BUZZ_BOOT);   /* short ack chirp */
            printf("button: ICE → latched=%d\n", (int)modes_ice_latched());
        }
        if (btn_defrost_pressed_edge()) {
            modes_on_defrost_button();
            printf("button: DEFROST → mode=%s\n",
                   modes_name(modes_current()));
        }

        /* Battery supervisor — fast loop, not control-tick */
        if (battery_tick()) {
            bd35f_set_speed(BD35F_OFF);
            commanded_rpm = 0;
            state = APP_BROWNOUT;
            state_entered = get_absolute_time();
            modes_cancel_defrost();
            buzzer_play(BUZZ_BROWNOUT);
            pd.brownout_count++;
            persist_save(&pd);
            printf("BROWNOUT: V=%lu mV count=%lu\n",
                   (unsigned long)battery_read_mv(),
                   (unsigned long)pd.brownout_count);
        }

        /* Control tick — sensors, modes, speed policy, state machine */
        if (absolute_time_diff_us(get_absolute_time(), next_tick) <= 0) {
            next_tick = make_timeout_time_ms(CONTROL_TICK_MS);

            box_ct  = ds18b20_read_cdc(DS_ROLE_BOTTOM);
            top_ct  = ds18b20_read_cdc(DS_ROLE_TOP);
            evap_ct = ds18b20_read_cdc(DS_ROLE_EVAP);
            light_tick();

            /* Faults visible at this layer */
            bool sensor_fault = (box_ct == DS_TEMP_INVALID);
            bool driver_fault = false;   /* failsafe_tick may set it below */

            /* Mode controller — single source of truth for "what now?" */
            modes_tick(sensor_fault, driver_fault, evap_ct);
            app_mode_t        mode = modes_current();
            mode_params_t     p    = modes_params(mode);

            /* Fan policy — near-roof mixing + gradient + passive defrost */
            int grad = 0;
            if (box_ct != INT32_MIN && top_ct != INT32_MIN) {
                grad = abs(box_ct - top_ct);
            }
            bool near_roof =
                (box_ct != INT32_MIN && box_ct >= p.box_max_cdc - FAN_NEAR_ROOF_MARGIN_CDC) ||
                (top_ct  != INT32_MIN && top_ct  >= p.box_max_cdc - FAN_NEAR_ROOF_MARGIN_CDC);
            bool gradient_high = (p.gradient_max_cdc >= 0) && (grad > p.gradient_max_cdc);
            bool always_fan = (p.gradient_max_cdc < 0);   /* -1 sentinel */
            bool passive_defrost =
                !p.fan_gradient_only
                && evap_ct != INT32_MIN
                && evap_ct > 0;
            bool want_fan;
            if (p.fan_forced_on) want_fan = true;
            else if (always_fan) want_fan = true;
            else                 want_fan = near_roof || gradient_high || passive_defrost;
            fan_set(want_fan);

            /* Compressor state machine */
            switch (state) {
            case APP_BOOT:
                if (buzzer_is_idle()) {
                    state = APP_OFF;
                    state_entered = get_absolute_time();
                }
                break;

            case APP_OFF:
                if (!p.compressor_allowed) break;
                if (sensor_fault) break;
                {
                    int t = target_rpm_for(&p);
                    if (t > 0) {
                        bd35f_set_speed(BD35F_RPM_2000);
                        commanded_rpm = 2000;
                        state = APP_SOFTSTART;
                        state_entered = get_absolute_time();
                        printf("soft-start (mode=%s target=%d)\n",
                               modes_name(mode), t);
                    }
                }
                break;

            case APP_SOFTSTART: {
                int held_s = (int)(absolute_time_diff_us(
                                       state_entered,
                                       get_absolute_time()) / 1000000);
                if (!p.compressor_allowed) {
                    /* Mode changed under us (e.g. DEFROST). Cut clean. */
                    bd35f_set_speed(BD35F_OFF);
                    commanded_rpm = 0;
                    state = APP_OFF;
                    state_entered = get_absolute_time();
                    break;
                }
                if (held_s >= THERMODRIVE_SOFTSTART_HOLD_S) {
                    int t = target_rpm_for(&p);
                    bd35f_speed_t s = bd35f_quantise(t);
                    bd35f_set_speed(s);
                    commanded_rpm = (int)s;
                    state = APP_RUNNING;
                    state_entered = get_absolute_time();
                    printf("running mode=%s rpm=%d\n",
                           modes_name(mode), commanded_rpm);
                }
                break;
            }

            case APP_RUNNING: {
                if (!p.compressor_allowed) {
                    bd35f_set_speed(BD35F_OFF);
                    commanded_rpm = 0;
                    state = APP_OFF;
                    state_entered = get_absolute_time();
                    printf("compressor off (mode=%s)\n", modes_name(mode));
                    break;
                }
                int t = target_rpm_for(&p);
                bd35f_speed_t s = bd35f_quantise(t);
                if ((int)s != commanded_rpm) {
                    bd35f_set_speed(s);
                    commanded_rpm = (int)s;
                    printf("speed=%d mode=%s\n",
                           commanded_rpm, modes_name(mode));
                }
                if (s == BD35F_OFF) {
                    aeo_on_cutout();
                    pd.last_cutout_rpm = (uint16_t)aeo_ideal_rpm();
                    pd.total_starts++;
                    persist_save(&pd);
                    state = APP_OFF;
                    state_entered = get_absolute_time();
                    printf("cut-out\n");
                }
                break;
            }

            case APP_BROWNOUT:
                if (!battery_in_lockout()) {
                    state = APP_OFF;
                    state_entered = get_absolute_time();
                    aeo_on_cold_start();
                    printf("brownout cleared\n");
                }
                break;
            }

            /* Failsafe supervisor. The mech thermostat sense or driver
             * fault feeds into the next modes_tick() via driver_fault. */
            failsafe_state_t fs = failsafe_tick(commanded_rpm);
            bool warn_now =
                is_nil_time(next_warn_ok) ||
                absolute_time_diff_us(get_absolute_time(), next_warn_ok) <= 0;

            if (fs == FS_MECH_ACTIVE && warn_now) {
                buzzer_play(BUZZ_MECH_ACTIVE);
                next_warn_ok = make_timeout_time_ms(WARN_REPEAT_MS);
            } else if (fs == FS_DRIVER_FAULT && warn_now) {
                buzzer_play(BUZZ_DRIVER_FAULT);
                next_warn_ok = make_timeout_time_ms(WARN_REPEAT_MS);
                /* Re-tag the fault so the *next* modes_tick sees it. */
                driver_fault = true;
            } else if (sensor_fault && warn_now) {
                buzzer_play(BUZZ_SENSOR_FAULT);
                next_warn_ok = make_timeout_time_ms(WARN_REPEAT_MS);
            }

            /* Re-run modes_tick if we discovered driver_fault this tick
             * so the LCD/colour respond on the same tick. Cheap, idempotent. */
            if (driver_fault) {
                modes_tick(sensor_fault, driver_fault, evap_ct);
                mode = modes_current();
                p    = modes_params(mode);
            }

            /* LCD refresh */
            render_lcd(state, mode, box_ct, top_ct, evap_ct, commanded_rpm);
        }

        /* AEO 1-minute ramp tick */
        if (state == APP_RUNNING &&
            absolute_time_diff_us(get_absolute_time(), next_minute) <= 0) {
            aeo_tick_minute();
            next_minute = make_timeout_time_ms(60u * 1000u);
        }

        sleep_ms(LOOP_SLEEP_MS);
    }
}
