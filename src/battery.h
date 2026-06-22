/*
 * battery.h — DC-bus voltage sense + brownout latch.
 *
 * Reads battery voltage via an external 10:1 resistive divider into
 * PIN_VBAT_GPIO (ADC1). The Pico's internal VSYS divider on GPIO29 is
 * less accurate and entangled with USB power detection, so we prefer
 * a dedicated divider.
 *
 * Brownout threshold is a build-time CMake variable
 * (THERMODRIVE_BROWNOUT_DV, tenths of a volt — e.g. 118 → 11.8 V).
 *
 * When a brownout is latched, the lockout persists for
 * THERMODRIVE_BROWNOUT_COOLDOWN_S seconds, during which the compressor
 * is forced OFF and the alarm beeps.
 */

#ifndef THERMODRIVE_BATTERY_H
#define THERMODRIVE_BATTERY_H

#include <stdbool.h>
#include <stdint.h>

void     battery_init(void);

/* Returns the most recent reading in millivolts. */
uint32_t battery_read_mv(void);

/* Returns true while the brownout lockout is active. */
bool     battery_in_lockout(void);

/* Call this periodically (every 100 ms is fine). It samples the ADC and
 * latches a brownout if voltage drops below threshold. Returns true if
 * a NEW brownout was latched this call. */
bool     battery_tick(void);

uint32_t battery_lockout_remaining_s(void);

#endif
