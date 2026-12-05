/*
 * drive.c - see drive.h
 */
#include "drive.h"

#include <math.h>
#include <string.h>

#include "cy_pdl.h"
#include "cybsp.h"

#include "../board/motion_clock.h"
#include "../board/xdp720.h"
#include "current_ctrl.h"
#include "foc_math.h"
#include "pwm.h"

/* Four fast interrupts, one per ADC group (each group is triggered by the CC1 match of one leg, see design.modus):
 *   group 0  winding 1, before the valley of leg A (also converts VBUS)     group 3  winding 1, before the peak of leg B
 *   group 4  winding 2, before the valley of leg C                          group 5  winding 2, before the peak of leg D
 * Each runs the tiny per-winding current loop. The slow loop (field-oriented control, protection) is a software
 * interrupt pended once per period from group 0's interrupt; group 7 is unused, so its line is free for that. */
#define ADC_IRQ_W1_VALLEY       pass_interrupt_sar_entry_done_0_IRQn
#define ADC_IRQ_W1_PEAK         pass_interrupt_sar_entry_done_3_IRQn
#define ADC_IRQ_W2_VALLEY       pass_interrupt_sar_entry_done_4_IRQn
#define ADC_IRQ_W2_PEAK         pass_interrupt_sar_entry_done_5_IRQn
#define FAST_IRQ_PRIORITY       1u              /* above CAN (2) and everything else */
#define SLOW_IRQ                pass_interrupt_sar_entry_done_7_IRQn
#define SLOW_IRQ_PRIORITY       2u

/* hard limits that no parameter may exceed: the phase FETs are 40 V parts */
#define VBUS_ABS_MAX_V          36.0f

/* current sensor offset: zero field gives mid-supply, so the raw offset must be close to half scale */
#define OFFSET_MID_COUNTS       2048.0f
#define OFFSET_TOLERANCE_COUNTS 400.0f
#define OFFSET_EMA_FACTOR       (1.0f / 1024.0f)    /* per main-loop pass */
#define OFFSET_VALID_SAMPLES    2048u           /* main-loop passes */

/* protection debounce, in control periods */
#define DEBOUNCE_VBUS           20u
#define DEBOUNCE_COMMON_MODE    10u
#define DEBOUNCE_TRACKING       300u            /* 3 ms */
#define DEBOUNCE_POLARITY       500u            /* 5 ms */

#define SLOW_OVERRUN_LIMIT      3u              /* slow loop still running when the next period's request arrives */

#define TWO_PI_F                6.28318530717958647692f

drive_cmd_t       g_drive_cmd;
drive_params_t    g_drive_params;
drive_telemetry_t g_drive;

static current_ctrl_t s_cc;
static float          s_offset[DRIVE_NUM_LEGS];     /* counts; estimated by the main loop, used by the fast loops */
static uint32_t       s_offset_samples;

/* what the fast loops hand to the slow loop (telemetry is not stored: PowerScope reads the ADC and compare registers itself) */
static volatile float    s_iw[2], s_icm[2];         /* winding and common-mode current, A */

/* What the slow loop hands to the fast per-winding loops */
typedef struct
{
    volatile float i_ref[2];        /* A, per winding */
    volatile float v_ff[2];         /* V, feed-forward voltage per winding */
    volatile float kp;              /* V/A */
    volatile float v_limit;         /* V, per winding */
    volatile float inv2vbus;        /* 0.5 / Vbus: duty = 0.5 + v * inv2vbus */
    volatile bool  run;             /* the fast loops drive the PWM only while this is set */
    volatile bool  sat;             /* a fast loop hit its voltage limit since the slow loop last looked */
} fast_ctrl_t;
static fast_ctrl_t s_fast;

static const uint8_t k_adc_chan[DRIVE_NUM_LEGS] =
{
    ADC_SAMP_IPHSA_CHAN_IDX, ADC_SAMP_IPHSB_CHAN_IDX, ADC_SAMP_IPHSC_CHAN_IDX, ADC_SAMP_IPHSD_CHAN_IDX,
};

static float    s_id_ref, s_iq_ref;         /* slewed references */
static float    s_v_alpha, s_v_beta;        /* slewed voltages (voltage mode) */
static float    s_freq_hz;                  /* slewed electrical frequency */
static uint32_t s_phase;

static uint32_t s_vbus_cnt, s_cm_cnt, s_track_cnt, s_polarity_cnt, s_slow_overrun_cnt;
static bool     s_open_loop_irqs;           /* the group 3, 4, 5 interrupts are disabled (open-loop mode) */
static const IRQn_Type k_extra_irq[3] = { ADC_IRQ_W1_PEAK, ADC_IRQ_W2_VALLEY, ADC_IRQ_W2_PEAK };
static const uint32_t  k_extra_mask[3] = { CY_HPPASS_INTR_SAR_RESULT_GROUP_3, CY_HPPASS_INTR_SAR_RESULT_GROUP_4, CY_HPPASS_INTR_SAR_RESULT_GROUP_5 };
static float    s_loop_khz;
static bool     s_neutral_done;             /* compares were set to 50 % since the drive left RUN */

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
    if (g_drive_cmd.mode == DRIVE_MODE_OPEN_LOOP && flags != DRIVE_FAULT_ESTOP)
    {
        return;         /* open-loop bring-up mode: no protection, only the emergency stop works */
    }
    s_fast.run = false;
    pwm_outputs_disconnect();
    g_drive.faults |= flags;
    g_drive.state = DRIVE_FAULT;
}

void drive_emergency_stop(void)
{
    trip(DRIVE_FAULT_ESTOP);
}

/* The input eFuse feeds the DC link. With one fitted, the drive only runs while it reports power good; PWRGD also
 * drops on any eFuse fault, which is why the pin is enough here (the cause is in jl_efuse_faults). On a bare kit
 * without the part nothing is required. */
static bool efuse_power_lost(void)
{
    return xdp720_present() && !xdp720_power_good();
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
/* Fast loop: runs once per ADC group, i.e. four times per PWM period, two per winding. Reads the two leg currents
 * of its winding, checks them against the trip level, and (while the slow loop has set `run`) applies
 *     v = v_ff + Kp * (i_ref - i)       duty_X = 0.5 + v / (2 Vbus)       duty_Y = 1 - duty_X
 * to the two legs. The reference, the feed-forward and 1/(2 Vbus) come from the slow loop. */

static inline void fast_winding(unsigned w)
{
    const drive_params_t *p = &g_drive_params;
    const unsigned lx = 2u * w;
    const unsigned ly = lx + 1u;

    const float ix = p->i_sign[lx] * ((float)adc_read(k_adc_chan[lx]) - s_offset[lx]) * p->i_amps_per_count[lx];
    const float iy = p->i_sign[ly] * ((float)adc_read(k_adc_chan[ly]) - s_offset[ly]) * p->i_amps_per_count[ly];
    const float i_w = 0.5f * (ix - iy);
    s_iw[w] = i_w;
    s_icm[w] = 0.5f * (ix + iy);

    const uint32_t state = g_drive.state;
    if (state == DRIVE_PRECHARGE || state == DRIVE_RUN)
    {
        if (fabsf(ix) > p->i_leg_trip_a || fabsf(iy) > p->i_leg_trip_a)
        {
            trip(DRIVE_FAULT_OVERCURRENT);
        }
    }

    if (s_fast.run)
    {
        bool sat = false;
        const float v = wc_step(s_fast.kp, s_fast.i_ref[w], i_w, s_fast.v_ff[w], s_fast.v_limit, &sat);
        const float dx = 0.5f + v * s_fast.inv2vbus;
        pwm_set_winding_duty(w, dx, 1.0f - dx);
        if (sat) { s_fast.sat = true; }
    }
}

static void isr_w1_valley(void)
{
    Cy_HPPASS_SAR_Result_ClearInterrupt(CY_HPPASS_INTR_SAR_RESULT_GROUP_0);
    fast_winding(0u);
    NVIC_SetPendingIRQ(SLOW_IRQ);           /* once per period */
}

static void isr_w1_peak(void)
{
    Cy_HPPASS_SAR_Result_ClearInterrupt(CY_HPPASS_INTR_SAR_RESULT_GROUP_3);
    fast_winding(0u);
}

static void isr_w2_valley(void)
{
    Cy_HPPASS_SAR_Result_ClearInterrupt(CY_HPPASS_INTR_SAR_RESULT_GROUP_4);
    fast_winding(1u);
}

static void isr_w2_peak(void)
{
    Cy_HPPASS_SAR_Result_ClearInterrupt(CY_HPPASS_INTR_SAR_RESULT_GROUP_5);
    fast_winding(1u);
}

/* ------------------------------------------------------------------------------------------------ */
/* Slow loop: once per PWM period, below the fast interrupts in priority. Protection that needs a debounce, the
 * references and the field-oriented transforms. */

static void slow_isr(void)
{
    drive_telemetry_t *t = &g_drive;
    const drive_params_t *p = &g_drive_params;
    const drive_cmd_t *cmd = &g_drive_cmd;
    const uint32_t state = t->state;

    /* Open loop needs no per-winding interrupts: only the group 0 interrupt (once per period, it also pends this loop) stays
     * enabled. The other three groups still convert, so their results are there to be read. */
    const bool open_loop = (cmd->mode == DRIVE_MODE_OPEN_LOOP);
    if (open_loop != s_open_loop_irqs)
    {
        s_open_loop_irqs = open_loop;
        for (unsigned k = 0; k < 3u; ++k)
        {
            if (open_loop)
            {
                NVIC_DisableIRQ(k_extra_irq[k]);
            }
            else
            {
                Cy_HPPASS_SAR_Result_ClearInterrupt(k_extra_mask[k]);
                NVIC_ClearPendingIRQ(k_extra_irq[k]);
                NVIC_EnableIRQ(k_extra_irq[k]);
            }
        }
    }
    const float i_w1 = s_iw[0];
    const float i_w2 = s_iw[1];             /* open loop: not updated (no winding 2 interrupt), and not used there */
    const float vbus = drive_vbus();

    /* ---- protection (only while the gates are driven; per-leg overcurrent is in the fast loop) ---- */
    const bool driven = (state == DRIVE_PRECHARGE || state == DRIVE_RUN) && cmd->mode != DRIVE_MODE_OPEN_LOOP;
    if (driven)
    {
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
            if (fabsf(s_icm[0]) > p->i_cm_trip_a || fabsf(s_icm[1]) > p->i_cm_trip_a)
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
    float v_alpha = 0.0f;
    float v_beta = 0.0f;
    float id = 0.0f;
    float iq = 0.0f;
    bool sat = false;

    if (t->state == DRIVE_RUN)
    {
        const float vbus_div = (vbus > 1.0f) ? vbus : 1.0f;
        const float v_limit = vbus_div * (PWM_DUTY_MAX - PWM_DUTY_MIN) * 0.98f;     /* per winding: a differential bridge */
        const uint32_t mode = cmd->mode;
        float i_ref[2] = { 0.0f, 0.0f };
        float v_ff[2];
        float kp = 0.0f;

        if (mode == DRIVE_MODE_OPEN_LOOP)
        {
            /* straight from the command, unslewed: duty = 0.5 + 0.5*m*sin, written here, once per period (no fast loops) */
            s_freq_hz = cmd->ol_freq_hz;
            s_phase += foc_phase_step(s_freq_hz, PWM_TS_S);
            float sn, cs;
            foc_sincos(s_phase + foc_phase_from_turns(cmd->ol_offset_turns), &sn, &cs);
            const float m = cmd->ol_mod;
            v_alpha = m * sn;
            v_beta = m * cs;
            v_ff[0] = v_alpha;
            v_ff[1] = v_beta;
            cc_reset(&s_cc);
        }
        else if (mode == DRIVE_MODE_VOLTAGE)
        {
            const float step = p->v_slew_v_per_s * PWM_TS_S;
            s_v_alpha = slew(s_v_alpha, clampf(cmd->v_alpha_ref, -v_limit, v_limit), step);
            s_v_beta = slew(s_v_beta, clampf(cmd->v_beta_ref, -v_limit, v_limit), step);
            v_alpha = s_v_alpha;
            v_beta = s_v_beta;
            v_ff[0] = v_alpha;                  /* open loop: the fast loops just apply it (kp = 0) */
            v_ff[1] = v_beta;
            id = i_w1;                          /* no rotating frame here: report the winding currents */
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

            /* outer loop: references and model feed-forward per winding */
            s_cc.saturated = s_fast.sat;
            sat = s_fast.sat;
            s_fast.sat = false;
            cc_input_t in;
            in.id_ref = s_id_ref;
            in.iq_ref = s_iq_ref;
            in.id = id;
            in.iq = iq;
            in.omega_e = TWO_PI_F * s_freq_hz;
            in.sin_e = sn;
            in.cos_e = cs;
            in.v_limit = v_limit;
            cc_output_t out;
            cc_step(&s_cc, &in, &out);
            kp = s_cc.kp;
            i_ref[0] = out.i_ref[0];
            i_ref[1] = out.i_ref[1];
            v_ff[0] = out.v_ff[0];
            v_ff[1] = out.v_ff[1];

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

        if (mode == DRIVE_MODE_OPEN_LOOP)
        {
            s_fast.run = false;
            const float dx1 = 0.5f + 0.5f * v_alpha;
            const float dx2 = 0.5f + 0.5f * v_beta;
            pwm_set_winding_duty(0u, dx1, 1.0f - dx1);
            pwm_set_winding_duty(1u, dx2, 1.0f - dx2);
            s_neutral_done = false;
        }
        else
        {
        /* hand over to the fast loops (they run as soon as `run` is set) */
        s_fast.i_ref[0] = i_ref[0];
        s_fast.i_ref[1] = i_ref[1];
        s_fast.v_ff[0] = v_ff[0];
        s_fast.v_ff[1] = v_ff[1];
        s_fast.kp = kp;
        s_fast.v_limit = v_limit;
        s_fast.inv2vbus = 0.5f / vbus_div;
        if (t->state == DRIVE_RUN)              /* a trip above must not be undone */
        {
            s_fast.run = true;
        }
        s_neutral_done = false;
        }
    }
    else
    {
        s_fast.run = false;
        if (!s_neutral_done)
        {
            const float neutral[DRIVE_NUM_LEGS] = { 0.5f, 0.5f, 0.5f, 0.5f };
            pwm_set_duty(neutral);
            s_neutral_done = true;
        }
    }

    /* ---- the control state PowerScope shows (everything else it shows it derives itself) ---- */
    t->id = id;
    t->iq = iq;
    t->id_ref = s_id_ref;
    t->iq_ref = s_iq_ref;
    ++t->isr_count;

    /* a new period's request already pending means this run took longer than a period */
    if (NVIC_GetPendingIRQ(SLOW_IRQ) != 0u)
    {
        ++t->isr_overruns;
        if (++s_slow_overrun_cnt >= SLOW_OVERRUN_LIMIT && t->state == DRIVE_RUN) { trip(DRIVE_FAULT_ISR_OVERRUN); }
    }
    else
    {
        s_slow_overrun_cnt = 0u;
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
    s_fast.run = false;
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

    memset((void *)&s_fast, 0, sizeof s_fast);
    s_neutral_done = false;

    /* the four fast interrupts: one per ADC group, each triggered by one leg's CC1 match */
    const uint32_t groups = CY_HPPASS_INTR_SAR_RESULT_GROUP_0 | CY_HPPASS_INTR_SAR_RESULT_GROUP_3
                          | CY_HPPASS_INTR_SAR_RESULT_GROUP_4 | CY_HPPASS_INTR_SAR_RESULT_GROUP_5;
    Cy_HPPASS_SAR_Result_ClearInterrupt(groups);
    Cy_HPPASS_SAR_Result_SetInterruptMask(groups);
    static const struct { IRQn_Type irq; cy_israddress isr; } k_fast[] =
    {
        { ADC_IRQ_W1_VALLEY, &isr_w1_valley }, { ADC_IRQ_W1_PEAK, &isr_w1_peak },
        { ADC_IRQ_W2_VALLEY, &isr_w2_valley }, { ADC_IRQ_W2_PEAK, &isr_w2_peak },
    };
    for (unsigned k = 0; k < sizeof k_fast / sizeof k_fast[0]; ++k)
    {
        const cy_stc_sysint_t cfg = { .intrSrc = k_fast[k].irq, .intrPriority = FAST_IRQ_PRIORITY };
        (void)Cy_SysInt_Init(&cfg, k_fast[k].isr);
        NVIC_ClearPendingIRQ(k_fast[k].irq);
        NVIC_EnableIRQ(k_fast[k].irq);
    }
    const cy_stc_sysint_t slow_cfg = { .intrSrc = SLOW_IRQ, .intrPriority = SLOW_IRQ_PRIORITY };
    (void)Cy_SysInt_Init(&slow_cfg, &slow_isr);
    NVIC_ClearPendingIRQ(SLOW_IRQ);
    NVIC_EnableIRQ(SLOW_IRQ);
}

volatile bool     jl_enable, jl_clear_fault;
volatile uint32_t jl_mode = DRIVE_MODE_CURRENT_HOLD;
volatile float    jl_ol_mod, jl_ol_freq_hz, jl_ol_offset_turns;
volatile float    jl_id_ref, jl_iq_ref, jl_freq_e_hz, jl_theta_e_turns, jl_v_alpha_ref, jl_v_beta_ref;
volatile uint32_t jl_state, jl_faults, jl_block_reason;
volatile float    jl_i_w1, jl_i_w2, jl_vbus_v, jl_loop_khz;
volatile uint32_t jl_period_count, jl_overruns, jl_efuse_faults;

/* Live measurements for telemetry. They read the ADC result registers and the PWM compare registers directly, so the control
 * interrupts store nothing for them; PowerScope (lowest priority) and the debug mirrors call these. */
float drive_leg_current(unsigned leg)
{
    const drive_params_t *p = &g_drive_params;
    return p->i_sign[leg] * ((float)adc_read(k_adc_chan[leg]) - s_offset[leg]) * p->i_amps_per_count[leg];
}

float drive_winding_current(unsigned w)
{
    return 0.5f * (drive_leg_current(2u * w) - drive_leg_current(2u * w + 1u));
}

float drive_common_mode_current(unsigned w)
{
    return 0.5f * (drive_leg_current(2u * w) + drive_leg_current(2u * w + 1u));
}

float drive_vbus(void)
{
    return (float)adc_read(ADC_SAMP_VBUS_CHAN_IDX) * VBUS_V_PER_COUNT;
}

float drive_winding_modulation(unsigned w)
{
    return pwm_get_duty(2u * w) - pwm_get_duty(2u * w + 1u);       /* dx - dy = 2 * (dx - 0.5) */
}

float drive_phase_turns(void)
{
    uint32_t phase = s_phase;
    if (g_drive_cmd.mode == DRIVE_MODE_OPEN_LOOP)
    {
        phase += foc_phase_from_turns(g_drive_cmd.ol_offset_turns);
    }
    return (float)(phase >> 8) * (1.0f / 16777216.0f);
}

float drive_loop_khz(void)
{
    return s_loop_khz;
}

/* Sensor offsets: estimated while the gates are off, from the ADC results directly. Main loop: the filter runs once per
 * pass (time constant follows the loop rate, roughly 10..30 ms), plenty for a value that only matters with the gates off. */
static void track_offsets(void)
{
    const uint32_t state = g_drive.state;
    if (state == DRIVE_OFF || state == DRIVE_FAULT)
    {
        for (unsigned l = 0; l < DRIVE_NUM_LEGS; ++l)
        {
            const float raw = (float)adc_read(k_adc_chan[l]);
            s_offset[l] = (s_offset_samples == 0u) ? raw : s_offset[l] + (raw - s_offset[l]) * OFFSET_EMA_FACTOR;
        }
        if (s_offset_samples < OFFSET_VALID_SAMPLES) { ++s_offset_samples; }
        g_drive.offsets_valid = (s_offset_samples >= OFFSET_VALID_SAMPLES);
    }
}

/* main loop passes per millisecond, a coarse indication of how much time the control interrupts leave: it drops as they take more */
static void update_loop_rate(void)
{
    static uint32_t passes, last_ms;
    ++passes;
    const uint32_t now = motion_clock_millis();
    if (now - last_ms >= 10u)
    {
        s_loop_khz = (float)passes / (float)(now - last_ms);
        passes = 0u;
        last_ms = now;
    }
}

static void jl_sync(void)
{
    drive_cmd_t *c = &g_drive_cmd;
    c->enable = jl_enable;
    c->clear_fault = jl_clear_fault;
    c->mode = jl_mode;
    c->ol_mod = jl_ol_mod;
    c->ol_freq_hz = jl_ol_freq_hz;
    c->ol_offset_turns = jl_ol_offset_turns;
    c->id_ref = jl_id_ref;
    c->iq_ref = jl_iq_ref;
    c->freq_e_hz = jl_freq_e_hz;
    c->theta_e_turns = jl_theta_e_turns;
    c->v_alpha_ref = jl_v_alpha_ref;
    c->v_beta_ref = jl_v_beta_ref;

    jl_state = g_drive.state;
    jl_faults = g_drive.faults;
    jl_block_reason = g_drive.block_reason;
    jl_i_w1 = drive_winding_current(0u);
    jl_i_w2 = drive_winding_current(1u);
    jl_vbus_v = drive_vbus();
    jl_loop_khz = s_loop_khz;
    jl_period_count = g_drive.isr_count;
    jl_overruns = g_drive.isr_overruns;
    jl_efuse_faults = xdp720_telemetry()->faults;
}

void drive_poll(void)
{
    track_offsets();
    update_loop_rate();
    jl_sync();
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
            const bool open_loop = (c->mode == DRIVE_MODE_OPEN_LOOP);     /* bring-up: no checks */
            bool offsets_ok = g_drive.offsets_valid;
            for (unsigned k = 0; k < DRIVE_NUM_LEGS; ++k)
            {
                if (fabsf(s_offset[k] - OFFSET_MID_COUNTS) > OFFSET_TOLERANCE_COUNTS) { reason = DRIVE_FAULT_OFFSET; break; }
            }
            if (!offsets_ok && reason == 0u) { reason = DRIVE_FAULT_OFFSET; }
            if (reason == 0u && !params_valid(&g_drive_params)) { reason = DRIVE_FAULT_PARAMS; }
            if (reason == 0u && drive_vbus() < g_drive_params.vbus_min_v) { reason = DRIVE_FAULT_VBUS_LOW; }
            if (reason == 0u && drive_vbus() > g_drive_params.vbus_max_v) { reason = DRIVE_FAULT_VBUS_HIGH; }
            if (reason == 0u && efuse_power_lost()) { reason = DRIVE_FAULT_EFUSE; }
            if (open_loop) { reason = 0u; }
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
        if (efuse_power_lost())
        {
            const uint32_t irq = Cy_SysLib_EnterCriticalSection();
            trip(DRIVE_FAULT_EFUSE);
            Cy_SysLib_ExitCriticalSection(irq);
        }
        else if (!c->enable)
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
        if (efuse_power_lost())
        {
            const uint32_t irq = Cy_SysLib_EnterCriticalSection();
            trip(DRIVE_FAULT_EFUSE);
            Cy_SysLib_ExitCriticalSection(irq);
        }
        else if (!c->enable)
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
