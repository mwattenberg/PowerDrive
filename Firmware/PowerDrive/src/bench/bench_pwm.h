/*
 * bench_pwm.h - bench-only: force a fixed open-loop PWM pattern on the four legs.
 *
 * Built only with BENCH_PWM_PATTERN defined (make build DEFINES=BENCH_PWM_PATTERN). It bypasses the drive
 * state machine, the protections, CAN and the EEPROM: the outputs are connected immediately with fixed duties.
 * Meant for finding and checking the PWM pins with a scope on a bare MCU or kit. NEVER flash it to a board with
 * the bus voltage applied or a motor connected.
 */
#ifndef BENCH_PWM_H
#define BENCH_PWM_H

/* Does not return. */
void bench_pwm_run(void);

#endif /* BENCH_PWM_H */
