/*
 * fan.h — PC fan anti-stratification driver.
 */

#ifndef THERMODRIVE_FAN_H
#define THERMODRIVE_FAN_H

#include <stdbool.h>

#define FAN_MIN_ON_US  30000000u  /* 30 s minimum run to avoid short-cycling */

void fan_init(void);
void fan_set(bool on);
bool fan_is_on(void);
void fan_tick(void);

#endif
