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

    ch[0]  = sat16(g_drive.i_w1 * 1000.0f);
    ch[1]  = sat16(g_drive.i_w2 * 1000.0f);
    ch[2]  = sat16(g_drive.id * 1000.0f);
    ch[3]  = sat16(g_drive.iq * 1000.0f);
    ch[4]  = sat16(g_drive.id_ref * 1000.0f);
    ch[5]  = sat16(g_drive.iq_ref * 1000.0f);
    ch[6]  = sat16(g_drive.vbus_v * 100.0f);
    ch[7]  = sat16(g_drive.v_alpha * 100.0f);
    ch[8]  = sat16(g_drive.v_beta * 100.0f);
    ch[9]  = sat16(g_drive.cpu_load_pct * 100.0f);
    ch[10] = (channel_data_t)g_drive.state;
    ch[11] = (channel_data_t)heartbeat++;
}
