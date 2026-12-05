/*
 * bench_pwm.c - see bench_pwm.h
 *
 * BENCH_PWM_PATTERN=1 (identify the pins): every leg has its own FREQUENCY, so a pin can be assigned to a leg from its frequency alone, and its
 * own duty, so high side and low side can be told apart (the low-side pin is the complement with dead time):
 *   leg A 100 kHz  20 %   P8.0 high side, P8.1 low side
 *   leg B 125 kHz  40 %   P8.2 high side, P8.3 low side
 *   leg C 150 kHz  60 %   P9.4 high side, P9.5 low side
 *   leg D 200 kHz  80 %   P9.6 high side, P9.7 low side
 * Centre aligned. The low-side pin shows the complement of the duty minus the dead time. The legs are not
 * synchronised in this mode (they have different periods).
 *
 * BENCH_PWM_PATTERN=2 (check the modulation): all legs 100 kHz and phase-locked by the master sync counter, each
 * winding driven with mirrored duty about 50 % like the current controller does:
 *   winding 1: leg A 70 %, leg B 30 %   (voltage +0.4 * Vbus)
 *   winding 2: leg C 60 %, leg D 40 %   (voltage +0.2 * Vbus)
 * BENCH_PWM_PATTERN=3 (identify pins and check alignment): all legs 100 kHz, synchronised, with a different duty
 * on every one of the eight pins:
 *   leg A 15 % (P8.0)  low side 85 % (P8.1)      leg B 35 % (P8.2)  low side 65 % (P8.3)
 *   leg C 55 % (P9.4)  low side 45 % (P9.5)      leg D 75 % (P9.6)  low side 25 % (P9.7)
 * (low-side widths are the complement minus the dead time). All pulse centres must line up.
 *
 * With aligned carriers every high-side pulse of the four legs has the same centre and the winding voltage is a
 * 3-level waveform with twice the PWM frequency.
 */
#include "bench_pwm.h"

#include "cy_pdl.h"
#include "cybsp.h"

#include "../drive/pwm.h"
#include "../powerscope/PowerScope.h"
#include "../powerscope/PowerScope_USB.h"
#include "../powerscope/ps_channels.h"

#if defined(BENCH_PWM_PATTERN)
#warning "BENCH_PWM_PATTERN: fixed open-loop PWM with NO protections - never flash this to a powered board"

void bench_pwm_run(void)
{
    __enable_irq();                 /* the bench path starts before main() enables interrupts */

#if (BENCH_PWM_PATTERN == 1)
    /* half-period in 180 MHz clocks: f = 180 MHz / (2 * N) */
    static const uint32_t half_period[DRIVE_NUM_LEGS] = { 900u, 720u, 600u, 450u };
    static const float duty[DRIVE_NUM_LEGS] = { 0.20f, 0.40f, 0.60f, 0.80f };
    pwm_init_per_leg_period(half_period);   /* counters run at 50 % with the outputs still disconnected */
#elif (BENCH_PWM_PATTERN == 3)
    static const float duty[DRIVE_NUM_LEGS] = { 0.15f, 0.35f, 0.55f, 0.75f };
    pwm_init();                     /* synchronised legs, 50 % until the duties are applied */
#else
    static const float duty[DRIVE_NUM_LEGS] = { 0.70f, 0.30f, 0.60f, 0.40f };
    pwm_init();                     /* synchronised legs, 50 % until the duties are applied */
#endif

    pwm_set_duty(duty);             /* buffered: takes effect at the next period boundary */
    Cy_SysLib_Delay(2u);            /* let it latch */
    pwm_outputs_connect();          /* pins now carry the PWM */

    /* USB telemetry too, so the PowerScope link can be checked on a bare kit (channel 11 is a heartbeat) */
    PowerScope_init(ps_channels_read, &PowerScope_USB_transport);

    for (;;)
    {
        PowerScope_task();          /* the PWM itself runs in hardware */
    }
}
#endif /* BENCH_PWM_PATTERN */
