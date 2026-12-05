/*
 * motion_clock.c - see motion_clock.h
 */
#include "motion_clock.h"

#include "cy_pdl.h"
#include "cybsp.h"

static uint32_t s_last_ticks;
static uint32_t s_ms;
static uint32_t s_sub_ticks;     /* leftover ticks below one millisecond */

void motion_clock_init(void)
{
    if (CY_TCPWM_SUCCESS != Cy_TCPWM_Counter_Init(TIMER_MOTION_HW, TIMER_MOTION_NUM, &TIMER_MOTION_config))
    {
        CY_ASSERT(0);
    }
    Cy_TCPWM_Counter_Enable(TIMER_MOTION_HW, TIMER_MOTION_NUM);
    Cy_TCPWM_TriggerStart_Single(TIMER_MOTION_HW, TIMER_MOTION_NUM);
    s_last_ticks = motion_clock_ticks();
}

uint32_t motion_clock_ticks(void)
{
    return Cy_TCPWM_Counter_GetCounter(TIMER_MOTION_HW, TIMER_MOTION_NUM);
}

uint32_t motion_clock_millis(void)
{
    const uint32_t now = motion_clock_ticks();
    s_sub_ticks += (uint32_t)(now - s_last_ticks);      /* wrap safe */
    s_last_ticks = now;

    const uint32_t whole_ms = s_sub_ticks / 750u;
    s_ms += whole_ms;
    s_sub_ticks -= whole_ms * 750u;
    return s_ms;
}
