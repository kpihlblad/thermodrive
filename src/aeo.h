/*
 * aeo.h — Adaptive Energy Optimization (Secop/Danfoss BD35F algorithm),
 *         reproduced in firmware so the cheaper non-AEO BD35F controller
 *         variant can still benefit.
 *
 * Rules:
 *   - First cold start (after power cut)        : ideal_rpm = 3250.
 *   - Warm start (after thermostat cut-out)     : ideal_rpm = last_cutout - 300.
 *   - Ramp while running                        : +9.4 RPM / minute.
 *   - 48-min stall (no cut-out reached)         : ideal_rpm = 3500 (max).
 *   - At cut-out, remember current ideal_rpm    : for next warm start.
 *
 * The output `ideal_rpm` is a continuous float-like value. The caller
 * (or main loop) quantises it via bd35f_quantise() before commanding the
 * MOSFETs.
 */

#ifndef THERMODRIVE_AEO_H
#define THERMODRIVE_AEO_H

#include <stdbool.h>
#include <stdint.h>

void  aeo_init(int last_cutout_speed_or_zero);
void  aeo_on_cold_start(void);
void  aeo_on_warm_start(void);
void  aeo_on_cutout(void);
void  aeo_tick_minute(void);   /* call once per minute while running */
int   aeo_ideal_rpm(void);     /* current target speed */

#endif
