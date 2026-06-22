/*
 * modes.c — mode controller. See modes.h for the high-level picture.
 */

#include "modes.h"
#include "light.h"
#include "pico/stdlib.h"

#define DEFROST_MAX_S         (45 * 60)   /* hard cap: 45 minutes */
#define DEFROST_EVAP_EXIT_CT  500         /* exit when evap ≥ +5.0 °C */
#define FAULT_CLEAR_S         60          /* fault must be absent this long */

/* Per-mode parameter table. Tuned for a Hunter 40.5-size icebox (~90 L,
 * top-loading, with internal freezer compartment). Easy to adjust.
 *
 * Sign convention: all temperatures in centi-degrees C (1/100 °C).
 * Negative = below zero. Field is unused when the *_allowed flag(s)
 * make it irrelevant. */
static const mode_params_t k_params[] = {
    [MODE_DAY] = {
        .box_target_cdc       = 350,    /* 3.5 °C */
        .box_min_cdc          = 100,
        .box_max_cdc          = 450,
        .evap_min_cdc         = -2500,
        .evap_max_cdc         = 450,    /* defrost exit */
        .gradient_max_cdc     = 200,
        .rpm_max              = 3500,
        .compressor_allowed   = true,
        .fan_forced_on        = false,
        .fan_gradient_only    = false,
        .regulate_evap        = false,
        .backlight_for_humans = true,
    },
    [MODE_NIGHT] = {
        .box_target_cdc       = 400,
        .box_min_cdc          = 100,
        .box_max_cdc          = 500,
        .evap_min_cdc         = -2000,
        .evap_max_cdc         = 450,
        .gradient_max_cdc     = 300,
        .rpm_max              = 2000,
        .compressor_allowed   = true,
        .fan_forced_on        = false,
        .fan_gradient_only    = false,
        .regulate_evap        = false,
        .backlight_for_humans = false,
    },
    [MODE_ICE] = {
        .box_target_cdc       = 350,    /* unprioritised */
        .box_min_cdc          = 100,
        .box_max_cdc          = 450,
        .evap_min_cdc         = -2500,
        .evap_max_cdc         = -550,   /* -5.5 °C ice band roof */
        .gradient_max_cdc     = 200,
        .rpm_max              = 3500,
        .compressor_allowed   = true,
        .fan_forced_on        = false,
        .fan_gradient_only    = true,
        .regulate_evap        = true,
        .backlight_for_humans = true,
    },
    [MODE_DEFROST] = {
        .box_target_cdc       = 600,
        .box_min_cdc          = 100,
        .box_max_cdc          = 750,
        .evap_min_cdc         = 0,
        .evap_max_cdc         = 450,
        .gradient_max_cdc     = -1,     /* fan always on */
        .rpm_max              = 2000,
        .compressor_allowed   = false,
        .fan_forced_on        = true,
        .fan_gradient_only    = false,
        .regulate_evap        = false,
        .backlight_for_humans = true,
    },
    [MODE_FAULT] = {
        .box_target_cdc       = 0,
        .box_min_cdc          = 0,
        .box_max_cdc          = 0,
        .evap_min_cdc         = 0,
        .evap_max_cdc         = 0,
        .gradient_max_cdc     = 200,
        .rpm_max              = 0,
        .compressor_allowed   = false,
        .fan_forced_on        = false,
        .fan_gradient_only    = true,
        .regulate_evap        = false,
        .backlight_for_humans = true,
    },
};

static app_mode_t s_current;
static bool       s_ice_latch;          /* sticky user toggle */
static bool       s_defrost_active;
static absolute_time_t s_defrost_started;
static absolute_time_t s_fault_first_seen;
static bool       s_fault_active;

void modes_init(void)
{
    s_current = MODE_DAY;
    s_ice_latch = false;
    s_defrost_active = false;
    s_fault_active = false;
    s_defrost_started = nil_time;
    s_fault_first_seen = nil_time;
}

void modes_on_ice_button(void)
{
    if (s_defrost_active) {
        /* Ice and defrost are antagonistic. Cancel defrost first. */
        s_defrost_active = false;
    }
    s_ice_latch = !s_ice_latch;
}

void modes_on_defrost_button(void)
{
    if (s_ice_latch) {
        /* Refuse — the user explicitly said "keep the ice frozen".
         * Don't silently defy them. The caller can beep at the user. */
        return;
    }
    if (s_defrost_active) {
        /* Press again to cancel an in-progress defrost. */
        s_defrost_active = false;
        return;
    }
    s_defrost_active = true;
    s_defrost_started = get_absolute_time();
}

void modes_cancel_defrost(void)
{
    s_defrost_active = false;
}

void modes_tick(bool sensor_fault, bool driver_fault, int32_t evap_ct)
{
    /* Fault tracking with persistence */
    bool fault_now = sensor_fault || driver_fault;
    if (fault_now) {
        s_fault_active = true;
        s_fault_first_seen = nil_time;
    } else if (s_fault_active) {
        if (is_nil_time(s_fault_first_seen)) {
            s_fault_first_seen = get_absolute_time();
        } else if (absolute_time_diff_us(
                       s_fault_first_seen, get_absolute_time())
                   >= (int64_t)FAULT_CLEAR_S * 1000000) {
            s_fault_active = false;
        }
    }

    /* Defrost auto-exit */
    if (s_defrost_active) {
        int64_t age_us = absolute_time_diff_us(s_defrost_started,
                                               get_absolute_time());
        if (age_us >= (int64_t)DEFROST_MAX_S * 1000000) {
            s_defrost_active = false;
        } else if (evap_ct >= DEFROST_EVAP_EXIT_CT) {
            s_defrost_active = false;
        }
    }

    /* Apply precedence */
    if (s_fault_active) {
        s_current = MODE_FAULT;
    } else if (s_defrost_active) {
        s_current = MODE_DEFROST;
    } else if (s_ice_latch) {
        s_current = MODE_ICE;
    } else if (light_is_dark()) {
        s_current = MODE_NIGHT;
    } else {
        s_current = MODE_DAY;
    }
}

app_mode_t modes_current(void) { return s_current; }
bool       modes_ice_latched(void) { return s_ice_latch; }

const char *modes_name(app_mode_t m)
{
    switch (m) {
    case MODE_DAY:     return "DAY";
    case MODE_NIGHT:   return "NIGHT";
    case MODE_ICE:     return "ICE";
    case MODE_DEFROST: return "DEFROST";
    case MODE_FAULT:   return "FAULT";
    }
    return "??";
}

mode_params_t modes_params(app_mode_t m)
{
    if (m > MODE_FAULT) m = MODE_DAY;  /* defensive */
    return k_params[m];
}

uint32_t modes_defrost_seconds_remaining(void)
{
    if (!s_defrost_active) return 0;
    int64_t age_us = absolute_time_diff_us(s_defrost_started,
                                           get_absolute_time());
    int64_t left_us = (int64_t)DEFROST_MAX_S * 1000000 - age_us;
    if (left_us <= 0) return 0;
    return (uint32_t)(left_us / 1000000);
}
