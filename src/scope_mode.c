/*
 * scope_mode.c — see scope_mode.h.
 *
 * Default test sequence cycles the compressor through OFF / 2000 / 2500
 * / 3000 / 3500 / OFF, 15 s each, while streaming ADC data over USB.
 * Capture the output in a text file:
 *
 *   minicom -C scope.csv -D /dev/ttyACM0 -b 115200
 *
 * then plot with Python / gnuplot:
 *
 *   gnuplot> plot 'scope.csv' u 1:2 w l t 'T (mV)', \
 *                              '' u 1:3 w l t 'Vbat (mV)'
 */

#include "scope_mode.h"
#include "pins.h"
#include "bd35f.h"
#include "buzzer.h"
#include "battery.h"
#include "failsafe.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include <stdio.h>

static const bd35f_speed_t k_sequence[] = {
    BD35F_OFF,
    BD35F_RPM_2000,
    BD35F_RPM_2500,
    BD35F_RPM_3000,
    BD35F_RPM_3500,
    BD35F_OFF,
};
#define SEQ_LEN     (sizeof(k_sequence) / sizeof(k_sequence[0]))
#define STEP_MS     15000

void scope_mode_run(void)
{
    /* Print CSV header so the file is self-describing */
    printf("# thermodrive scope mode\n");
    printf("# t_ms,t_line_mv,vbat_mv,commanded_rpm\n");

    bd35f_init();
    buzzer_init();
    battery_init();
    failsafe_init();

    absolute_time_t t0 = get_absolute_time();
    absolute_time_t step_until = make_timeout_time_ms(STEP_MS);
    unsigned step = 0;
    bd35f_set_speed(k_sequence[step]);

    while (true) {
        absolute_time_t now = get_absolute_time();
        int64_t t_us = absolute_time_diff_us(t0, now);
        uint32_t t_ms = (uint32_t)(t_us / 1000);

        uint32_t t_mv    = failsafe_t_mv();
        (void)failsafe_tick((int)bd35f_get_speed());  /* refresh sample */
        uint32_t vbat_mv = battery_read_mv();

        printf("%lu,%lu,%lu,%d\n",
               (unsigned long)t_ms,
               (unsigned long)t_mv,
               (unsigned long)vbat_mv,
               (int)bd35f_get_speed());

        if (absolute_time_diff_us(now, step_until) <= 0) {
            step = (step + 1) % SEQ_LEN;
            bd35f_set_speed(k_sequence[step]);
            step_until = make_timeout_time_ms(STEP_MS);
            /* mark step boundary visibly */
            printf("# step %u: rpm=%d\n", step, (int)k_sequence[step]);
        }

        sleep_ms(1);  /* ~1 kHz */
    }
}
