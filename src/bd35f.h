/*
 * bd35f.h — 4-level speed driver for the Secop/Danfoss BD35F compressor
 *           controller via T-C resistor-switching MOSFETs.
 *
 * Only one MOSFET on at a time (one-hot). All off = compressor off.
 * Failure-default = all GPIOs low = all gates pulled down to GND by
 * external 10k = compressor off. Safe.
 */

#ifndef THERMODRIVE_BD35F_H
#define THERMODRIVE_BD35F_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    BD35F_OFF        = 0,
    BD35F_RPM_2000   = 2000,
    BD35F_RPM_2500   = 2500,
    BD35F_RPM_3000   = 3000,
    BD35F_RPM_3500   = 3500,
} bd35f_speed_t;

void          bd35f_init(void);
void          bd35f_set_speed(bd35f_speed_t s);
bd35f_speed_t bd35f_get_speed(void);

/* Quantise a continuous "ideal" RPM (e.g. from AEO) to the nearest
 * supported discrete speed. Returns BD35F_OFF if ideal < 1000.
 */
bd35f_speed_t bd35f_quantise(int ideal_rpm);

#endif
