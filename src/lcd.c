/*
 * lcd.c — Waveshare LCD1602 RGB driver, I2C0.
 *
 * Protocol detail (AiP31068L, compatible with HD44780 command set but
 * I2C native — no nibble/4-bit pin gymnastics):
 *
 *   Each write packet is [control byte][data byte].
 *   Control byte 0x00 = next byte is a *command*.
 *   Control byte 0x40 = next byte is *display RAM data* (a character).
 *
 * PCA9633 (RGB backlight):
 *   Reg 0x00 MODE1     -> 0x00 (normal, no sub-addrs)
 *   Reg 0x01 MODE2     -> 0x05 (output invert, totem-pole, OE=high impedance)
 *   Reg 0x08 LEDOUT    -> 0xAA (all four outputs PWM-controlled)
 *   Reg 0x02 PWM0 (B)  <- blue brightness  0..255
 *   Reg 0x03 PWM1 (G)  <- green brightness 0..255
 *   Reg 0x04 PWM2 (R)  <- red brightness   0..255
 *   (Channel-to-colour mapping verified empirically; PCA9633 has no fixed
 *   colour assignment, the LCD module's PCB routes them this way.)
 */

#include "lcd.h"
#include "pins.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define LCD_ADDR  0x3E
#define RGB_ADDR  0x60
#define LCD_I2C   i2c0

#define CTRL_CMD   0x00
#define CTRL_DATA  0x40

#define CMD_CLEAR        0x01
#define CMD_HOME         0x02
#define CMD_ENTRY_MODE   0x06   /* increment, no shift */
#define CMD_DISPLAY_ON   0x0C   /* display on, no cursor */
#define CMD_FUNCTION_SET 0x28   /* 2-line, 5x8 dots, 8-bit */

#define PCA_MODE1   0x00
#define PCA_MODE2   0x01
#define PCA_PWM_B   0x02
#define PCA_PWM_G   0x03
#define PCA_PWM_R   0x04
#define PCA_LEDOUT  0x08

static bool s_present = false;

/* ---- I2C primitives ---------------------------------------------------- */

static bool i2c_write_pair(uint8_t addr, uint8_t a, uint8_t b)
{
    uint8_t buf[2] = { a, b };
    int n = i2c_write_blocking(LCD_I2C, addr, buf, 2, false);
    return n == 2;
}

static bool lcd_cmd(uint8_t c)  { return i2c_write_pair(LCD_ADDR, CTRL_CMD,  c); }
static bool lcd_data(uint8_t d) { return i2c_write_pair(LCD_ADDR, CTRL_DATA, d); }
static bool rgb_reg(uint8_t r, uint8_t v) { return i2c_write_pair(RGB_ADDR, r, v); }

/* ---- Public API -------------------------------------------------------- */

bool lcd_init(void)
{
    i2c_init(LCD_I2C, 100 * 1000);
    gpio_set_function(PIN_LCD_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_LCD_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_LCD_SDA);
    gpio_pull_up(PIN_LCD_SCL);

    sleep_ms(50);  /* AiP31068L wants ≥40 ms after power-on */

    /* Sequence per AiP31068L datasheet. Each command needs ≥30 µs
     * settling, but I2C overhead already covers it. */
    if (!lcd_cmd(CMD_FUNCTION_SET)) return false;
    sleep_ms(5);
    lcd_cmd(CMD_FUNCTION_SET);
    sleep_us(100);
    lcd_cmd(CMD_DISPLAY_ON);
    lcd_cmd(CMD_CLEAR);
    sleep_ms(2);                   /* clear is slow */
    lcd_cmd(CMD_ENTRY_MODE);

    /* RGB backlight init */
    rgb_reg(PCA_MODE1, 0x00);
    rgb_reg(PCA_MODE2, 0x05);
    rgb_reg(PCA_LEDOUT, 0xAA);

    s_present = true;
    lcd_color_normal();
    return true;
}

bool lcd_present(void) { return s_present; }

void lcd_clear(void)
{
    if (!s_present) return;
    lcd_cmd(CMD_CLEAR);
    sleep_ms(2);
}

void lcd_set_cursor(uint8_t col, uint8_t row)
{
    if (!s_present) return;
    if (col > 15) col = 15;
    if (row > 1)  row = 1;
    uint8_t addr = (row == 0) ? (0x80 | col) : (0xC0 | col);
    lcd_cmd(addr);
}

void lcd_print(const char *s)
{
    if (!s_present || !s) return;
    /* Hard 16-char ceiling so we never wrap into the wrong row. */
    int n = 0;
    while (*s && n < 16) { lcd_data((uint8_t)*s++); n++; }
}

void lcd_printf(const char *fmt, ...)
{
    if (!s_present) return;
    char buf[17];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    lcd_print(buf);
}

void lcd_set_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_present) return;
    rgb_reg(PCA_PWM_R, r);
    rgb_reg(PCA_PWM_G, g);
    rgb_reg(PCA_PWM_B, b);
}

/* Backlight presets, all kept dim to avoid blinding the cabin at night
 * and to keep the LCD's own current draw low. */
void lcd_color_normal(void)   { lcd_set_rgb(0,   60,  0); }
void lcd_color_night(void)    { lcd_set_rgb(0,   0,  20); }
void lcd_color_ice(void)      { lcd_set_rgb(0,   40, 40); }
void lcd_color_defrost(void)  { lcd_set_rgb(80,  40,  0); }
void lcd_color_alarm(void)    { lcd_set_rgb(120,  0,  0); }
