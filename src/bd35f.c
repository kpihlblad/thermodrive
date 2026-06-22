/*
 * bd35f.c — 4-level MOSFET speed driver.
 *
 * Strict one-hot rule: bd35f_set_speed() drops ALL gates low first, then
 * raises exactly one (or none, for OFF). The intermediate "all-off"
 * window is short (sub-µs) and harmless — the BD35F just sees T momentarily
 * floating, well within its debounce.
 */

#include "bd35f.h"
#include "pins.h"
#include "pico/stdlib.h"

static bd35f_speed_t s_current = BD35F_OFF;

static const uint8_t k_pins[] = {
    PIN_Q_RPM_2000,
    PIN_Q_RPM_2500,
    PIN_Q_RPM_3000,
    PIN_Q_RPM_3500,
};

void bd35f_init(void)
{
    for (unsigned i = 0; i < sizeof(k_pins); i++) {
        gpio_init(k_pins[i]);
        gpio_set_dir(k_pins[i], GPIO_OUT);
        gpio_put(k_pins[i], 0);
    }
    s_current = BD35F_OFF;
}

static void all_gates_off(void)
{
    for (unsigned i = 0; i < sizeof(k_pins); i++) {
        gpio_put(k_pins[i], 0);
    }
}

void bd35f_set_speed(bd35f_speed_t s)
{
    /* One-hot: always release all first */
    all_gates_off();

    switch (s) {
    case BD35F_RPM_2000: gpio_put(PIN_Q_RPM_2000, 1); break;
    case BD35F_RPM_2500: gpio_put(PIN_Q_RPM_2500, 1); break;
    case BD35F_RPM_3000: gpio_put(PIN_Q_RPM_3000, 1); break;
    case BD35F_RPM_3500: gpio_put(PIN_Q_RPM_3500, 1); break;
    case BD35F_OFF:      /* all gates already low */ break;
    default:             /* invalid → safe default */ s = BD35F_OFF; break;
    }
    s_current = s;
}

bd35f_speed_t bd35f_get_speed(void) { return s_current; }

bd35f_speed_t bd35f_quantise(int ideal_rpm)
{
    if (ideal_rpm < 1000)      return BD35F_OFF;
    if (ideal_rpm < 2250)      return BD35F_RPM_2000;
    if (ideal_rpm < 2750)      return BD35F_RPM_2500;
    if (ideal_rpm < 3250)      return BD35F_RPM_3000;
    return BD35F_RPM_3500;
}
