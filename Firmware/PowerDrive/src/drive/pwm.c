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

static volatile bool s_connected;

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

void pwm_init(void)
{
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)
    {
        const leg_t *l = &k_legs[i];
        if (Cy_TCPWM_PWM_Init(l->hw, l->num, l->config) != CY_TCPWM_SUCCESS)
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

    const uint32_t irq_state = Cy_SysLib_EnterCriticalSection();
    Cy_TCPWM_TriggerStart_Single(ADC_TRIGGER_HW, ADC_TRIGGER_NUM);
    for (unsigned i = 0; i < DRIVE_NUM_LEGS; ++i)       /* leg A first: it reloads the trigger counter */
    {
        Cy_TCPWM_TriggerStart_Single(k_legs[i].hw, k_legs[i].num);
    }
    Cy_SysLib_ExitCriticalSection(irq_state);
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
        const uint32_t cc0 = (uint32_t)((1.0f - d) * (float)PWM_PERIOD_REG + 0.5f);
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
