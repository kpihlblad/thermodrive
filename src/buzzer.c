/*
 * buzzer.c — non-blocking morse playback on a single GPIO.
 *
 * Each pattern is encoded as a NUL-terminated string of `.` (dot) and
 * `-` (dash). buzzer_tick() steps through the string using an absolute-
 * time deadline so we don't block the control loop.
 */

#include "buzzer.h"
#include "pins.h"
#include "pico/stdlib.h"

#define DOT_MS    150
#define DASH_MS   (3 * DOT_MS)
#define GAP_MS    DOT_MS
#define CHAR_GAP  (3 * DOT_MS)

static const char *k_patterns[] = {
    [BUZZ_NONE]          = "",
    [BUZZ_BOOT]          = "..-.",   /* F */
    [BUZZ_BROWNOUT]      = "-...",   /* B */
    [BUZZ_MECH_ACTIVE]   = "--",     /* M */
    [BUZZ_SENSOR_FAULT]  = "...",    /* S */
    [BUZZ_DRIVER_FAULT]  = "-..",    /* D */
    [BUZZ_WATCHDOG]      = ".--",    /* W */
};

static const char     *s_seq;
static unsigned        s_idx;
static bool            s_on;
static absolute_time_t s_until;

static void output(bool on)
{
    gpio_put(PIN_BUZZER, on ? 1 : 0);
    s_on = on;
}

void buzzer_init(void)
{
    gpio_init(PIN_BUZZER);
    gpio_set_dir(PIN_BUZZER, GPIO_OUT);
    output(false);
    s_seq = NULL;
    s_idx = 0;
    s_until = nil_time;
}

void buzzer_play(buzzer_pattern_t p)
{
    if (p == BUZZ_NONE) {
        s_seq = NULL;
        output(false);
        return;
    }
    s_seq   = k_patterns[p];
    s_idx   = 0;
    s_until = get_absolute_time();   /* trigger immediate step */
}

bool buzzer_is_idle(void) { return s_seq == NULL || s_seq[s_idx] == '\0'; }

void buzzer_tick(void)
{
    if (s_seq == NULL) return;
    if (absolute_time_diff_us(get_absolute_time(), s_until) > 0) return;

    if (s_on) {
        /* end of an element → element gap */
        output(false);
        s_idx++;
        if (s_seq[s_idx] == '\0') {
            s_seq = NULL;       /* done */
            return;
        }
        s_until = make_timeout_time_ms(GAP_MS);
    } else {
        /* start of next element */
        char c = s_seq[s_idx];
        uint32_t ms = (c == '-') ? DASH_MS : DOT_MS;
        output(true);
        s_until = make_timeout_time_ms(ms);
    }
}
