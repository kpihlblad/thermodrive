/*
 * failsafe.h — parallel mechanical thermostat sense + supervisor.
 *
 * Reads the BD35F T-line voltage via PIN_T_SENSE_GPIO (ADC0). Detects
 * whether something is shorting T to C — that something is either the
 * Pico's own MOSFETs (expected) or the parallel mechanical thermostat
 * (failsafe).
 *
 * Logic:
 *   If V(T) ≈ 0 V AND Pico command == OFF → mech thermostat is closed,
 *                                          mech is owning the cycle.
 *   If V(T) ≈ 5.5 V AND Pico command != OFF → MOSFET / wiring fault.
 */

#ifndef THERMODRIVE_FAILSAFE_H
#define THERMODRIVE_FAILSAFE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FS_OK              = 0,
    FS_MECH_ACTIVE     = 1,  /* mechanical thermostat is calling for cool */
    FS_DRIVER_FAULT    = 2,  /* commanded ON but T didn't pull low        */
} failsafe_state_t;

void             failsafe_init(void);

/* Called periodically. Pass the speed we just commanded so the supervisor
 * can compare expected vs observed T voltage. */
failsafe_state_t failsafe_tick(int commanded_rpm);

uint32_t         failsafe_t_mv(void);

#endif
