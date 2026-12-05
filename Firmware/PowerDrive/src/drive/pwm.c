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

/* Winding 2 (legs C and D) is interleaved with winding 1 by half a PWM period. A carrier shifted by half a period is
 * the same as swapping a leg's roles: its high-side pin is driven by the counter's COMPLEMENTARY output (see the pin
 * routing in design.modus) and the compare is mirrored (duty 1 - d). The high-side pulse is then centred on the
 * carrier valley instead of the peak, with no extra counter and no drift between the windings. */
static const bool k_interleaved[DRIVE_NUM_LEGS] = { false, false, true, true };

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

    /* ADC trigger counter: free running at the PWM period and reloaded by leg A, so the sampling instant
     * stays locked to the PWM. */
    if (Cy_TCPWM_PWM_Init(ADC_TRIGGER_HW, ADC_TRIGGER_NUM, &ADC_TRIGGER_config) != CY_TCPWM_SUCCESS)
    {
        CY_ASSERT(0);
    }
    Cy_TCPWM_PWM_Enable(ADC_TRIGGER_HW, ADC_TRIGGER_NUM);

    /* Master sync counter: its period event reloads all four leg counters, so their carriers are phase-locked
     * with identical latency. Without this the legs would be started by four consecutive register writes and keep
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
    Cy_TCPWM_TriggerStart_Single(ADC_TRIGGER_HW, ADC_TRIGGER_NUM);
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)       /* leg A first: it reloads the trigger counter */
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

void pwm_set_duty(const float duty[DRIVE_NUM_LEGS])
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        float d = duty[i];
        if (d < PWM_DUTY_MIN) { d = PWM_DUTY_MIN; }
        if (d > PWM_DUTY_MAX) { d = PWM_DUTY_MAX; }

        /* centre aligned: the high-side pulse width is 2*(PERIOD - CC0), so CC0 = PERIOD*(1 - duty).
         * The registers carry 6 extra HRPWM bits, which this value fills (resolution 1/64 clock = 87 ps). */
        const float d_counter = k_interleaved[i] ? (1.0f - d) : d;   /* duty of the counter's own output */
        const uint32_t cc0 = (uint32_t)((1.0f - d_counter) * (float)s_period_reg[i] + 0.5f);
        Cy_TCPWM_PWM_SetCompare0BufVal(k_legs[i].hw, k_legs[i].num, cc0);

        /* On this TCPWM the buffered compare is only copied into the active register at the next terminal
         * count after a swap has been requested; auto-reload alone does not do it (found on the bench: the
         * buffer held the new duty while the active compare stayed at its start-up value). A software swap
         * command arms it every time. */
        Cy_TCPWM_TriggerCaptureOrSwap_Single(k_legs[i].hw, k_legs[i].num);
    }
}

void pwm_set_adc_trigger_offset(uint32_t clocks)
{
    Cy_TCPWM_PWM_SetCompare0Val(ADC_TRIGGER_HW, ADC_TRIGGER_NUM, clocks);
}
