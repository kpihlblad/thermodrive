/*
 * fan.c — PC fan driver with minimum on-time guarantee.
 */

#include "fan.h"
#include "pins.h"
#include "pico/stdlib.h"

static bool s_on = false;
static bool s_want_off = false;
static absolute_time_t s_on_since;

void fan_init(void)
{
    gpio_init(PIN_FAN);
    gpio_set_dir(PIN_FAN, GPIO_OUT);
    gpio_put(PIN_FAN, 0);
    s_on = false;
    s_want_off = false;
}

void fan_set(bool on)
{
    if (on) {
        if (!s_on) {
            gpio_put(PIN_FAN, 1);
            s_on = true;
            s_on_since = get_absolute_time();
            s_want_off = false;
        }
    } else {
        if (!s_on) return;
        if (absolute_time_diff_us(s_on_since, get_absolute_time()) < (int64_t)FAN_MIN_ON_US) {
            s_want_off = true;
            return;
        }
        gpio_put(PIN_FAN, 0);
        s_on = false;
        s_want_off = false;
    }
}

bool fan_is_on(void) { return s_on; }

void fan_tick(void)
{
    if (s_want_off &&
        absolute_time_diff_us(s_on_since, get_absolute_time()) >= (int64_t)FAN_MIN_ON_US)
    {
        gpio_put(PIN_FAN, 0);
        s_on = false;
        s_want_off = false;
    }
}
