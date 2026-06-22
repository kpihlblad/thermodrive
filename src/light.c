/*
 * light.c — ambient light sensor with hysteresis and filtering.
 *
 * Polarity (pull-up + LDR/phototransistor to GND):
 *   dark   → high ADC mV
 *   bright → low  ADC mV
 *
 * Two thresholds give Schmitt-trigger behaviour:
 *   ≥ DARK_THRESHOLD_MV  → enter "dark"
 *   ≤ LIGHT_THRESHOLD_MV → leave "dark"
 *
 * Between them the state is held. Plus a 4-sample running average so a
 * brief shadow doesn't flip it. Call light_tick() about once per second
 * (the main control tick is fine).
 */

#include "light.h"
#include "pins.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"

#define ADC_FSR_MV     3300
#define ADC_FSR_COUNTS 4095

/* Tuneable on the bench. The defaults assume a 10 kΩ pull-up and a
 * generic LDR/phototransistor; expect to revisit after testing. */
#define DARK_THRESHOLD_MV   2200
#define LIGHT_THRESHOLD_MV  1500
#define AVG_LEN  4

static uint16_t s_ring[AVG_LEN];
static unsigned s_ring_i;
static bool     s_is_dark;
static bool     s_primed;

void light_init(void)
{
    adc_init();
    adc_gpio_init(PIN_LIGHT_GPIO);
    s_ring_i = 0;
    s_is_dark = false;
    s_primed = false;
    for (unsigned i = 0; i < AVG_LEN; i++) s_ring[i] = 0;
}

uint32_t light_read_mv(void)
{
    adc_select_input(PIN_LIGHT_ADC);
    uint32_t raw = adc_read();
    return (raw * ADC_FSR_MV) / ADC_FSR_COUNTS;
}

void light_tick(void)
{
    uint32_t mv = light_read_mv();
    s_ring[s_ring_i++ % AVG_LEN] = (uint16_t)mv;
    if (s_ring_i >= AVG_LEN) s_primed = true;

    uint32_t sum = 0;
    for (unsigned i = 0; i < AVG_LEN; i++) sum += s_ring[i];
    uint32_t avg = sum / AVG_LEN;

    if (!s_primed) return;   /* don't toggle until ring is full */

    if (!s_is_dark && avg >= DARK_THRESHOLD_MV)  s_is_dark = true;
    else if (s_is_dark && avg <= LIGHT_THRESHOLD_MV) s_is_dark = false;
}

bool light_is_dark(void) { return s_is_dark; }
