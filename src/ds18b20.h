/*
 * ds18b20.h — DS18B20 multi-sensor driver, on top of `onewire`.
 *
 * Three roles: EVAP, BOTTOM, TOP. ROM IDs come from sensor_config.h
 * (populate via the discovery build — see that file for instructions).
 */

#ifndef THERMODRIVE_DS18B20_H
#define THERMODRIVE_DS18B20_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef enum {
    DS_ROLE_EVAP   = 0,
    DS_ROLE_BOTTOM = 1,
    DS_ROLE_TOP    = 2,
    DS_ROLE_COUNT
} ds_role_t;

/* Legacy alias used by main.c — same as BOTTOM. */
#define DS_ROLE_BOX  DS_ROLE_BOTTOM

#define DS_TEMP_INVALID INT32_MIN

void  ds18b20_init(void);

/* Trigger a Convert-T on ALL sensors simultaneously (skip-ROM). After
 * this returns, wait at least 750 ms (12-bit resolution) before reading.
 */
bool  ds18b20_start_all(void);

/* Convenience: wait until conversion done (poll bus). Returns true on
 * success, false on timeout. */
bool  ds18b20_wait_done(uint32_t timeout_ms);

/* Read the scratchpad of one configured sensor by role, parse the
 * temperature register, return centidegrees Celsius (cdc, 1/100 °C).
 * Returns DS_TEMP_INVALID on CRC fail / no response / not configured. */
int32_t ds18b20_read_cdc(ds_role_t role);

/* ---- Discovery support (used by main.c when THERMODRIVE_DISCOVER=1) -- */

/* Enumerate every device on the bus, printing ROM IDs via printf().
 * Returns the count found. Blocking. */
unsigned ds18b20_discover_print(void);

#endif
