/*
 * pwm.c - see pwm.h
 */
#include "pwm.h"

#include "cy_pdl.h"
#include "cybsp.h"

typedef struct
{
    TCPWM_Type                       *hw;
    uint32_t                          num;
    const cy_stc_tcpwm_pwm_config_t  *config;
    GPIO_PRT_Type                    *hs_port;
    uint8_t                           hs_pin;
    en_hsiom_sel_t                    hs_hsiom;
    GPIO_PRT_Type                    *ls_port;
    uint8_t                           ls_pin;
    en_hsiom_sel_t                    ls_hsiom;
} leg_t;

#define LEG(name) \
    { name##_HW, name##_NUM, &name##_config, 0, 0, 0, 0, 0, 0 }

static const leg_t k_legs[DRIVE_NUM_LEGS] =
{
    { PWM_PHASE_A_HW, PWM_PHASE_A_NUM, &PWM_PHASE_A_config,
      PIN_PWM_A_HS_PORT, PIN_PWM_A_HS_NUM, PIN_PWM_A_HS_HSIOM, PIN_PWM_A_LS_PORT, PIN_PWM_A_LS_NUM, PIN_PWM_A_LS_HSIOM },
    { PWM_PHASE_B_HW, PWM_PHASE_B_NUM, &PWM_PHASE_B_config,
      PIN_PWM_B_HS_PORT, PIN_PWM_B_HS_NUM, PIN_PWM_B_HS_HSIOM, PIN_PWM_B_LS_PORT, PIN_PWM_B_LS_NUM, PIN_PWM_B_LS_HSIOM },
    { PWM_PHASE_C_HW, PWM_PHASE_C_NUM, &PWM_PHASE_C_config,
      PIN_PWM_C_HS_PORT, PIN_PWM_C_HS_NUM, PIN_PWM_C_HS_HSIOM, PIN_PWM_C_LS_PORT, PIN_PWM_C_LS_NUM, PIN_PWM_C_LS_HSIOM },
    { PWM_PHASE_D_HW, PWM_PHASE_D_NUM, &PWM_PHASE_D_config,
      PIN_PWM_D_HS_PORT, PIN_PWM_D_HS_NUM, PIN_PWM_D_HS_HSIOM, PIN_PWM_D_LS_PORT, PIN_PWM_D_LS_NUM, PIN_PWM_D_LS_HSIOM },
};

/* Winding 2 (legs C and D) is interleaved with winding 1 (legs A and B) by a QUARTER period (90 degrees of the carrier).
 * Why not half a period: with mirrored duty on a shared carrier, the DC-link current of one bridge flows in two pulses per
 * period, centred a quarter period either side of the carrier peak. A half-period shift puts the second bridge's pulses
 * exactly on top of the first one's; a quarter-period shift spreads the four pulses evenly (ripple at 4x the PWM frequency).
 * The shift comes from the master sync counter: its period event reloads legs A, B, and its compare-0 match, a quarter period
 * later, reloads legs C, D (see design.modus). All counters share one clock, so the offset cannot drift. */

static volatile bool s_connected;

/* period register value of each leg (clocks << HRPWM bits); duty is computed relative to it */
static uint32_t s_period_reg[DRIVE_NUM_LEGS] = { PWM_PERIOD_REG, PWM_PERIOD_REG, PWM_PERIOD_REG, PWM_PERIOD_REG };

/* ---- pin multiplexing ---- */

void pwm_outputs_disconnect(void)
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        const leg_t *l = &k_legs[i];
        Cy_GPIO_Clr(l->hs_port, l->hs_pin);                 /* output data low first ... */
        Cy_GPIO_Clr(l->ls_port, l->ls_pin);
        Cy_GPIO_SetHSIOM(l->hs_port, l->hs_pin, HSIOM_SEL_GPIO);    /* ... then take the pin from the PWM */
        Cy_GPIO_SetHSIOM(l->ls_port, l->ls_pin, HSIOM_SEL_GPIO);
    }
    s_connected = false;
}

void pwm_precharge_begin(void)
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        const leg_t *l = &k_legs[i];
        Cy_GPIO_Clr(l->hs_port, l->hs_pin);
        Cy_GPIO_Set(l->ls_port, l->ls_pin);
        Cy_GPIO_SetHSIOM(l->hs_port, l->hs_pin, HSIOM_SEL_GPIO);
        Cy_GPIO_SetHSIOM(l->ls_port, l->ls_pin, HSIOM_SEL_GPIO);
    }
    s_connected = false;
}

void pwm_outputs_connect(void)
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        const leg_t *l = &k_legs[i];
        Cy_GPIO_SetHSIOM(l->hs_port, l->hs_pin, l->hs_hsiom);
        Cy_GPIO_SetHSIOM(l->ls_port, l->ls_pin, l->ls_hsiom);
    }
    s_connected = true;
}

bool pwm_outputs_connected(void)
{
    return s_connected;
}

/* ---- counters ---- */

static void start_all(const uint32_t half_period_clocks[DRIVE_NUM_LEGS])
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        const leg_t *l = &k_legs[i];
        cy_stc_tcpwm_pwm_config_t cfg = *l->config;
        if (half_period_clocks != NULL)
        {
            cfg.reloadInputMode = 0x7U & 0x3U;      /* reload input disabled (as the generated code writes it): legs with
                                                 * different periods cannot share the sync */
            s_period_reg[i] = half_period_clocks[i] << PWM_HR_BITS;
            cfg.period0 = s_period_reg[i];
            cfg.period1 = s_period_reg[i];
            cfg.compare0 = s_period_reg[i] / 2u;        /* start at 50 % of the leg's own period */
            cfg.compare1 = s_period_reg[i] / 2u;
            cfg.compare2 = s_period_reg[i] / 2u;
            cfg.compare3 = s_period_reg[i] / 2u;
        }
        if (Cy_TCPWM_PWM_Init(l->hw, l->num, &cfg) != CY_TCPWM_SUCCESS)
        {
            CY_ASSERT(0);
        }
        Cy_TCPWM_PWM_Enable(l->hw, l->num);
    }

    /* Master sync counter: its period event reloads legs A, B and its compare match (a quarter period later) reloads
     * legs C, D, so all four carriers are phase-locked with identical latency, winding 2 a quarter period behind. Without this the legs would be started by four consecutive register writes and keep
     * that skew (about 0.4 us per leg, measured) forever, which breaks the mirrored, nested pulse pattern of the two
     * legs of a winding and adds a spurious pulse per period. Skipped when each leg has its own period (bench). */
    const bool synchronised = (half_period_clocks == NULL);
    if (synchronised)
    {
        if (Cy_TCPWM_PWM_Init(PWM_SYNC_HW, PWM_SYNC_NUM, &PWM_SYNC_config) != CY_TCPWM_SUCCESS)
        {
            CY_ASSERT(0);
        }
        Cy_TCPWM_PWM_Enable(PWM_SYNC_HW, PWM_SYNC_NUM);
    }

    const uint32_t irq_state = Cy_SysLib_EnterCriticalSection();
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        Cy_TCPWM_TriggerStart_Single(k_legs[i].hw, k_legs[i].num);
    }
    if (synchronised)
    {
        Cy_TCPWM_TriggerStart_Single(PWM_SYNC_HW, PWM_SYNC_NUM);    /* first period event aligns the legs */
    }
    Cy_SysLib_ExitCriticalSection(irq_state);
}

void pwm_init(void)
{
    start_all(NULL);
}

void pwm_init_per_leg_period(const uint32_t half_period_clocks[DRIVE_NUM_LEGS])
{
    start_all(half_period_clocks);
}

static inline void set_leg(unsigned i, float d)
{
    if (d < PWM_DUTY_MIN) { d = PWM_DUTY_MIN; }
    if (d > PWM_DUTY_MAX) { d = PWM_DUTY_MAX; }

    /* centre aligned: the high-side pulse width is 2*(PERIOD - CC0), so CC0 = PERIOD*(1 - duty).
     * The registers carry 6 extra HRPWM bits, which this value fills (resolution 1/64 clock = 87 ps). */
    const uint32_t cc0 = (uint32_t)((1.0f - d) * (float)s_period_reg[i] + 0.5f);
    Cy_TCPWM_PWM_SetCompare0BufVal(k_legs[i].hw, k_legs[i].num, cc0);

    /* On this TCPWM the buffered compare is only copied into the active register at the next carrier extreme
     * (valley or peak, SwapUnderflowOverflow) after a swap has been requested; auto-reload alone does not do it
     * (found on the bench: the buffer held the new duty while the active compare stayed at its start-up value).
     * A software swap command arms it every time. */
    Cy_TCPWM_TriggerCaptureOrSwap_Single(k_legs[i].hw, k_legs[i].num);
}

float pwm_get_duty(unsigned leg)
{
    return 1.0f - (float)Cy_TCPWM_PWM_GetCompare0Val(k_legs[leg].hw, k_legs[leg].num) / (float)s_period_reg[leg];
}

void pwm_set_duty(const float duty[DRIVE_NUM_LEGS])
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        set_leg(i, duty[i]);
    }
}

void pwm_set_winding_duty(unsigned winding, float duty_hs_x, float duty_hs_y)
{
    set_leg(2u * winding, duty_hs_x);
    set_leg(2u * winding + 1u, duty_hs_y);
}

void pwm_set_adc_lead(unsigned winding, uint32_t valley_lead_clocks, uint32_t peak_lead_clocks)
{
    const unsigned x = 2u * winding;
    const unsigned y = x + 1u;
    /* the counter value equals the distance to the valley in clocks while counting down, so the valley trigger of
     * leg X (down slope only, see design.modus) fires valley_lead_clocks before the underflow; the peak trigger of
     * leg Y (up slope only) fires peak_lead_clocks before the overflow */
    Cy_TCPWM_PWM_SetCompare1Val(k_legs[x].hw, k_legs[x].num, valley_lead_clocks << PWM_HR_BITS);
    Cy_TCPWM_PWM_SetCompare1Val(k_legs[y].hw, k_legs[y].num, (PWM_HALF_PERIOD_CLOCKS - peak_lead_clocks) << PWM_HR_BITS);
}
