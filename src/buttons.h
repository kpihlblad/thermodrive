/*
 * buttons.h — debounced momentary push buttons.
 *
 * Each button is wired SPST momentary from GPIO to GND, with the RP2040
 * internal pull-up enabled. Pressed = pin reads low.
 *
 * Two API styles are exposed:
 *
 *   - btn_*_pressed_edge() — true exactly once per press (debounced),
 *     consumed on read. Use this for "fire-once" actions like toggling
 *     ice mode or triggering a defrost cycle.
 *
 *   - btn_*_is_down() — current debounced level. Use this when you want
 *     the raw state (e.g. for a "hold to reset" gesture later).
 *
 * Call buttons_tick() from the main loop at roughly 10-50 Hz; the
 * debouncer needs a consistent cadence but the exact rate isn't critical
 * as long as it's faster than ~10 Hz.
 */

#ifndef THERMODRIVE_BUTTONS_H
#define THERMODRIVE_BUTTONS_H

#include <stdbool.h>

void buttons_init(void);
void buttons_tick(void);

bool btn_ice_pressed_edge(void);      /* edge, consumed */
bool btn_defrost_pressed_edge(void);  /* edge, consumed */

bool btn_ice_is_down(void);           /* level */
bool btn_defrost_is_down(void);       /* level */

#endif
