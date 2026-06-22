/*
 * failsafe.c — T-line voltage supervisor.
 *
 * Wiring: BD35F T ── 47k ──┬── 47k ── GND
 *                          │
 *                         ADC0 (GPIO26)
 *
 * Worst-case T voltage = 5.5 V (open T-C). Divided by 2 = 2.75 V, inside
 * the RP2040 ADC range.
 *
 * Expected V(T) at the ADC pin (after divider):
 *   T-C open                : 2.75 V
 *   T-C via 1523 ohm (3500) : 1.60 V
 *   T-C via 692  ohm (3000) : 1.06 V
 *   T-C via 277  ohm (2500) : 0.55 V
 *   T-C shorted   (2000)    : 0.00 V
 */

#include "failsafe.h"
#include "pins.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"

#define ADC_FSR_MV     3300
#define ADC_FSR_COUNTS 4095

/* Threshold (at ADC pin, after /2 divider) below which we consider T
 * "pulled low" — i.e. some R between 0 and ~600 ohm is in circuit. */
#define T_LOW_THRESHOLD_MV    300

/* Threshold above which we consider T "open" (no one calling for cool). */
#define T_OPEN_THRESHOLD_MV  2200

static uint32_t s_last_t_mv;

void failsafe_init(void)
{
    adc_init();  /* idempotent if battery already inited it */
    adc_gpio_init(PIN_T_SENSE_GPIO);
    s_last_t_mv = 0;
}

static uint32_t read_t_mv(void)
{
    adc_select_input(PIN_T_SENSE_ADC);
    uint32_t raw = adc_read();
    return (raw * ADC_FSR_MV) / ADC_FSR_COUNTS;
}

failsafe_state_t failsafe_tick(int commanded_rpm)
{
    s_last_t_mv = read_t_mv();

    bool t_is_low  = (s_last_t_mv < T_LOW_THRESHOLD_MV);
    bool t_is_open = (s_last_t_mv > T_OPEN_THRESHOLD_MV);

    if (commanded_rpm == 0) {
        /* We are commanding OFF. T should be open (~2.75 V).
         * If T is pulled low, the mech thermostat is doing it. */
        if (t_is_low) return FS_MECH_ACTIVE;
        return FS_OK;
    }

    /* We are commanding ON. T should be pulled toward GND. If it's
     * floating high, our MOSFET didn't switch. */
    if (t_is_open) return FS_DRIVER_FAULT;
    return FS_OK;
}

uint32_t failsafe_t_mv(void) { return s_last_t_mv; }
