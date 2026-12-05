/*
 * bench_pwm.c - see bench_pwm.h
 *
 * Pattern (high-side duty; the low-side pin of each leg is the complement with dead time):
 *   leg A 20 %   P8.0 high side, P8.1 low side
 *   leg B 40 %   P8.2 high side, P8.3 low side
 *   leg C 60 %   P9.4 high side, P9.5 low side
 *   leg D 80 %   P9.6 high side, P9.7 low side
 * 100 kHz centre aligned, so the duty on the scope tells which leg a pin belongs to.
 */
#include "bench_pwm.h"

#include "cy_pdl.h"
#include "cybsp.h"

#include "../drive/pwm.h"

#ifdef BENCH_PWM_PATTERN
#warning "BENCH_PWM_PATTERN: fixed open-loop PWM with NO protections - never flash this to a powered board"

void bench_pwm_run(void)
{
    static const float duty[DRIVE_NUM_LEGS] = { 0.20f, 0.40f, 0.60f, 0.80f };

    pwm_init();                     /* counters run at 50 % with the outputs still disconnected */
    pwm_set_duty(duty);             /* buffered: takes effect at the next period boundary */
    Cy_SysLib_Delay(2u);            /* let it latch */
    pwm_outputs_connect();          /* pins now carry the PWM */

    for (;;)
    {
        /* nothing: the PWM runs in hardware */
    }
}
#endif /* BENCH_PWM_PATTERN */
