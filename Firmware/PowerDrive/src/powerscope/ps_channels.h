/*
 * ps_channels.h - which firmware values PowerScope streams over USB, and how they are scaled.
 *
 * PowerScope frames carry 12 signed 16 bit channels. Set the channel gains in PowerScope to the inverse of
 * the scale below to read physical units.
 *
 *   ch  signal                       scale (counts per unit)
 *    0  winding 1 current (alpha)    1000 per A
 *    1  winding 2 current (beta)     1000 per A
 *    2  d-axis current               1000 per A
 *    3  q-axis current               1000 per A
 *    4  d-axis current reference     1000 per A
 *    5  q-axis current reference     1000 per A
 *    6  bus voltage                  100 per V
 *    7  winding 1 modulation         10000 per 1.0 (duty A - duty B: the winding voltage as a fraction of Vbus)
 *    8  winding 2 modulation         10000 per 1.0
 *    9  main loop rate               100 per kHz (passes per ms; falls as the control interrupts load the CPU)
 *   10  drive state                  1 per state (0 off, 1 precharge, 2 run, 3 fault)
 *   11  heartbeat counter            1 per frame (wraps): proves the stream is alive
 */
#ifndef PS_CHANNELS_H
#define PS_CHANNELS_H

#include "PowerScope.h"

/* PowerScope_read_t: fills PowerScope_NUMBER_OF_CHANNELS values. Called from the stream timer interrupt. */
void ps_channels_read(channel_data_t *channel_data);

#endif /* PS_CHANNELS_H */
