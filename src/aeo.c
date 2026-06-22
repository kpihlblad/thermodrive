/*
 * aeo.c — Adaptive Energy Optimization.
 *
 * All speeds are kept as ints (RPM). Ramp rate of 9.4 RPM/min is applied
 * with 1/10-RPM precision by accumulating ramp_milli (× 1000) internally,
 * so we don't lose accuracy over a long cycle.
 */

#include "aeo.h"

#define AEO_COLD_START_RPM     3250
#define AEO_WARM_OFFSET_RPM     300
#define AEO_MAX_RPM            3500
#define AEO_RAMP_MILLI_PER_MIN 9400  /* 9.4 RPM/min × 1000 */
#define AEO_STALL_MINUTES        48

static int   s_last_cutout_rpm;
static int   s_ideal_rpm;
static int   s_ramp_milli;       /* fractional accumulator */
static int   s_runtime_min;
static bool  s_running;

void aeo_init(int last_cutout_speed_or_zero)
{
    s_last_cutout_rpm = last_cutout_speed_or_zero;
    s_ideal_rpm = 0;
    s_ramp_milli = 0;
    s_runtime_min = 0;
    s_running = false;
}

static void start_at(int rpm)
{
    if (rpm < 2000)  rpm = 2000;
    if (rpm > AEO_MAX_RPM) rpm = AEO_MAX_RPM;
    s_ideal_rpm   = rpm;
    s_ramp_milli  = 0;
    s_runtime_min = 0;
    s_running     = true;
}

void aeo_on_cold_start(void)
{
    start_at(AEO_COLD_START_RPM);
}

void aeo_on_warm_start(void)
{
    if (s_last_cutout_rpm > 0)
        start_at(s_last_cutout_rpm - AEO_WARM_OFFSET_RPM);
    else
        start_at(AEO_COLD_START_RPM);
}

void aeo_on_cutout(void)
{
    s_last_cutout_rpm = s_ideal_rpm;
    s_running = false;
}

void aeo_tick_minute(void)
{
    if (!s_running) return;

    s_runtime_min++;
    s_ramp_milli += AEO_RAMP_MILLI_PER_MIN;
    s_ideal_rpm  += s_ramp_milli / 1000;
    s_ramp_milli %= 1000;

    if (s_runtime_min >= AEO_STALL_MINUTES) {
        s_ideal_rpm = AEO_MAX_RPM;
    } else if (s_ideal_rpm > AEO_MAX_RPM) {
        s_ideal_rpm = AEO_MAX_RPM;
    }
}

int aeo_ideal_rpm(void) { return s_ideal_rpm; }
