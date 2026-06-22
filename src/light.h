/*
 * light.h — ambient light sensor for automatic night detection.
 *
 * Wiring: 10 kΩ pull-up from 3.3 V to PIN_LIGHT_GPIO (GP28 / ADC2).
 * LDR or NPN phototransistor (collector to the divider node, emitter to GND).
 * When dark, the LDR/phototransistor is high-impedance, the divider node
 * pulls toward 3.3 V (high ADC reading).
 * When bright, it conducts, pulling the node toward GND (low ADC reading).
 *
 * NOTE on polarity:
 *   "dark" ⇒ ADC reads HIGH (≥ DARK_THRESHOLD_MV)
 *   "light" ⇒ ADC reads LOW  (≤ LIGHT_THRESHOLD_MV)
 *
 * Hysteresis between the two thresholds prevents flicker at dusk.
 *
 * Output is filtered through a small ring buffer so transient shadows
 * (someone walking past) don't toggle night mode.
 */

#ifndef THERMODRIVE_LIGHT_H
#define THERMODRIVE_LIGHT_H

#include <stdbool.h>
#include <stdint.h>

void     light_init(void);
void     light_tick(void);          /* call ~once per second */
uint32_t light_read_mv(void);       /* instantaneous mV */
bool     light_is_dark(void);       /* filtered, hysteresis applied */

#endif
