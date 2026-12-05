/*
 * PowerScope.c
 *
 * Transport- and application-independent core: stream timer, frame format and
 * stream control. See PowerScope.h.
 */

#include <stddef.h>
#include "cybsp.h"
#include "cy_tcpwm_counter.h"
#include "cy_sysint.h"
#include "PowerScope.h"

#define PS_TIMER_PERIOD     ((TIMER_POWERSCOPE_CLOCK_FREQ / PowerScope_SAMPLE_RATE_HZ) - 1UL)

static PowerScope_read_t             PS_read;
static const PowerScope_transport_t *PS_transport;
static bool                          PS_running;

/* One frame per timer tick: START_SEQUENCE and the current channel values */
static void PowerScope_timerIsr(void)
{
    channel_data_t frame[PowerScope_FRAME_WORDS];

    Cy_TCPWM_ClearInterrupt(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM, CY_TCPWM_INT_ON_TC);

    frame[0] = PowerScope_START_SEQUENCE;
    PS_read(&frame[1]);

    PS_transport->sendFrame(frame);
}

void PowerScope_init(PowerScope_read_t read, const PowerScope_transport_t *transport)
{
    PS_read      = read;
    PS_transport = transport;

    PS_transport->init();

    /* Period from the real timer clock */
    cy_stc_tcpwm_counter_config_t cfg = TIMER_POWERSCOPE_config;
    cfg.period = PS_TIMER_PERIOD;
    (void)Cy_TCPWM_Counter_Init(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM, &cfg);
    Cy_TCPWM_SetInterruptMask(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM, CY_TCPWM_INT_ON_TC);

    cy_stc_sysint_t irqCfg =
    {
        .intrSrc      = TIMER_POWERSCOPE_IRQ,
        .intrPriority = PowerScope_TIMER_IRQ_PRIORITY
    };
    (void)Cy_SysInt_Init(&irqCfg, PowerScope_timerIsr);
    NVIC_ClearPendingIRQ(TIMER_POWERSCOPE_IRQ);
    NVIC_EnableIRQ(TIMER_POWERSCOPE_IRQ);

    Cy_TCPWM_Counter_Enable(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM);
}

void PowerScope_task(void)
{
    const bool active = PS_transport->isActive();

    if (active != PS_running)
    {
        if (active)
        {
            Cy_TCPWM_Counter_SetCounter(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM, 0U);
            Cy_TCPWM_TriggerStart_Single(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM);
        }
        else
        {
            Cy_TCPWM_TriggerStopOrKill_Single(TIMER_POWERSCOPE_HW, TIMER_POWERSCOPE_NUM);
        }
        PS_running = active;
    }

    if (PS_running && (PS_transport->task != NULL))
    {
        PS_transport->task();
    }
}
