/*
 * battery.c — voltage sense + brownout latch.
 *
 * External divider with clamp protection:
 *      Vbat ── 100k ──┬── 10k ── GND
 *                     │
 *                     ├── 5.6k ──┬── ADC1 (GPIO27)
 *                     │          │
 *                   3V3 zener ── 100n ── GND
 *                     │
 *                    GND
 *
 * The 5.6 kΩ series resistor limits zener current during transients;
 * the 3.3 V zener (e.g. BZX84C3V3) clamps the ADC pin below 3.6 V abs max;
 * the 100 nF cap provides anti-aliasing and noise filtering.
 *
 * 12V system reads ~1.2 V at ADC — well inside the RP2040 ADC's 3.3 V FSR.
 * 24V system reads ~2.4 V — still inside range.
 */

#include "battery.h"
#include "pins.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"

#ifndef THERMODRIVE_BROWNOUT_DV
#define THERMODRIVE_BROWNOUT_DV       118  /* 11.8 V */
#endif
#ifndef THERMODRIVE_BROWNOUT_COOLDOWN_S
#define THERMODRIVE_BROWNOUT_COOLDOWN_S 300
#endif

/* Divider ratio: 10:1 → multiply ADC volts by 10 to get bus volts */
#define VBAT_DIVIDER_RATIO_X100  1000   /* = 10.00 × 100 */

/* RP2040 ADC: 12-bit, 3.3 V FSR */
#define ADC_FSR_MV     3300
#define ADC_FSR_COUNTS 4095

static uint32_t        s_last_mv;
static bool            s_locked_out;
static absolute_time_t s_lockout_until;

void battery_init(void)
{
    adc_init();
    adc_gpio_init(PIN_VBAT_GPIO);
    adc_select_input(PIN_VBAT_ADC);
    s_last_mv = 0;
    s_locked_out = false;
    s_lockout_until = nil_time;
}

uint32_t battery_read_mv(void)
{
    adc_select_input(PIN_VBAT_ADC);
    uint32_t raw = adc_read();
    /* mV at ADC pin */
    uint32_t mv_pin = (raw * ADC_FSR_MV) / ADC_FSR_COUNTS;
    /* mV at the bus */
    uint32_t mv_bus = (mv_pin * VBAT_DIVIDER_RATIO_X100) / 100;
    s_last_mv = mv_bus;
    return mv_bus;
}

bool battery_in_lockout(void) { return s_locked_out; }

bool battery_tick(void)
{
    uint32_t mv = battery_read_mv();
    uint32_t threshold_mv = (uint32_t)THERMODRIVE_BROWNOUT_DV * 100;
    bool newly_locked = false;

    /* If currently locked out, has the cooldown expired? */
    if (s_locked_out) {
        if (!is_nil_time(s_lockout_until) &&
            absolute_time_diff_us(get_absolute_time(), s_lockout_until) <= 0) {
            s_locked_out = false;
            s_lockout_until = nil_time;
        }
    }

    /* New brownout? */
    if (!s_locked_out && mv > 0 && mv < threshold_mv) {
        s_locked_out = true;
        s_lockout_until = make_timeout_time_ms(
            (uint32_t)THERMODRIVE_BROWNOUT_COOLDOWN_S * 1000u);
        newly_locked = true;
    }

    return newly_locked;
}

uint32_t battery_lockout_remaining_s(void)
{
    if (!s_locked_out || is_nil_time(s_lockout_until)) return 0;
    int64_t us = absolute_time_diff_us(get_absolute_time(), s_lockout_until);
    if (us <= 0) return 0;
    return (uint32_t)(us / 1000000);
}
