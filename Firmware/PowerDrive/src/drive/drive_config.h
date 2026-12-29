/*
 * drive_config.h - fixed hardware constants of the PowerDrive power stage and its measurement chain.
 *
 * Things that depend on the motor or on calibration live in drive_params_t (drive.h), not here.
 */
#ifndef DRIVE_CONFIG_H
#define DRIVE_CONFIG_H

/* ---- PWM: centre aligned, 100 kHz, HRPWM ---- */
#define PWM_CLOCK_HZ            180000000u
#define PWM_HALF_PERIOD_CLOCKS  900u                          /* counter counts 0..900..0 per PWM period */
#define PWM_HR_BITS             6u                            /* HRPWM micro-ticks per clock: 2^6 = 64 */
#define PWM_PERIOD_REG          (PWM_HALF_PERIOD_CLOCKS << PWM_HR_BITS)   /* compare/period register units */
#define PWM_FREQ_HZ             (PWM_CLOCK_HZ / (2u * PWM_HALF_PERIOD_CLOCKS))
#define PWM_TS_S                (1.0f / (float)PWM_FREQ_HZ)   /* control period = PWM period */

/* Duty limits for each leg: keep a minimum low-side on-time so the bootstrap capacitor refreshes, and a
 * minimum high-side on-time the gate driver can resolve. */
#define PWM_DUTY_MIN            0.03f
#define PWM_DUTY_MAX            0.97f

/* ---- ADC (HPPASS SAR, 12 bit, ratiometric to VDDA = 3.3 V) ---- */
#define ADC_FULL_SCALE_V        3.3f
#define ADC_COUNTS              4096.0f
#define ADC_MASK                0x0FFFu

/* DC-link voltage divider on AN_A7: R9 39 k (to Vdrive) / R10 2.2 k (to GND) */
#define VBUS_DIVIDER            ((39000.0f + 2200.0f) / 2200.0f)
#define VBUS_V_PER_COUNT        (ADC_FULL_SCALE_V / ADC_COUNTS * VBUS_DIVIDER)

/* TLI5572-AE04E1 TMR current sensor, 3.3 V supply: nominal sensitivity 340 mV/mT, mid-supply output at zero
 * field. How many mT the sensor sees per ampere depends on the copper under it (board geometry). The value is
 * calculated from the rev 2 copper, not measured: TMR_MT_PER_AMP is an ASSUMPTION and the current scale must be calibrated
 * (Design/04 section 12, item C2) before any current limit can be trusted. */
#define TMR_V_PER_MT            0.340f
#define TMR_MT_PER_AMP_ASSUMED  0.20f
#define ISENSE_AMPS_PER_COUNT_DEFAULT \
    (ADC_FULL_SCALE_V / ADC_COUNTS / (TMR_V_PER_MT * TMR_MT_PER_AMP_ASSUMED))

/* ---- leg to winding mapping (connector J1 pins 1..4 = legs A..D) ----
 * Winding 1 is driven by legs A (+) and B (-), winding 2 by legs C (+) and D (-). */
#define DRIVE_NUM_LEGS          4u
#define LEG_A                   0u
#define LEG_B                   1u
#define LEG_C                   2u
#define LEG_D                   3u

/* ---- sine table for the field-oriented transforms ---- */
#define SINE_TABLE_BITS         9u                            /* 512 entries, linear interpolation */

#endif /* DRIVE_CONFIG_H */
