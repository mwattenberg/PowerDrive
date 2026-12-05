/*
 * duet_node.h - Duet 3 expansion-board protocol node (hardware independent).
 *
 * Implements Phase A of Design/04_firmware_duet_can.md: link bring-up, time
 * sync, announce, returnInfo, reset, emergency stop and the standard reply.
 * Everything that touches hardware goes through duet_ops_t so the node can be
 * exercised without a CAN peripheral.
 */
#ifndef DUET_NODE_H
#define DUET_NODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "duet_wire.h"
#include "timesync.h"

typedef enum
{
    DUET_STATE_WAIT_BUS = 0,    /* nothing heard from the master yet: stay silent */
    DUET_STATE_SYNCING,         /* bus active, collecting good time syncs */
    DUET_STATE_ANNOUNCING,      /* announceV1 every status tick until acknowledged */
    DUET_STATE_OPERATIONAL,     /* announce acknowledged */
    DUET_STATE_SAFE             /* sync lost beyond the connection timeout: drives off */
} duet_state_t;

typedef struct
{
    /* Queue one frame for transmission. `len` is the real payload length; the port pads it
     * to a valid CAN FD length with zeros. Returns false if the frame could not be queued. */
    bool     (*send)(uint32_t id, const uint8_t *data, uint8_t len);
    uint32_t (*ticks)(void);                    /* free-running 750 kHz local clock */
    uint32_t (*millis)(void);                   /* free-running millisecond clock */
    void     (*emergency_stop)(void);           /* power stage off, immediately */
    void     (*safe_state)(void);               /* connection lost: hold/disable drives */
    void     (*reset)(void);                    /* reset the MCU; does not return */
    bool     (*tx_idle)(void);                  /* true when every queued frame has been sent */
    void     (*unique_id)(uint8_t id[16]);      /* zero padded die ID */

    /* Persist a new CAN address and/or bit timing (M952); they take effect after the next reset.
     * `new_address` 0 and `timing` NULL mean "leave unchanged". Returns false if it could not be stored. */
    bool     (*store_identity)(uint8_t new_address, const duet_can_timing_t *timing);
    /* One line describing the persistent storage state, for M122. */
    void     (*nvm_summary)(char *buf, size_t cap);
    /* A few lines describing the drive (state, faults, bus voltage, currents), for M122. */
    void     (*drive_summary)(char *buf, size_t cap);
} duet_ops_t;

typedef struct
{
    const duet_ops_t *ops;
    uint8_t           address;
    duet_can_timing_t timing;           /* the timing the controller is running with */
    duet_state_t      state;
    timesync_t        sync;

    bool     bus_active;                /* a timeSync or startup message has been seen */
    bool     acked;                     /* master acknowledged our announce */
    bool     announce_reconnect;        /* next announce carries isReconnect */
    bool     announce_was_shutdown;     /* next announce carries wasShutDown */
    bool     had_sync_lock;             /* we have been synced at least once */
    bool     sync_lock_lost;            /* lock lost and not yet regained */
    bool     timeout_actioned;          /* connection timeout expired, drive put in safe state */
    bool     reset_pending;             /* reply sent, reset when the transmit queue drains */
    uint32_t reset_deadline_ms;
    uint32_t last_announce_ms;
    uint32_t connection_timeout_ms;     /* M959, default 10 s */

    /* statistics for M122 */
    uint32_t rx_frames;
    uint32_t rx_ignored;
    uint32_t rx_unknown;
    uint32_t tx_ok;
    uint32_t tx_failed;
    uint32_t announces_sent;
    uint32_t sync_losses;
} duet_node_t;

#define DUET_STATUS_TICK_MS         250u
#define DUET_CONNECTION_TIMEOUT_MS  10000u
#define DUET_STARTUP_GRACE_MS       5000u

void duet_node_init(duet_node_t *n, const duet_ops_t *ops, uint8_t address, const duet_can_timing_t *timing);

/* Handle one received frame. `rx_ticks` is the local clock at the start of the frame. */
void duet_node_on_frame(duet_node_t *n, uint32_t id, const uint8_t *data, unsigned len, uint32_t rx_ticks);

/* Periodic work: announce, sync supervision, deferred reset. Call from the main loop. */
void duet_node_poll(duet_node_t *n);

bool duet_node_is_synced(const duet_node_t *n);

#endif /* DUET_NODE_H */
