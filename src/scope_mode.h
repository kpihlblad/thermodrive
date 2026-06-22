/*
 * scope_mode.h — turn the Pico into a poor-man's USB-serial scope.
 *
 * Streams ADC readings of the T-line (ADC0) and battery rail (ADC1) over
 * USB CDC as CSV. Use to characterise the BD35F T input and to catch
 * brownouts during compressor inrush without an actual oscilloscope.
 *
 * Sample rate ~ 1 kHz per channel (alternating channels at ~2 kSps total).
 * Faster sampling is possible (RP2040 ADC can do 500 kSps) but USB CDC
 * throughput would limit it.
 *
 * Output format, one line per sample pair:
 *
 *   t_ms,t_line_mv,vbat_mv,commanded_rpm
 *
 * Triggered via the THERMODRIVE_SCOPE build flag. While in scope mode,
 * the firmware also still drives the compressor in a configurable test
 * sequence (see scope_mode.c) so you can correlate inrush with command.
 */

#ifndef THERMODRIVE_SCOPE_MODE_H
#define THERMODRIVE_SCOPE_MODE_H

void scope_mode_run(void) __attribute__((noreturn));

#endif
