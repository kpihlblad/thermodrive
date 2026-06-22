/*
 * lcd.h — Waveshare LCD1602 RGB Module (BLWBBA) driver.
 *
 * Hardware:
 *   - AiP31068L character LCD controller @ I2C 0x3E (7-bit)
 *   - PCA9633 RGB backlight controller   @ I2C 0x60 (7-bit)
 *   - I2C0 on PIN_LCD_SDA (GP4) / PIN_LCD_SCL (GP5), 100 kHz
 *   - 5 V or 3.3 V VCC, logic 3.3 V-tolerant on the Pico side
 *
 * The PCA9633 likes a few ms after power-on before it answers; lcd_init()
 * handles that. All public functions are non-blocking after init; longest
 * call is ~2 ms (16 chars at 9 µs/byte over I2C).
 *
 * Failure model: if the LCD isn't on the bus at boot (loose wire, broken
 * module) lcd_init() returns false and every subsequent call is a no-op.
 * The controller keeps the fridge running — the LCD is purely informational.
 */

#ifndef THERMODRIVE_LCD_H
#define THERMODRIVE_LCD_H

#include <stdbool.h>
#include <stdint.h>

bool lcd_init(void);
bool lcd_present(void);

void lcd_clear(void);
void lcd_set_cursor(uint8_t col, uint8_t row);   /* col 0..15, row 0..1 */
void lcd_print(const char *s);
void lcd_printf(const char *fmt, ...);           /* line-safe: max 16 chars */

/* RGB backlight (0..255 each). Off = (0,0,0). */
void lcd_set_rgb(uint8_t r, uint8_t g, uint8_t b);

/* Convenience colours used by the status code. */
void lcd_color_normal(void);   /* green  */
void lcd_color_night(void);    /* dim blue */
void lcd_color_ice(void);      /* cyan */
void lcd_color_defrost(void);  /* amber */
void lcd_color_alarm(void);    /* red */

#endif
