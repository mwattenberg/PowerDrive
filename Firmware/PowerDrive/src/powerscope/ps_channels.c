/*
 * ps_channels.c - see ps_channels.h
 */
#include "ps_channels.h"

#include "../drive/drive.h"

#if (PowerScope_NUMBER_OF_CHANNELS < 12U)
#error "ps_channels needs at least 12 PowerScope channels"
#endif

static inline channel_data_t sat16(float v)
{
    if (v > 32767.0f)  { return 32767; }
    if (v < -32768.0f) { return -32768; }
    return (channel_data_t)v;
}

void ps_channels_read(channel_data_t *ch)
{
    static uint16_t heartbeat;

    /* all derived here, at the lowest interrupt priority, from the ADC and PWM registers */
    const float i_w1 = drive_winding_current(0u);
    const float i_w2 = drive_winding_current(1u);
    ch[0]  = sat16(i_w1 * 1000.0f);
    ch[1]  = sat16(i_w2 * 1000.0f);
    ch[2]  = sat16(g_drive.id * 1000.0f);
    ch[3]  = sat16(g_drive.iq * 1000.0f);
    ch[4]  = sat16(g_drive.id_ref * 1000.0f);
    ch[5]  = sat16(g_drive.iq_ref * 1000.0f);
    ch[6]  = sat16(drive_vbus() * 100.0f);
    ch[7]  = sat16(drive_winding_modulation(0u) * 10000.0f);
    ch[8]  = sat16(drive_winding_modulation(1u) * 10000.0f);
    ch[9]  = sat16(drive_loop_khz() * 100.0f);
    ch[10] = (channel_data_t)g_drive.state;
    ch[11] = (channel_data_t)heartbeat++;
}
