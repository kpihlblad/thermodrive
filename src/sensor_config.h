/*
 * sensor_config.h — ROM ID to role mapping for the DS18B20 sensors.
 *
 * ROM codes are stored as uint64_t (LSByte in bits 0–7, so the family
 * byte 0x28 sits in the lowest byte of the integer).
 *
 * Workflow to populate this file:
 *   1. Connect ONE sensor at a time to the 1-Wire bus.
 *   2. Build in DISCOVER mode:
 *           cmake -B build-disc -S . -DTHERMODRIVE_MODE=1
 *           cmake --build build-disc
 *   3. Flash; open USB serial (minicom -D /dev/ttyACM0 115200).
 *   4. Pico prints the ROM code, e.g.:
 *          DISCOVER: [0] 0x00000024435fd7a428  (DS18B20)
 *      Copy the hex value (the full 64-bit integer).
 *   5. Label the physical sensor (masking tape: EVAP / BOTTOM / TOP).
 *   6. Repeat for each sensor.
 *   7. Edit this file with the uint64_t value for each role.
 *   8. Rebuild in normal mode (THERMODRIVE_MODE=0).
 *
 * If a ROM code is left as 0xFFFFFFFFFFFFFFFF, that role is treated as
 * not present (TOP is optional). Missing configured sensors trip the S alarm.
 */

#ifndef THERMODRIVE_SENSOR_CONFIG_H
#define THERMODRIVE_SENSOR_CONFIG_H

#include <stdint.h>

/* Family code 0x28 = DS18B20. Bits 0–7 of the uint64_t should be 0x28. */

/* EVAPORATOR — bonded to the evaporator plate, with thermal paste +
 * electrical isolation from the metal. */
#define SENSOR_ROM_EVAP    ((uint64_t)0xFFFFFFFFFFFFFFFFull)

/* BOTTOM SHELF — air temperature near the cold end of the box. */
#define SENSOR_ROM_BOTTOM  ((uint64_t)0xFFFFFFFFFFFFFFFFull)

/* TOP SHELF — air temperature near the warm end of the box. Optional. */
#define SENSOR_ROM_TOP     ((uint64_t)0xFFFFFFFFFFFFFFFFull)

#endif
