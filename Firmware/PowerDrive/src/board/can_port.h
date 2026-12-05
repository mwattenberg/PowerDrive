/*
 * can_port.h - CAN-FD port for the Duet link on the PSOC Control C3 (CANFD0 channel 1).
 *
 * ISO CAN-FD, 29-bit identifiers, 1 Mbit/s nominal timed to match the Duet boards
 * (48 time quanta per bit, sample point 77 %, SJW 11), no bit-rate switching.
 * Receive filters admit only frames addressed to this board or broadcast. Every
 * received frame is stamped with the local 750 kHz clock at the frame's start,
 * using the CAN controller's own timestamp counter to remove interrupt latency.
 */
#ifndef CAN_PORT_H
#define CAN_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "../duet/duet_wire.h"

typedef struct
{
    uint32_t id;            /* 29-bit identifier */
    uint32_t rx_ticks;      /* local 750 kHz clock at the start of the frame */
    uint8_t  len;           /* payload length in bytes (0..64) */
    uint8_t  data[64];
} can_frame_t;

typedef struct
{
    uint32_t rx_frames;
    uint32_t rx_overflow;       /* software ring full */
    uint32_t rx_fifo_lost;      /* hardware FIFO overrun */
    uint32_t tx_queued;
    uint32_t tx_dropped;        /* software queue full */
    uint32_t bus_off_events;
    uint32_t min_rx_latency_us; /* ISR latency seen via the hardware timestamp */
    uint32_t max_rx_latency_us;
} can_stats_t;

/* Configure the controller for the given board address and bit timing (which must satisfy
 * duet_timing_valid()) and start it. */
bool can_port_init(uint8_t own_address, const duet_can_timing_t *timing);

/* Queue a frame (main-loop context). `len` is padded with zeros to a valid CAN-FD length. */
bool can_port_send(uint32_t id, const uint8_t *data, uint8_t len);

/* Pop the oldest received frame, if any (main-loop context). */
bool can_port_receive(can_frame_t *out);

/* Move queued frames into the controller and watch for bus-off. Call every main-loop pass. */
void can_port_poll(void);

/* True when nothing is waiting to be transmitted. */
bool can_port_tx_idle(void);

const can_stats_t *can_port_stats(void);

#endif /* CAN_PORT_H */
