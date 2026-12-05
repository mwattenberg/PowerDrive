/*
 * pwm.h - the four half-bridge legs (TCPWM group 0, counters 0..3), centre aligned 100 kHz with HRPWM.
 *
 * Design: the PWM counters run permanently at 50 % duty from pwm_init(), so the ADC trigger counter stays
 * phase-locked to them and the loop timing never changes. What the gate drivers see is decided by the pin
 * multiplexer:
 *   - disconnected: pins are GPIO outputs held low -> both gates of every leg off. This is the safe state
 *     (the same "enter high-Z" technique Infineon's motor control library uses). Entering it is a handful of
 *     register writes and is safe from any context.
 *   - precharge:    low-side gates on, high-side off, to charge the bootstrap capacitors.
 *   - connected:    pins carry the PWM outputs, which are complementary with dead time by construction, so
 *                   connecting at any instant cannot shoot through.
 */
#ifndef PWM_H
#define PWM_H

#include <stdbool.h>
#include <stdint.h>

#include "drive_config.h"

/* Put every gate input low immediately. Call first thing after reset. Safe from any context. */
void pwm_outputs_disconnect(void);

/* Start the counters (50 % duty) and the ADC trigger counter. Outputs stay disconnected. */
void pwm_init(void);

/* Low-side gates on, high-side off. Used for a few ms before connecting, to charge the bootstraps. */
void pwm_precharge_begin(void);

/* Route the PWM outputs to the gate drivers. */
void pwm_outputs_connect(void);

bool pwm_outputs_connected(void);

/* High-side duty fraction for each leg (0..1), clamped to PWM_DUTY_MIN..MAX. Applied at the next period
 * boundary (buffered compare). */
void pwm_set_duty(const float duty[DRIVE_NUM_LEGS]);

/* Move the ADC sampling instant, in PWM clocks after the counter's period start (default 10). */
void pwm_set_adc_trigger_offset(uint32_t clocks);

#endif /* PWM_H */
