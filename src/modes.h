/*
 * modes.h — operating mode controller.
 *
 * The fridge has FIVE mutually-exclusive operating modes. Exactly one is
 * "active" at any moment and decides the temperature targets fed to the
 * speed policy:
 *
 *   MODE_DAY      — default. Box target = 3.0 °C, evap floor = -25 °C.
 *   MODE_NIGHT    — automatic when light sensor says dark.
 *                   Box target = 5.5 °C (slightly warmer, fewer starts).
 *                   Compressor capped at 2000 RPM for low audible noise.
 *   MODE_ICE      — user-latched. The *evaporator* is regulated to a
 *                   −6…−8 °C window so any ice in the freezer compartment
 *                   stays frozen. A separate "box freeze guard" prevents
 *                   the box-air sensors from going below 0 °C (we still
 *                   don't want to freeze food).
 *                   Fan: OFF by default. Only runs briefly when the
 *                   bottom↔top gradient exceeds FAN_GRADIENT_CDC,
 *                   so cold air gets equalised but the evaporator
 *                   isn't kept warm by constant airflow.
 *   MODE_DEFROST  — user-triggered timed cycle. Compressor OFF, fan
 *                   forced ON to push warm box air over the cold
 *                   evaporator and accelerate melting. Exits when
 *                   evaporator > +5 °C or after DEFROST_MAX_S.
 *                   Cannot run while MODE_ICE is latched.
 *   MODE_FAULT    — sensor or driver fault has been observed. Compressor
 *                   off, alarm tone, red LCD. Self-clears when the fault
 *                   condition disappears for FAULT_CLEAR_S seconds.
 *
 * Precedence when multiple inputs are active (highest wins):
 *   FAULT > DEFROST > ICE > NIGHT > DAY
 *
 * Why this precedence:
 *   - FAULT must always win — safety.
 *   - DEFROST is an explicit user command; the user knows ice is melting.
 *   - ICE is a long-running latched preference; it beats automatic NIGHT.
 *   - NIGHT is an automatic comfort mode; it beats default DAY.
 *
 * State changes (latch toggles, defrost triggers, fault clears) only
 * happen on event edges, not levels. The mode controller exposes the
 * single "what mode are we in right now" view to the rest of the code.
 */

#ifndef THERMODRIVE_MODES_H
#define THERMODRIVE_MODES_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MODE_DAY = 0,
    MODE_NIGHT,
    MODE_ICE,
    MODE_DEFROST,
    MODE_FAULT,
} app_mode_t;

typedef struct {
    int32_t box_target_cdc;   /* box setpoint (cdc)                           */
    int32_t box_min_cdc;      /* box floor (fan near-roof + freeze guard)     */
    int32_t box_max_cdc;      /* box roof (compressor stop / defrost exit)    */
    int32_t evap_min_cdc;     /* evap floor (over-cool limit)                 */
    int32_t evap_max_cdc;     /* evap roof (defrost exit, ICE band upper)     */
    int32_t gradient_max_cdc; /* fan gradient threshold; -1 = always on       */
    int     rpm_max;          /* RPM ceiling (0 = compressor off)             */
    bool    compressor_allowed;
    bool    fan_forced_on;    /* override fan policy (true in DEFROST)        */
    bool    fan_gradient_only;/* fan only runs on gradient (true in ICE)      */
    bool    regulate_evap;    /* policy regulates evap, not box (ICE mode)    */
    bool    backlight_for_humans; /* true → use dim/coloured backlight        */
} mode_params_t;

/* Lifecycle */
void modes_init(void);

/* Once per control tick. Reads light sensor + buttons + fault sources
 * and updates the current mode according to the precedence rules. */
void modes_tick(bool sensor_fault, bool driver_fault, int32_t evap_ct);

/* Toggle handlers — called from main when a button edge is observed. */
void modes_on_ice_button(void);
void modes_on_defrost_button(void);

/* Force-exit defrost (e.g. on brownout or fault). */
void modes_cancel_defrost(void);

/* Query */
app_mode_t   modes_current(void);
const char  *modes_name(app_mode_t m);
mode_params_t modes_params(app_mode_t m);

/* Diagnostics for the LCD. */
uint32_t modes_defrost_seconds_remaining(void);
bool     modes_ice_latched(void);

#endif
