/*
 * duet_node.c - see duet_node.h
 */
#include "duet_node.h"

#include <stdio.h>

#include "board_info.h"
#include "duet_wire.h"

#define REPLY_TEXT_PER_FRAGMENT   60u     /* 64 byte frame - 4 byte header */
#define LAST_DIAGNOSTICS_PART     3u      /* parts 100..103 are provided */
#define ANNOUNCE_HEADER_LEN       21u     /* timeSinceStarted(4) + uniqueId(16) + flags(1) */
#define ANNOUNCE_TEXT_MAX         43u

/* --------------------------------------------------------------------------
 * Sending
 * -------------------------------------------------------------------------- */

static void tx(duet_node_t *n, uint32_t id, const uint8_t *data, uint8_t len)
{
    if (n->ops->send(id, data, len))
    {
        ++n->tx_ok;
    }
    else
    {
        ++n->tx_failed;
    }
}

/* Send a standard reply, splitting the text into 60 byte fragments. Fragment 0 would carry the
 * optional data words ahead of the text; PowerDrive replies carry text only. */
static void send_reply(duet_node_t *n, uint16_t request_id, uint8_t result, uint8_t extra, const char *text)
{
    if (request_id == DUET_REQID_NO_REPLY)
    {
        return;
    }

    const uint32_t id = duet_id_make(DUET_MSG_STANDARD_REPLY, true, n->address, DUET_MASTER_ADDRESS);
    const size_t total = (text != NULL) ? strlen(text) : 0u;
    size_t sent = 0u;
    unsigned fragment = 0u;

    do
    {
        size_t chunk = total - sent;
        bool more = false;
        if (chunk > REPLY_TEXT_PER_FRAGMENT)
        {
            chunk = REPLY_TEXT_PER_FRAGMENT;
            more = true;
        }

        uint8_t frame[4u + REPLY_TEXT_PER_FRAGMENT];
        const uint32_t header = ((uint32_t)(request_id & DUET_REQID_MASK))
                              | ((uint32_t)(result & 0xFu) << 12)
                              | ((uint32_t)(fragment & 0x1Fu) << 16)
                              /* numWords (bits 21..22) = 0 */
                              | ((uint32_t)(more ? 1u : 0u) << 23)
                              | ((uint32_t)extra << 24);
        duet_wr32(frame, header);
        if (chunk > 0u)
        {
            memcpy(frame + 4, text + sent, chunk);
        }
        tx(n, id, frame, (uint8_t)(4u + chunk));

        sent += chunk;
        ++fragment;
    } while (sent < total && fragment < 32u);
}

static void send_announce(duet_node_t *n)
{
    uint8_t frame[64];
    memset(frame, 0, sizeof frame);

    duet_wr32(frame, n->ops->millis());
    n->ops->unique_id(frame + 4);

    uint8_t flags = 1u;                                         /* numDrivers = 1 (bits 0..3) */
    /* bit 4 usesUf2Binary = 0 */
    if (n->announce_reconnect)    { flags |= (1u << 5); }       /* isReconnect */
    if (n->announce_was_shutdown) { flags |= (1u << 6); }       /* wasShutDown */
    flags |= (1u << 7);                                         /* noSmartDrivers: no TMC registers to emulate */
    frame[20] = flags;

    char text[ANNOUNCE_TEXT_MAX + 1u];
    snprintf(text, sizeof text, "%s|%s|%s|%s", BOARD_TYPE_NAME, FIRMWARE_VERSION, FIRMWARE_DATE, BOOTLOADER_VERSION);
    const size_t tlen = strlen(text);
    memcpy(frame + ANNOUNCE_HEADER_LEN, text, tlen);

    tx(n, duet_id_make(DUET_MSG_ANNOUNCE_V1, false, n->address, DUET_MASTER_ADDRESS),
       frame, (uint8_t)(ANNOUNCE_HEADER_LEN + tlen));
    ++n->announces_sent;
}

/* --------------------------------------------------------------------------
 * returnInfo
 * -------------------------------------------------------------------------- */

static void fmt_unique_id(const uint8_t id[16], char *out, size_t cap)
{
    /* Same shape as the reference boards: five dash separated groups. We print the 16 byte
     * ID as hex, which is unambiguous and stable. */
    size_t o = 0;
    for (unsigned i = 0; i < 16u && o + 3u < cap; ++i)
    {
        o += (size_t)snprintf(out + o, cap - o, "%02X", id[i]);
        if ((i % 4u) == 3u && i != 15u && o + 2u < cap)
        {
            out[o++] = '-';
            out[o] = '\0';
        }
    }
}

static void return_info(duet_node_t *n, uint16_t request_id, uint8_t type, unsigned param)
{
    (void)param;
    char text[200];
    uint8_t extra = 0u;
    text[0] = '\0';

    switch (type)
    {
    case DUET_INFO_BOARD_NAME:
        snprintf(text, sizeof text, "%s", BOARD_TYPE_NAME);     /* bit0 of extra: takes .uf2 = 0 */
        break;

    case DUET_INFO_BOOTLOADER_NAME:
        snprintf(text, sizeof text, "%s", BOOTLOADER_NAME);
        break;

    case DUET_INFO_UNIQUE_ID:
    {
        uint8_t uid[16];
        n->ops->unique_id(uid);
        fmt_unique_id(uid, text, sizeof text);
        break;
    }

    case DUET_INFO_DIAGNOSTICS_0 + 0:
        extra = LAST_DIAGNOSTICS_PART;
        snprintf(text, sizeof text, "%s firmware version %s (%s)\nBootloader ID: %s",
                 BOARD_TYPE_NAME, FIRMWARE_VERSION, FIRMWARE_DATE, BOOTLOADER_VERSION);
        break;

    case DUET_INFO_DIAGNOSTICS_0 + 1:
    {
        extra = LAST_DIAGNOSTICS_PART;
        const timesync_t *s = &n->sync;
        static const char *const names[] = { "wait bus", "syncing", "announcing", "operational", "safe" };
        snprintf(text, sizeof text,
                 "State: %s, synced: %s, sync count %u, messages %lu, missed %lu, jitter resyncs %lu\n"
                 "Offset %ld ticks, jitter %ld..%ld ticks, movement delay %lu",
                 names[n->state], duet_node_is_synced(n) ? "yes" : "no", (unsigned)s->sync_count,
                 (unsigned long)s->messages, (unsigned long)s->missed, (unsigned long)s->jitter_resyncs,
                 (long)(int32_t)s->offset, s->got_jitter ? (long)s->peak_neg_jitter : 0L,
                 s->got_jitter ? (long)s->peak_pos_jitter : 0L, (unsigned long)s->movement_delay);
        break;
    }

    case DUET_INFO_DIAGNOSTICS_0 + 2:
    {
        extra = LAST_DIAGNOSTICS_PART;
        int o = snprintf(text, sizeof text,
                 "CAN address %u: rx %lu, ignored %lu, unknown %lu, tx %lu, tx failed %lu, announces %lu, sync losses %lu",
                 (unsigned)n->address, (unsigned long)n->rx_frames, (unsigned long)n->rx_ignored,
                 (unsigned long)n->rx_unknown, (unsigned long)n->tx_ok, (unsigned long)n->tx_failed,
                 (unsigned long)n->announces_sent, (unsigned long)n->sync_losses);
        if (o > 0 && (size_t)o + 2u < sizeof text)
        {
            text[o++] = '\n';
            n->ops->nvm_summary(text + o, sizeof text - (size_t)o);
        }
        break;
    }

    case DUET_INFO_DIAGNOSTICS_0 + 3:
        extra = LAST_DIAGNOSTICS_PART;
        n->ops->drive_summary(text, sizeof text);
        break;

    case DUET_INFO_FIRMWARE_VERSION:
    default:
        snprintf(text, sizeof text, "%s firmware version %s (%s)", BOARD_TYPE_NAME, FIRMWARE_VERSION, FIRMWARE_DATE);
        break;
    }

    send_reply(n, request_id, DUET_RESULT_OK, extra, text);
}

/* --------------------------------------------------------------------------
 * Inbound dispatch
 * -------------------------------------------------------------------------- */

static bool is_config_request(uint16_t type)
{
    switch (type)
    {
    case DUET_MSG_SET_ADDRESS_AND_TIMING:
    case DUET_MSG_M569:
    case DUET_MSG_M915:
    case DUET_MSG_SET_DRIVER_STATES:
    case DUET_MSG_M569P1:
    case DUET_MSG_SET_STEPS_PER_MM:
    case DUET_MSG_SET_MOTOR_CURRENTS:
    case DUET_MSG_SET_PRESSURE_ADVANCE_V1:
    case DUET_MSG_SET_STANDSTILL_CURRENT:
    case DUET_MSG_M569P2:
    case DUET_MSG_M569P6:
    case DUET_MSG_M569P7:
    case DUET_MSG_M569P4:
    case DUET_MSG_SET_INPUT_SHAPING_V1:
    case DUET_MSG_ENABLE_STALL_ENDSTOP:
    case DUET_MSG_M111:
    case DUET_MSG_SET_PRESSURE_ADVANCE_V2:
    case DUET_MSG_SET_CONNECTION_TIMEOUT:
        return true;
    default:
        return false;
    }
}

static void schedule_reset(duet_node_t *n)
{
    n->reset_pending = true;
    n->reset_deadline_ms = n->ops->millis() + 100u;     /* upper bound for the reply to leave the bus */
}

/* M952: change the CAN address and/or bit timing. Payload: u16 requestId | u8 oldAddress | u8 newAddress |
 * u8 ~newAddress | u8 doSetTiming (0xB6 = timing follows) | 10 byte CanTiming. Takes effect after a reset. */
#define SET_TIMING_MAGIC   0xB6u
#define M952_MIN_LEN       12u      /* header (6) + the three mandatory timing fields (6) */

static void report_timing(const duet_node_t *n, char *text, size_t cap)
{
    const duet_can_timing_t *t = &n->timing;
    const unsigned bit_rate = (unsigned)(DUET_CAN_CLOCK_HZ / t->period);
    const unsigned sample_pc = (unsigned)(((uint32_t)(t->n_tseg1 + 1u) * 100u) / t->period);
    snprintf(text, cap, "CAN address %u, bit rate %u bit/s (%u quanta), sample point %u%%, jump width %u",
             (unsigned)n->address, bit_rate, (unsigned)t->period, sample_pc, (unsigned)t->n_jump_width);
}

static void set_address_and_timing(duet_node_t *n, uint16_t request_id, const uint8_t *data, unsigned len)
{
    char text[100];
    if (len < M952_MIN_LEN)
    {
        send_reply(n, request_id, DUET_RESULT_ERROR, 0u, "bad M952 message length");
        return;
    }

    const uint8_t old_address = data[2];
    const uint8_t new_address = data[3];
    const uint8_t new_address_inverted = data[4];
    const bool set_timing = (data[5] == SET_TIMING_MAGIC);

    if (old_address != n->address)
    {
        send_reply(n, request_id, DUET_RESULT_ERROR, 0u, "Received ChangeAddress message for wrong board");
        return;
    }

    /* the address is only taken if the inverted copy matches: guards against corrupted frames */
    const bool set_address = (new_address != 0u && new_address < DUET_BROADCAST_ADDRESS
                              && new_address == (uint8_t)~new_address_inverted);

    duet_can_timing_t timing;
    if (set_timing)
    {
        duet_timing_parse(&timing, data + 6, len - 6u);
        if (!duet_timing_valid(&timing))
        {
            send_reply(n, request_id, DUET_RESULT_ERROR, 0u, "CAN timing not supported by this board");
            return;
        }
    }

    if (!set_address && !set_timing)
    {
        report_timing(n, text, sizeof text);        /* nothing to change: report the current setting */
        send_reply(n, request_id, DUET_RESULT_OK, 0u, text);
        return;
    }

    if (!n->ops->store_identity(set_address ? new_address : 0u, set_timing ? &timing : NULL))
    {
        send_reply(n, request_id, DUET_RESULT_ERROR, 0u, "Failed to write the settings to the EEPROM");
        return;
    }

    int o = snprintf(text, sizeof text, "Board %u:", (unsigned)n->address);
    if (set_address)
    {
        o += snprintf(text + o, sizeof text - (size_t)o, " new address %u", (unsigned)new_address);
    }
    if (set_timing)
    {
        o += snprintf(text + o, sizeof text - (size_t)o, "%s new CAN timing", set_address ? "," : "");
    }
    (void)snprintf(text + o, sizeof text - (size_t)o, " saved, takes effect after reset");
    send_reply(n, request_id, DUET_RESULT_OK, 0u, text);
}

void duet_node_on_frame(duet_node_t *n, uint32_t id, const uint8_t *data, unsigned len, uint32_t rx_ticks)
{
    ++n->rx_frames;

    if (duet_id_response(id) || duet_id_src(id) != DUET_MASTER_ADDRESS)
    {
        ++n->rx_ignored;    /* replies from other boards, or traffic not from the master */
        return;
    }

    const uint16_t type = duet_id_type(id);
    const uint8_t dst = duet_id_dst(id);
    const bool for_us = (dst == n->address);
    const bool broadcast = (dst == DUET_BROADCAST_ADDRESS);
    if (!for_us && !broadcast)
    {
        ++n->rx_ignored;
        return;
    }

    switch (type)
    {
    case DUET_MSG_TIME_SYNC:
        if (broadcast)
        {
            n->bus_active = true;
            timesync_on_message(&n->sync, rx_ticks, n->ops->millis(), data, len);
        }
        return;

    case DUET_MSG_EMERGENCY_STOP:
        n->ops->emergency_stop();
        n->ops->reset();
        return;

    case DUET_MSG_STARTUP:
        n->bus_active = true;
        if (n->ops->millis() > DUET_STARTUP_GRACE_MS)
        {
            /* the master restarted while we were already running: our state is stale */
            n->ops->emergency_stop();
            n->ops->reset();
        }
        else
        {
            n->acked = false;       /* we only just powered up: no need to reset, just announce */
        }
        return;

    case DUET_MSG_ACKNOWLEDGE_ANNOUNCE:
        n->acked = true;
        n->announce_reconnect = false;
        n->announce_was_shutdown = false;
        return;

    case DUET_MSG_CONTROLLED_STOP:
    case DUET_MSG_POWER_FAILING:
    case DUET_MSG_INSERT_HICCUP:
        return;     /* not used by the reference expansion boards either */

    default:
        break;
    }

    if (!for_us)
    {
        ++n->rx_ignored;    /* a broadcast type we don't handle */
        return;
    }

    /* From here on the message is a request addressed to this board. Most carry a 12 bit request
     * ID in their first two bytes. */
    const uint16_t request_id = (len >= 2u) ? (uint16_t)(duet_rd16(data) & DUET_REQID_MASK) : DUET_REQID_ACCEPT_ALWAYS;

    switch (type)
    {
    case DUET_MSG_RETURN_INFO:
        if (len >= 3u)
        {
            return_info(n, request_id, data[2], (unsigned)((duet_rd16(data) >> 12) & 0xFu));
        }
        else
        {
            send_reply(n, DUET_REQID_ACCEPT_ALWAYS, DUET_RESULT_ERROR, 0u, "bad returnInfo length");
        }
        return;

    case DUET_MSG_RESET:
    {
        char text[40];
        snprintf(text, sizeof text, "Board %u resetting", (unsigned)n->address);
        send_reply(n, request_id, DUET_RESULT_OK, 0u, text);
        n->ops->emergency_stop();       /* outputs to a safe state before the reset */
        schedule_reset(n);
        return;
    }

    case DUET_MSG_SET_ADDRESS_AND_TIMING:
        set_address_and_timing(n, request_id, data, len);
        return;

    default:
        break;
    }

    ++n->rx_unknown;
    if (is_config_request(type))
    {
        char text[60];
        snprintf(text, sizeof text, "Board %u: message type %u not implemented yet", (unsigned)n->address, (unsigned)type);
        send_reply(n, request_id, DUET_RESULT_NOT_SUPPORTED, 0u, text);
    }
    else
    {
        char text[60];
        snprintf(text, sizeof text, "Board %u received unknown msg type %u", (unsigned)n->address, (unsigned)type);
        send_reply(n, DUET_REQID_ACCEPT_ALWAYS, DUET_RESULT_ERROR, 0u, text);
    }
}

/* --------------------------------------------------------------------------
 * Lifecycle
 * -------------------------------------------------------------------------- */

bool duet_node_is_synced(const duet_node_t *n)
{
    return timesync_is_synced(&n->sync, n->ops->millis());
}

void duet_node_init(duet_node_t *n, const duet_ops_t *ops, uint8_t address, const duet_can_timing_t *timing)
{
    memset(n, 0, sizeof *n);
    n->ops = ops;
    n->address = address;
    n->timing = *timing;
    n->state = DUET_STATE_WAIT_BUS;
    n->connection_timeout_ms = DUET_CONNECTION_TIMEOUT_MS;
    timesync_init(&n->sync);
}

void duet_node_poll(duet_node_t *n)
{
    const uint32_t now = n->ops->millis();

    if (n->reset_pending && (n->ops->tx_idle() || (int32_t)(now - n->reset_deadline_ms) >= 0))
    {
        n->ops->reset();
        return;
    }

    /* Sync lock supervision. Losing the lock for longer than the connection timeout puts the drive
     * in its safe state; when the lock returns after any loss we re-announce, flagging a reconnect
     * (and whether we shut down meanwhile) so the master knows we did not restart. */
    const bool synced = timesync_is_synced(&n->sync, now);
    if (synced)
    {
        if (n->sync_lock_lost)
        {
            n->announce_reconnect = true;
            n->announce_was_shutdown = n->timeout_actioned;
            n->acked = false;
            n->sync_lock_lost = false;
            n->timeout_actioned = false;
        }
        n->had_sync_lock = true;
    }
    else if (n->had_sync_lock)
    {
        if (!n->sync_lock_lost)
        {
            n->sync_lock_lost = true;
            ++n->sync_losses;
        }
        if (!n->timeout_actioned && (uint32_t)(now - n->sync.when_last_synced_ms) > n->connection_timeout_ms)
        {
            n->ops->safe_state();
            n->timeout_actioned = true;
        }
    }

    if (n->timeout_actioned)
    {
        n->state = DUET_STATE_SAFE;
    }
    else if (!n->bus_active)
    {
        n->state = DUET_STATE_WAIT_BUS;
    }
    else if (n->acked)
    {
        n->state = DUET_STATE_OPERATIONAL;
    }
    else
    {
        n->state = synced ? DUET_STATE_ANNOUNCING : DUET_STATE_SYNCING;
    }

    /* The reference boards announce as soon as the bus is active, not only after the sync lock,
     * so the main board sees us promptly while it is still running config.g. */
    if ((n->state == DUET_STATE_SYNCING || n->state == DUET_STATE_ANNOUNCING)
        && (uint32_t)(now - n->last_announce_ms) >= DUET_STATUS_TICK_MS)
    {
        n->last_announce_ms = now;
        send_announce(n);
    }
}
