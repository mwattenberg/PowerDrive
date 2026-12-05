/*
 * motion_clock.h - free-running 32-bit 750 kHz clock (TIMER_MOTION).
 *
 * Same rate as the Duet master step clock (48 MHz / 64) so master time maps to
 * local time with a pure offset; see timesync.h. Derived from the 180 MHz PLL
 * as exactly 180 MHz / 240 in design.modus (CLK_MOTION).
 */
#ifndef MOTION_CLOCK_H
#define MOTION_CLOCK_H

#include <stdint.h>

void     motion_clock_init(void);

/* Current clock value, wraps every 5726 s. Safe from any context. */
uint32_t motion_clock_ticks(void);

/* Milliseconds since start, monotonic. Main-loop context only (it integrates deltas, so it
 * must be called at least once per wrap period, which the main loop does constantly). */
uint32_t motion_clock_millis(void);

#endif /* MOTION_CLOCK_H */
