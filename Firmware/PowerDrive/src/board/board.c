/*
 * board.c - see board.h
 */
#include "board.h"

#include <string.h>

#include "cy_pdl.h"
#include "cybsp.h"

void board_emergency_stop(void)
{
    /* TODO(motor core): kill the four PWM legs (TCPWM kill input / disable counters) and set the
     * hardware FAULT latch state. Nothing is switching yet in Phase A. */
}

void board_safe_state(void)
{
    board_emergency_stop();
}

void board_reset(void)
{
    NVIC_SystemReset();
    for (;;)
    {
    }
}

void board_unique_id(uint8_t id[16])
{
    const uint64_t uid = Cy_SysLib_GetUniqueId();
    memset(id, 0, 16);
    memcpy(id, &uid, sizeof uid);
}
