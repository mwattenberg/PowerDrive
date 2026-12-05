/*
 * drive.c - see drive.h
 */
#include "drive.h"

#include <math.h>
#include <string.h>

#include "cy_pdl.h"
#include "cybsp.h"

#include "../board/motion_clock.h"
#include "current_ctrl.h"
#include "foc_math.h"
#include "pwm.h"

#define ADC_IRQ                 pass_interrupt_sar_entry_done_0_IRQn
#define ADC_IRQ_PRIORITY        1u              /* above CAN (2) and everything else */

/* hard limits that no parameter may exceed: the phase FETs are 40 V parts */
#define VBUS_ABS_MAX_V          36.0f

/* current sensor offset: zero field gives mid-supply, so the raw offset must be close to half scale */
#define OFFSET_MID_COUNTS       2048.0f
#define OFFSET_TOLERANCE_COUNTS 400.0f
#define OFFSET_EMA_FACTOR       (1.0f / 1024.0f)
#define OFFSET_VALID_SAMPLES    2048u           /* 20 ms at 100 kHz */

/* protection debounce, in control periods */
#define DEBOUNCE_VBUS           20u
#define DEBOUNCE_COMMON_MODE    10u
#define DEBOUNCE_TRACKING       300u            /* 3 ms */
#define DEBOUNCE_POLARITY       500u            /* 5 ms */

#define ISR_BUDGET_CYCLES       (PWM_CLOCK_HZ / PWM_FREQ_HZ)
#define ISR_OVERRUN_CYCLES      ((ISR_BUDGET_CYCLES * 4u) / 5u)
#define ISR_WARMUP_COUNT        100u

#define TWO_PI_F                6.28318530717958647692f

drive_cmd_t       g_drive_cmd;
drive_params_t    g_drive_params;
drive_telemetry_t g_drive;

static current_ctrl_t s_cc;
static float          s_offset[DRIVE_NUM_LEGS];
static uint32_t       s_offset_samples;

static float    s_id_ref, s_iq_ref;         /* slewed references */
static float    s_v_alpha, s_v_beta;        /* slewed voltages (voltage mode) */
static float    s_freq_hz;                  /* slewed electrical frequency */
static uint32_t s_phase;

static uint32_t s_vbus_cnt, s_cm_cnt, s_track_cnt, s_polarity_cnt, s_overrun_cnt;

/* main-loop state */
static bool     s_prev_enable;
static bool     s_prev_clear;
static uint32_t s_precharge_start_ms;
static float    s_param_snapshot[6];

/* ------------------------------------------------------------------------------------------------ */

static inline float slew(float cur, float target, float max_step)
{
    float d = target - cur;
    if (d > max_step)       { d = max_step; }
    else if (d < -max_step) { d = -max_step; }
    return cur + d;
}

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline uint16_t adc_read(uint32_t chan)
{
    return (uint16_t)((uint32_t)Cy_HPPASS_SAR_Result_ChannelRead((uint8_t)chan) & ADC_MASK);
}

static void trip(uint32_t flags)
{
    pwm_outputs_disconnect();
    g_drive.faults |= flags;
    g_drive.state = DRIVE_FAULT;
}

void drive_emergency_stop(void)
{
    trip(DRIVE_FAULT_ESTOP);
}

static bool params_valid(const drive_params_t *p)
{
    return p->r_ohm > 0.0f && p->l_henry > 0.0f && p->psi_vs_per_rad >= 0.0f
        && p->bandwidth_hz >= 10.0f && p->bandwidth_hz <= 5000.0f && p->ki >= 0.0f
        && p->i_slew_a_per_s > 0.0f && p->freq_slew_hz_per_s > 0.0f && p->v_slew_v_per_s > 0.0f
        && p->i_limit_a > 0.0f && p->i_leg_trip_a > p->i_limit_a && p->i_cm_trip_a > 0.0f
        && p->vbus_min_v > 0.0f && p->vbus_max_v > p->vbus_min_v && p->vbus_max_v <= VBUS_ABS_MAX_V
        && p->precharge_ms >= 0.5f;
}

/* ------------------------------------------------------------------------------------------------ */
/* The control interrupt: runs once per PWM period, after the SAR has converted VBUS and the four leg currents */

static void drive_isr(void)
{
    const uint32_t cyc_start = DWT->CYCCNT;
    Cy_HPPASS_SAR_Result_ClearInterrupt(CY_HPPASS_INTR_SAR_RESULT_GROUP_0);

    drive_telemetry_t *t = &g_drive;
    const drive_params_t *p = &g_drive_params;
    const drive_cmd_t *cmd = &g_drive_cmd;
    const uint32_t state = t->state;

    /* ---- raw samples ---- */
    const uint16_t raw_leg[DRIVE_NUM_LEGS] =
    {
        adc_read(ADC_SAMP_IPHSA_CHAN_IDX), adc_read(ADC_SAMP_IPHSB_CHAN_IDX),
        adc_read(ADC_SAMP_IPHSC_CHAN_IDX), adc_read(ADC_SAMP_IPHSD_CHAN_IDX),
    };
    const uint16_t raw_vbus = adc_read(ADC_SAMP_VBUS_CHAN_IDX);

    /* ---- sensor offsets: tracked whenever the gates are off, frozen while driving ---- */
    if (state == DRIVE_OFF || state == DRIVE_FAULT)
    {
        for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
        {
            if (s_offset_samples == 0u)
            {
                s_offset[k] = (float)raw_leg[k];
            }
            else
            {
                s_offset[k] += ((float)raw_leg[k] - s_offset[k]) * OFFSET_EMA_FACTOR;
            }
            t->offset_counts[k] = s_offset[k];
        }
        if (s_offset_samples < OFFSET_VALID_SAMPLES)
        {
            ++s_offset_samples;
        }
        t->offsets_valid = (s_offset_samples >= OFFSET_VALID_SAMPLES);
    }

    /* ---- scaling ---- */
    float i_leg[DRIVE_NUM_LEGS];
    for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
    {
        i_leg[k] = p->i_sign[k] * ((float)raw_leg[k] - s_offset[k]) * p->i_amps_per_count[k];
        t->raw_leg[k] = raw_leg[k];
        t->i_leg[k] = i_leg[k];
    }
    const float i_w1 = 0.5f * (i_leg[LEG_A] - i_leg[LEG_B]);
    const float i_w2 = 0.5f * (i_leg[LEG_C] - i_leg[LEG_D]);
    const float i_cm1 = 0.5f * (i_leg[LEG_A] + i_leg[LEG_B]);
    const float i_cm2 = 0.5f * (i_leg[LEG_C] + i_leg[LEG_D]);
    const float vbus = (float)raw_vbus * VBUS_V_PER_COUNT;
    t->raw_vbus = raw_vbus;
    t->vbus_v = vbus;
    t->i_w1 = i_w1;
    t->i_w2 = i_w2;
    t->i_cm1 = i_cm1;
    t->i_cm2 = i_cm2;

    /* ---- protection (only while the gates are driven) ---- */
    const bool driven = (state == DRIVE_PRECHARGE || state == DRIVE_RUN);
    if (driven)
    {
        for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
        {
            if (fabsf(i_leg[k]) > p->i_leg_trip_a)
            {
                trip(DRIVE_FAULT_OVERCURRENT);
                break;
            }
        }
        if (vbus < p->vbus_min_v || vbus > p->vbus_max_v)
        {
            if (++s_vbus_cnt >= DEBOUNCE_VBUS)
            {
                trip(vbus > p->vbus_max_v ? DRIVE_FAULT_VBUS_HIGH : DRIVE_FAULT_VBUS_LOW);
            }
        }
        else
        {
            s_vbus_cnt = 0u;
        }
        if (state == DRIVE_RUN)
        {
            if (fabsf(i_cm1) > p->i_cm_trip_a || fabsf(i_cm2) > p->i_cm_trip_a)
            {
                if (++s_cm_cnt >= DEBOUNCE_COMMON_MODE) { trip(DRIVE_FAULT_COMMON_MODE); }
            }
            else
            {
                s_cm_cnt = 0u;
            }
        }
    }

    /* ---- control ---- */
    float duty[DRIVE_NUM_LEGS] = { 0.5f, 0.5f, 0.5f, 0.5f };
    float v_alpha = 0.0f;
    float v_beta = 0.0f;
    float id = 0.0f;
    float iq = 0.0f;
    float vd = 0.0f;
    float vq = 0.0f;
    bool sat = false;

    if (t->state == DRIVE_RUN)
    {
        const float vbus_div = (vbus > 1.0f) ? vbus : 1.0f;
        const float v_limit = vbus_div * (PWM_DUTY_MAX - PWM_DUTY_MIN) * 0.98f;     /* differential bridge */
        const uint32_t mode = cmd->mode;

        if (mode == DRIVE_MODE_VOLTAGE)
        {
            const float step = p->v_slew_v_per_s * PWM_TS_S;
            s_v_alpha = slew(s_v_alpha, clampf(cmd->v_alpha_ref, -v_limit, v_limit), step);
            s_v_beta = slew(s_v_beta, clampf(cmd->v_beta_ref, -v_limit, v_limit), step);
            v_alpha = s_v_alpha;
            v_beta = s_v_beta;
            id = i_w1;                      /* no rotating frame here: report the winding currents */
            iq = i_w2;

            /* polarity guard: current must rise in the direction of the applied voltage */
            if (fabsf(v_alpha) > 0.5f && i_w1 * v_alpha < 0.0f && fabsf(i_w1) > 0.05f)
            {
                if (++s_polarity_cnt >= DEBOUNCE_POLARITY) { trip(DRIVE_FAULT_TRACKING); }
            }
            else
            {
                s_polarity_cnt = 0u;
            }
            cc_reset(&s_cc);
        }
        else
        {
            /* field angle: hold, or rotate at a slewed electrical frequency */
            if (mode == DRIVE_MODE_CURRENT_RAMP)
            {
                s_freq_hz = slew(s_freq_hz, cmd->freq_e_hz, p->freq_slew_hz_per_s * PWM_TS_S);
                s_phase += foc_phase_step(s_freq_hz, PWM_TS_S);
            }
            else
            {
                s_freq_hz = 0.0f;
                s_phase = foc_phase_from_turns(cmd->theta_e_turns);
            }

            float sn, cs;
            foc_sincos(s_phase, &sn, &cs);
            foc_park(i_w1, i_w2, sn, cs, &id, &iq);

            /* references: limited in magnitude, then slewed */
            float id_t = cmd->id_ref;
            float iq_t = cmd->iq_ref;
            const float mag = sqrtf(id_t * id_t + iq_t * iq_t);
            if (mag > p->i_limit_a)
            {
                const float k = p->i_limit_a / mag;
                id_t *= k;
                iq_t *= k;
            }
            const float istep = p->i_slew_a_per_s * PWM_TS_S;
            s_id_ref = slew(s_id_ref, id_t, istep);
            s_iq_ref = slew(s_iq_ref, iq_t, istep);

            cc_input_t in;
            in.id_ref = s_id_ref;
            in.iq_ref = s_iq_ref;
            in.id = id;
            in.iq = iq;
            in.omega_e = TWO_PI_F * s_freq_hz;
            in.v_limit = v_limit;
            cc_output_t out;
            cc_step(&s_cc, &in, &out);
            vd = out.vd;
            vq = out.vq;
            sat = out.saturated;
            foc_inv_park(vd, vq, sn, cs, &v_alpha, &v_beta);

            /* the current must follow the reference, else something is wrong (polarity, open winding) */
            const float ed = s_id_ref - id;
            const float eq = s_iq_ref - iq;
            const float err = sqrtf(ed * ed + eq * eq);
            const float err_limit = fmaxf(0.5f * p->i_limit_a, 0.2f);
            if (err > err_limit && !sat)
            {
                if (++s_track_cnt >= DEBOUNCE_TRACKING) { trip(DRIVE_FAULT_TRACKING); }
            }
            else
            {
                s_track_cnt = 0u;
            }
        }

        /* differential drive: the winding sees (dX - dY) * Vbus, both legs move symmetrically about 50 % */
        const float m1 = v_alpha / vbus_div;
        const float m2 = v_beta / vbus_div;
        duty[LEG_A] = 0.5f + 0.5f * m1;
        duty[LEG_B] = 0.5f - 0.5f * m1;
        duty[LEG_C] = 0.5f + 0.5f * m2;
        duty[LEG_D] = 0.5f - 0.5f * m2;
    }
    pwm_set_duty(duty);

    /* ---- telemetry ---- */
    t->id = id;
    t->iq = iq;
    t->id_ref = s_id_ref;
    t->iq_ref = s_iq_ref;
    t->vd = vd;
    t->vq = vq;
    t->v_alpha = v_alpha;
    t->v_beta = v_beta;
    t->saturated = sat;
    t->freq_e_hz = s_freq_hz;
    t->phase = s_phase;
    for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
    {
        t->duty[k] = duty[k];
    }

    /* ---- timing ---- */
    ++t->isr_count;
    const uint32_t cycles = DWT->CYCCNT - cyc_start;
    t->isr_cycles = cycles;
    if (cycles > t->isr_cycles_max && t->isr_count > ISR_WARMUP_COUNT) { t->isr_cycles_max = cycles; }
    const bool late = (Cy_HPPASS_SAR_Result_GetInterruptStatus() & CY_HPPASS_INTR_SAR_RESULT_GROUP_0) != 0u;
    if ((cycles > ISR_OVERRUN_CYCLES || late) && t->isr_count > ISR_WARMUP_COUNT)
    {
        ++t->isr_overruns;
        if (++s_overrun_cnt >= 3u && t->state == DRIVE_RUN) { trip(DRIVE_FAULT_ISR_OVERRUN); }
    }
    else
    {
        s_overrun_cnt = 0u;
    }
}

/* ------------------------------------------------------------------------------------------------ */

static void reset_run_state(void)
{
    cc_reset(&s_cc);
    s_id_ref = 0.0f;
    s_iq_ref = 0.0f;
    s_v_alpha = 0.0f;
    s_v_beta = 0.0f;
    s_freq_hz = 0.0f;
    s_phase = foc_phase_from_turns(g_drive_cmd.theta_e_turns);
    s_vbus_cnt = s_cm_cnt = s_track_cnt = s_polarity_cnt = 0u;
}

static void load_defaults(void)
{
    drive_params_t *p = &g_drive_params;
    p->r_ohm = 1.5f;
    p->l_henry = 2.5e-3f;
    p->psi_vs_per_rad = 0.005f;
    p->pole_pairs = 50.0f;
    p->bandwidth_hz = 1000.0f;
    p->ki = 0.0f;
    p->i_slew_a_per_s = 5000.0f;
    p->freq_slew_hz_per_s = 500.0f;
    p->v_slew_v_per_s = 2000.0f;
    p->i_limit_a = 0.5f;
    p->i_leg_trip_a = 2.0f;
    p->i_cm_trip_a = 0.3f;
    p->vbus_min_v = 8.0f;
    p->vbus_max_v = 30.0f;
    p->precharge_ms = 2.0f;
    for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
    {
        p->i_amps_per_count[k] = ISENSE_AMPS_PER_COUNT_DEFAULT;
        p->i_sign[k] = 1.0f;
    }
}

static void apply_params_if_changed(void)
{
    const drive_params_t *p = &g_drive_params;
    const float snap[6] = { p->r_ohm, p->l_henry, p->psi_vs_per_rad, p->bandwidth_hz, p->ki, 0.0f };
    if (memcmp(snap, s_param_snapshot, sizeof snap) != 0)
    {
        const uint32_t irq = Cy_SysLib_EnterCriticalSection();
        cc_configure(&s_cc, p->r_ohm, p->l_henry, p->psi_vs_per_rad, p->bandwidth_hz, p->ki, PWM_TS_S);
        memcpy(s_param_snapshot, snap, sizeof snap);
        Cy_SysLib_ExitCriticalSection(irq);
    }
}

void drive_init(void)
{
    /* cycle counter for execution time measurement */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    foc_init();
    memset(&g_drive_cmd, 0, sizeof g_drive_cmd);
    g_drive_cmd.mode = DRIVE_MODE_CURRENT_HOLD;
    memset((void *)&g_drive, 0, sizeof g_drive);
    load_defaults();
    s_param_snapshot[0] = -1.0f;                    /* force the first configure */
    apply_params_if_changed();
    reset_run_state();
    pwm_outputs_disconnect();

    g_drive.state = DRIVE_OFF;
    pwm_init();

    /* control interrupt: group 0 of the SAR sequencer done */
    Cy_HPPASS_SAR_Result_ClearInterrupt(CY_HPPASS_INTR_SAR_RESULT_GROUP_0);
    Cy_HPPASS_SAR_Result_SetInterruptMask(CY_HPPASS_INTR_SAR_RESULT_GROUP_0);
    const cy_stc_sysint_t irq_cfg = { .intrSrc = ADC_IRQ, .intrPriority = ADC_IRQ_PRIORITY };
    (void)Cy_SysInt_Init(&irq_cfg, &drive_isr);
    NVIC_ClearPendingIRQ(ADC_IRQ);
    NVIC_EnableIRQ(ADC_IRQ);
}

void drive_poll(void)
{
    apply_params_if_changed();

    const drive_cmd_t *c = &g_drive_cmd;
    const bool enable_rising = c->enable && !s_prev_enable;
    const bool clear_rising = c->clear_fault && !s_prev_clear;
    s_prev_enable = c->enable;
    s_prev_clear = c->clear_fault;

    switch (g_drive.state)
    {
    case DRIVE_OFF:
        if (enable_rising)
        {
            /* an enable request is only honoured on a rising edge, and only if everything checks out;
             * a blocked request is not retried by itself, so the drive never starts unexpectedly later */
            uint32_t reason = 0u;
            bool offsets_ok = g_drive.offsets_valid;
            for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
            {
                if (fabsf(g_drive.offset_counts[k] - OFFSET_MID_COUNTS) > OFFSET_TOLERANCE_COUNTS) { reason = DRIVE_FAULT_OFFSET; }
            }
            if (!offsets_ok && reason == 0u) { reason = DRIVE_FAULT_OFFSET; }
            if (!params_valid(&g_drive_params)) { reason = DRIVE_FAULT_PARAMS; }
            if (g_drive.vbus_v < g_drive_params.vbus_min_v) { reason = DRIVE_FAULT_VBUS_LOW; }
            if (g_drive.vbus_v > g_drive_params.vbus_max_v) { reason = DRIVE_FAULT_VBUS_HIGH; }
            g_drive.block_reason = reason;
            if (reason == 0u)
            {
                const uint32_t irq = Cy_SysLib_EnterCriticalSection();
                if (g_drive.state == DRIVE_OFF)
                {
                    pwm_precharge_begin();
                    g_drive.state = DRIVE_PRECHARGE;
                    s_precharge_start_ms = motion_clock_millis();
                }
                Cy_SysLib_ExitCriticalSection(irq);
            }
        }
        break;

    case DRIVE_PRECHARGE:
        if (!c->enable)
        {
            const uint32_t irq = Cy_SysLib_EnterCriticalSection();
            if (g_drive.state == DRIVE_PRECHARGE)
            {
                pwm_outputs_disconnect();
                g_drive.state = DRIVE_OFF;
            }
            Cy_SysLib_ExitCriticalSection(irq);
        }
        else if ((float)(motion_clock_millis() - s_precharge_start_ms) >= g_drive_params.precharge_ms)
        {
            const uint32_t irq = Cy_SysLib_EnterCriticalSection();
            if (g_drive.state == DRIVE_PRECHARGE)       /* a fault may have tripped meanwhile */
            {
                reset_run_state();
                pwm_outputs_connect();
                g_drive.state = DRIVE_RUN;
            }
            Cy_SysLib_ExitCriticalSection(irq);
        }
        break;

    case DRIVE_RUN:
        if (!c->enable)
        {
            const uint32_t irq = Cy_SysLib_EnterCriticalSection();
            if (g_drive.state == DRIVE_RUN)
            {
                pwm_outputs_disconnect();
                g_drive.state = DRIVE_OFF;
            }
            Cy_SysLib_ExitCriticalSection(irq);
        }
        break;

    case DRIVE_FAULT:
    default:
        if (clear_rising && !c->enable)
        {
            const uint32_t irq = Cy_SysLib_EnterCriticalSection();
            g_drive.faults = 0u;
            g_drive.block_reason = 0u;
            g_drive.state = DRIVE_OFF;
            Cy_SysLib_ExitCriticalSection(irq);
        }
        break;
    }
}
