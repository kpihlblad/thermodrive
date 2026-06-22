/*
 * buzzer.h — alarm piezo driver.
 *
 * Same hardware as gas-reminder: NPN low-side switch, 1k base resistor,
 * 10k pulldown. Driven from PIN_BUZZER (active high = piezo on).
 * Active (self-oscillating) buzzer assumed — flip to PWM later if you
 * want pitch control.
 *
 * Patterns are non-blocking: call buzzer_play() to queue a pattern,
 * call buzzer_tick() from the main loop to advance it.
 */

#ifndef THERMODRIVE_BUZZER_H
#define THERMODRIVE_BUZZER_H

#include <stdbool.h>

typedef enum {
    BUZZ_NONE = 0,
    BUZZ_BOOT,            /* morse F (··—·): power-on / cold start    */
    BUZZ_BROWNOUT,        /* morse B (—···): brownout latched         */
    BUZZ_MECH_ACTIVE,     /* morse M (——):   mech thermostat active   */
    BUZZ_SENSOR_FAULT,    /* morse S (···):  bad sensor / wiring      */
    BUZZ_DRIVER_FAULT,    /* morse D (—··):  MOSFET driver fault      */
    BUZZ_WATCHDOG,        /* morse W (·——):  watchdog-caused reboot   */
} buzzer_pattern_t;

void buzzer_init(void);
void buzzer_play(buzzer_pattern_t p);
void buzzer_tick(void);          /* call from main loop */
bool buzzer_is_idle(void);

#endif
