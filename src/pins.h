/*
 * pins.h — single source of truth for GPIO assignments on thermodrive.
 *
 * RP2040 Pico W or Pico — pin numbers here are GPIO numbers, not header
 * pin numbers.
 */

#ifndef THERMODRIVE_PINS_H
#define THERMODRIVE_PINS_H

/* ---- BD35F speed driver MOSFETs (low-side, gates from Pico) ----------- */
/* Each gate drives an N-ch MOSFET (AO3400A or BS170) that connects a    */
/* specific resistor between the BD35F's T and C terminals.              */
/* Pulldowns (10k) on every gate ensure OFF when GPIO floats.            */

#define PIN_Q_RPM_2000   2   /* R =    0 ohm   (short)  → 2000 RPM */
#define PIN_Q_RPM_2500   3   /* R =  277 ohm            → 2500 RPM */
#define PIN_Q_RPM_3000   4   /* R =  692 ohm            → 3000 RPM */
#define PIN_Q_RPM_3500   5   /* R = 1523 ohm            → 3500 RPM */

/* ---- Temperature sensors (DS18B20 on 1-Wire) -------------------------- */

#define PIN_ONEWIRE     16   /* DS18B20 1-Wire bus, 4.7k pull-up to 3.3V */

/* ---- Sense inputs ----------------------------------------------------- */

#define PIN_T_SENSE_ADC  0   /* ADC channel 0 = GPIO26                   */
#define PIN_T_SENSE_GPIO 26  /*   Voltage on BD35F T line via 47k/47k    */
                             /*   divider — detects mech thermostat      */

#define PIN_VBAT_ADC     1   /* ADC channel 1 = GPIO27                   */
#define PIN_VBAT_GPIO    27  /*   Battery voltage via 10:1 divider,     */
                              /*   5.6k series + 3V3 zener + 100n clamp */

/* ---- Light sensor (night detection) ---------------------------------- */
#define PIN_LIGHT_ADC    2   /* ADC channel 2 = GPIO28                   */
#define PIN_LIGHT_GPIO  28   /* LDR or phototransistor to GND, 10k to 3.3V */

/* ---- Fan (PC 5 V / 12 V fan, NPN or logic MOSFET low-side) ----------- */
#define PIN_FAN         14   /* Fan on/off (PWM later if needed)         */

/* ---- User buttons (momentary, SPST to GND, internal pull-up) --------- */
#define PIN_BTN_ICE     13   /* Press toggles ICE mode latch             */
#define PIN_BTN_DEFROST 12   /* Press triggers timed DEFROST cycle       */

/* ---- LCD1602 RGB (Waveshare BLWBBA, I2C0) ---------------------------- */
#define PIN_LCD_SDA      4   /* I2C0 SDA on GPIO4                        */
#define PIN_LCD_SCL      5   /* I2C0 SCL on GPIO5                        */

/* ---- Output annunciators --------------------------------------------- */

#define PIN_BUZZER      15   /* Piezo NPN driver (same circuit as       */
                             /*  gas-reminder)                          */

#define PIN_LED         25   /* Onboard LED (Pico, not Pico W)          */

#endif /* THERMODRIVE_PINS_H */
