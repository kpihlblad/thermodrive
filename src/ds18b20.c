/*
 * ds18b20.c — DS18B20 driver on top of the PIO 1-Wire library.
 *
 * Uses the pico-examples onewire_library (mjcross, BSD-3-Clause) verbatim.
 * The OW struct owns a PIO state machine; all bus operations go through it.
 *
 * Each sensor's scratchpad is 9 bytes:
 *   [0] TEMP_LSB    [1] TEMP_MSB    [2] TH_REG    [3] TL_REG
 *   [4] CONFIG      [5..7] reserved [8] CRC
 *
 * Temperature is a signed 16-bit integer of 1/16 °C steps.
 * We convert to centi-degrees C (1/100 °C) so the rest of the firmware
 * never deals in fractional units.
 *
 * ROM codes are stored as uint64_t (LSByte in bits 0-7, family byte first).
 */

#include "ds18b20.h"
#include "onewire_library/onewire_library.h"
#include "ow_rom.h"
#include "pins.h"
#include "sensor_config.h"
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include <stdio.h>
#include <string.h>

/* DS18B20 function commands */
#define CMD_CONVERT_T      0x44
#define CMD_READ_SCRATCH   0xBE

/* ---- Driver state -------------------------------------------------------- */

static OW s_ow;
static bool s_ow_ok = false;

/* ---- Helpers ------------------------------------------------------------- */

/* Maxim 1-Wire CRC-8 (polynomial 0x8C reflected).
 * The onewire_library doesn't export this, so we keep our own copy. */
static uint8_t crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        for (int j = 0; j < 8; j++) {
            uint8_t mix = (crc ^ b) & 0x01;
            crc >>= 1;
            if (mix) crc ^= 0x8C;
            b >>= 1;
        }
    }
    return crc;
}

/* Send a 64-bit ROM code byte-by-byte (LSByte first, as 1-Wire requires). */
static void send_romcode(OW *ow, uint64_t romcode)
{
    for (int b = 0; b < 8; b++) {
        ow_send(ow, (uint)(romcode >> (8 * b)));
    }
}

static bool rom_is_blank(uint64_t romcode)
{
    return romcode == 0xFFFFFFFFFFFFFFFFull;
}

static uint64_t role_romcode(ds_role_t r)
{
    switch (r) {
    case DS_ROLE_EVAP:   return SENSOR_ROM_EVAP;
    case DS_ROLE_BOTTOM: return SENSOR_ROM_BOTTOM;
    case DS_ROLE_TOP:    return SENSOR_ROM_TOP;
    default:             return 0xFFFFFFFFFFFFFFFFull;
    }
}

/* ---- Public API ---------------------------------------------------------- */

void ds18b20_init(void)
{
    PIO pio = pio0;
    if (!pio_can_add_program(pio, &onewire_program)) {
        /* Try pio1 as fallback */
        pio = pio1;
        if (!pio_can_add_program(pio, &onewire_program)) {
            return; /* no PIO space — s_ow_ok stays false */
        }
    }
    uint offset = pio_add_program(pio, &onewire_program);
    s_ow_ok = ow_init(&s_ow, pio, offset, PIN_ONEWIRE);
}

bool ds18b20_start_all(void)
{
    if (!s_ow_ok) return false;
    if (!ow_reset(&s_ow)) return false;
    ow_send(&s_ow, OW_SKIP_ROM);
    ow_send(&s_ow, CMD_CONVERT_T);
    return true;
}

bool ds18b20_wait_done(uint32_t timeout_ms)
{
    if (!s_ow_ok) return false;
    /* While converting, DS18B20 holds the bus low → read returns 0x00.
     * When done, pull-up wins → read returns 0xFF. */
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (absolute_time_diff_us(get_absolute_time(), deadline) > 0) {
        if (ow_read(&s_ow) != 0x00) return true;
        sleep_ms(5);
    }
    return false;
}

static bool read_scratchpad(uint64_t romcode, uint8_t out[9])
{
    if (!ow_reset(&s_ow)) return false;
    ow_send(&s_ow, OW_MATCH_ROM);
    send_romcode(&s_ow, romcode);
    ow_send(&s_ow, CMD_READ_SCRATCH);
    for (int i = 0; i < 9; i++) out[i] = ow_read(&s_ow);
    return crc8(out, 8) == out[8];
}

int32_t ds18b20_read_cdc(ds_role_t role)
{
    if (!s_ow_ok) return DS_TEMP_INVALID;
    uint64_t rom = role_romcode(role);
    if (rom_is_blank(rom)) return DS_TEMP_INVALID;

    uint8_t sp[9];
    if (!read_scratchpad(rom, sp)) return DS_TEMP_INVALID;

    int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
    /* raw is in 1/16 °C. Convert to cdc (centidegrees Celsius): raw * 25 / 4 */
    return ((int32_t)raw * 25) / 4;
}

unsigned ds18b20_discover_print(void)
{
    if (!s_ow_ok) {
        printf("DISCOVER: PIO 1-Wire driver failed to initialise\n");
        return 0;
    }

    printf("DISCOVER: scanning 1-Wire bus on GPIO %d\n", PIN_ONEWIRE);

    int maxdevs = 8;
    uint64_t romcodes[8];
    int n = ow_romsearch(&s_ow, romcodes, maxdevs, OW_SEARCH_ROM);

    if (n <= 0) {
        printf("DISCOVER: no devices found (n=%d) — check wiring & pull-up\n", n);
        return 0;
    }

    printf("DISCOVER: found %d device(s)\n", n);
    for (int i = 0; i < n; i++) {
        uint64_t rc = romcodes[i];
        uint8_t family = (uint8_t)(rc & 0xFF);
        printf("DISCOVER: [%d] 0x%016llx%s\n", i, (unsigned long long)rc,
               family == 0x28 ? "  (DS18B20)" : "  (other family)");

        if (family == 0x28) {
            /* Quick temperature read so the user can identify each sensor
             * by warming it in hand. */
            ow_reset(&s_ow);
            ow_send(&s_ow, OW_SKIP_ROM);
            ow_send(&s_ow, CMD_CONVERT_T);
            sleep_ms(800);
            uint8_t sp[9];
            if (read_scratchpad(rc, sp)) {
                int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
                int32_t ct  = ((int32_t)raw * 25) / 4;
                printf("           temp=%ld.%02ld C\n",
                       (long)(ct / 100), (long)((ct < 0 ? -ct : ct) % 100));
            }
        }
    }
    return (unsigned)n;
}
