/*
 * buttons.c — vertical-counter debounce for two GPIO buttons.
 *
 * Design notes:
 *   - Internal pull-ups, active-low.
 *   - 4-tick integrator per button. At 10-50 Hz tick rate this gives
 *     40-400 ms debounce — comfortably longer than typical contact
 *     bounce (1-10 ms) without feeling sluggish.
 *   - Press edge is latched in a bool that the consumer reads and
 *     clears via btn_*_pressed_edge().
 */

#include "buttons.h"
#include "pins.h"
#include "pico/stdlib.h"

#define DEBOUNCE_MAX  4

typedef struct {
    uint pin;
    uint8_t count;     /* integrator 0..DEBOUNCE_MAX */
    bool  stable_down; /* current debounced state */
    bool  edge_latch;  /* set on stable transition up→down */
} btn_t;

static btn_t s_ice;
static btn_t s_defrost;

static void btn_setup(btn_t *b, uint pin)
{
    b->pin = pin;
    b->count = 0;
    b->stable_down = false;
    b->edge_latch = false;
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);
}

static void btn_step(btn_t *b)
{
    bool raw_down = (gpio_get(b->pin) == 0);

    if (raw_down) {
        if (b->count < DEBOUNCE_MAX) b->count++;
    } else {
        if (b->count > 0) b->count--;
    }

    bool new_stable = b->stable_down;
    if (b->count >= DEBOUNCE_MAX) new_stable = true;
    if (b->count == 0)            new_stable = false;

    if (new_stable && !b->stable_down) {
        /* rising edge of "down" — latch */
        b->edge_latch = true;
    }
    b->stable_down = new_stable;
}

static bool btn_take_edge(btn_t *b)
{
    bool e = b->edge_latch;
    b->edge_latch = false;
    return e;
}

void buttons_init(void)
{
    btn_setup(&s_ice,     PIN_BTN_ICE);
    btn_setup(&s_defrost, PIN_BTN_DEFROST);
}

void buttons_tick(void)
{
    btn_step(&s_ice);
    btn_step(&s_defrost);
}

bool btn_ice_pressed_edge(void)     { return btn_take_edge(&s_ice); }
bool btn_defrost_pressed_edge(void) { return btn_take_edge(&s_defrost); }

bool btn_ice_is_down(void)          { return s_ice.stable_down; }
bool btn_defrost_is_down(void)      { return s_defrost.stable_down; }
