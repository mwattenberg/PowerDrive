/*
 * timesync.h - estimate the offset between the local 750 kHz motion clock and
 * the Duet master's step clock from timeSync broadcasts.
 *
 * Hardware independent. The caller supplies the local clock value at the start
 * of the received frame (hardware Rx timestamp, already corrected for ISR
 * latency). All tick arithmetic is wrap-safe, 32 bit, 750 kHz.
 *
 * Algorithm (see Design/04_firmware_duet_can.md section 6.2):
 *   - the master reports, in each message, when it sent the previous one and
 *     how long that previous frame took to be acknowledged on the bus, so the
 *     previous frame's true master transmit time is lastTimeSent + delay;
 *   - offset = (local time the previous frame was received) - (that master time);
 *   - the first TIMESYNC_GOOD_COUNT estimates are taken directly, afterwards a
 *     PI controller (P = 1/4, I = 1/64) tracks crystal drift;
 *   - an estimate more than 10 ms off the tracked offset forces a resync.
 */
#ifndef TIMESYNC_H
#define TIMESYNC_H

#include <stdbool.h>
#include <stdint.h>

#define TIMESYNC_GOOD_COUNT        10u
#define TIMESYNC_MAX_JITTER_TICKS  7500u      /* 10 ms at 750 kHz */
#define TIMESYNC_MAX_AGE_MS        2000u      /* synced only if last good sync is younger */
#define TIMESYNC_MIN_PAYLOAD       12u
#define TIMESYNC_PAYLOAD_WITH_RTC  16u
#define TIMESYNC_PAYLOAD_WITH_MVD  20u

typedef struct
{
    /* estimator state */
    uint32_t offset;            /* local - master, in ticks */
    int32_t  err_acc;           /* integral term */
    uint32_t prev_local;        /* local Rx time of the previous message */
    uint32_t prev_master;       /* timeSent of the previous message */
    uint8_t  sync_count;        /* 0 .. TIMESYNC_GOOD_COUNT */
    uint32_t when_last_synced_ms;
    uint32_t movement_delay;    /* cumulative hiccup delay announced by the master */
    uint32_t real_time;         /* Unix seconds from the master, 0 if never received */
    bool     is_printing;

    /* diagnostics */
    uint32_t messages;
    uint32_t jitter_resyncs;
    uint32_t missed;            /* messages ignored (gap in sequence or no ack delay) */
    int32_t  peak_pos_jitter;
    int32_t  peak_neg_jitter;
    bool     got_jitter;
} timesync_t;

void     timesync_init(timesync_t *ts);

/* Process one timeSync payload. `rx_local_ticks` is the local clock at the start
 * of the frame; `now_ms` is a free-running millisecond clock. */
void     timesync_on_message(timesync_t *ts, uint32_t rx_local_ticks, uint32_t now_ms,
                             const uint8_t *payload, unsigned len);

/* True after TIMESYNC_GOOD_COUNT consistent estimates with the latest one recent. */
bool     timesync_is_synced(const timesync_t *ts, uint32_t now_ms);

/* Drop lock (e.g. on bus-off); the estimator restarts from scratch. */
void     timesync_reset(timesync_t *ts);

/* Convert local ticks to master step-clock time, and to "movement time" (master
 * time minus the cumulative movement delay), which is what move segments use. */
static inline uint32_t timesync_master_time(const timesync_t *ts, uint32_t local) { return local - ts->offset; }
static inline uint32_t timesync_movement_time(const timesync_t *ts, uint32_t local)
{
    return local - ts->offset - ts->movement_delay;
}

#endif /* TIMESYNC_H */
