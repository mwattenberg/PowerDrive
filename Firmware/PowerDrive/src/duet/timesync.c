/*
 * timesync.c - see timesync.h
 */
#include "timesync.h"
#include "duet_wire.h"

static inline int32_t abs32(int32_t v) { return (v < 0) ? -v : v; }

void timesync_reset(timesync_t *ts)
{
    ts->sync_count = 0;
    ts->err_acc = 0;
    ts->got_jitter = false;
}

void timesync_init(timesync_t *ts)
{
    memset(ts, 0, sizeof *ts);
}

void timesync_on_message(timesync_t *ts, uint32_t rx_local_ticks, uint32_t now_ms,
                         const uint8_t *payload, unsigned len)
{
    if (len < TIMESYNC_MIN_PAYLOAD)
    {
        return;
    }

    const uint32_t time_sent        = duet_rd32(payload + 0);
    const uint32_t last_time_sent   = duet_rd32(payload + 4);
    const uint32_t word2            = duet_rd32(payload + 8);
    const uint32_t last_ack_delay   = word2 & 0xFFFFu;
    const bool     is_printing      = ((word2 >> 16) & 1u) != 0u;

    ++ts->messages;

    const uint32_t old_local  = ts->prev_local;     /* save the previous message's values */
    const uint32_t old_master = ts->prev_master;
    ts->prev_local  = rx_local_ticks;
    ts->prev_master = time_sent;

    if (ts->sync_count == 0u)
    {
        /* can't estimate until we hold a previous message to pair the ack delay with */
        ts->sync_count = 1u;
        ts->err_acc = 0;
        return;
    }

    if (last_time_sent != old_master || last_ack_delay == 0u)
    {
        ++ts->missed;       /* we missed a message, or the master didn't report the delay */
        return;
    }

    /* The previous frame left the master at old_master + delay, and we saw it start at old_local. */
    const uint32_t corrected_master = old_master + last_ack_delay;
    const uint32_t new_offset = old_local - corrected_master;
    const int32_t  diff = (int32_t)(new_offset - ts->offset);

    if ((uint32_t)abs32(diff) > TIMESYNC_MAX_JITTER_TICKS && ts->sync_count > 1u)
    {
        ts->offset = new_offset;        /* far off: re-acquire from this estimate */
        ts->sync_count = 0u;
        ++ts->jitter_resyncs;
        return;
    }

    ts->when_last_synced_ms = now_ms;
    if (ts->sync_count < TIMESYNC_GOOD_COUNT)
    {
        ts->offset = new_offset;
        ++ts->sync_count;
        return;
    }

    /* locked: PI controller, P = 1/4, I = 1/64 per message */
    ts->err_acc += diff;
    ts->offset += (uint32_t)(ts->err_acc / 64 + diff / 4);

    if (!ts->got_jitter)
    {
        ts->peak_pos_jitter = ts->peak_neg_jitter = diff;
        ts->got_jitter = true;
    }
    else if (diff > ts->peak_pos_jitter)
    {
        ts->peak_pos_jitter = diff;
    }
    else if (diff < ts->peak_neg_jitter)
    {
        ts->peak_neg_jitter = diff;
    }

    ts->is_printing = is_printing;
    if (len >= TIMESYNC_PAYLOAD_WITH_RTC)
    {
        ts->real_time = duet_rd32(payload + 12);
        if (len >= TIMESYNC_PAYLOAD_WITH_MVD)
        {
            const uint32_t mvd = duet_rd32(payload + 16);
            if (mvd >= ts->movement_delay)      /* delay is only ever added, never given back */
            {
                ts->movement_delay = mvd;
            }
        }
    }
}

bool timesync_is_synced(const timesync_t *ts, uint32_t now_ms)
{
    return ts->sync_count == TIMESYNC_GOOD_COUNT
        && (uint32_t)(now_ms - ts->when_last_synced_ms) < TIMESYNC_MAX_AGE_MS;
}
