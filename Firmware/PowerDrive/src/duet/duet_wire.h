/*
 * duet_wire.h - Duet 3 CAN expansion protocol: wire-format definitions.
 *
 * Clean implementation from the wire format documented in
 * Design/04_firmware_duet_can.md. No Duet3D source code is included or linked.
 * All multi-byte fields are little-endian; payloads are handled as byte
 * buffers with explicit accessors, never by casting to packed structs.
 */
#ifndef DUET_WIRE_H
#define DUET_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ---- addresses ---- */
#define DUET_MASTER_ADDRESS       0u
#define DUET_BROADCAST_ADDRESS    127u
#define DUET_DEFAULT_ADDRESS      50u     /* A=51, B=52, Z1=53, Z2=54, E=55 after M952 */

/* ---- CAN identifier (29 bit) ----
 *  28..16 message type | 15 response | 14..8 source | 7 unused | 6..0 destination */
static inline uint32_t duet_id_make(uint16_t type, bool response, uint8_t src, uint8_t dst)
{
    return ((uint32_t)(type & 0x1FFFu) << 16) | ((uint32_t)(response ? 1u : 0u) << 15)
         | ((uint32_t)(src & 0x7Fu) << 8) | (uint32_t)(dst & 0x7Fu);
}
static inline uint16_t duet_id_type(uint32_t id)     { return (uint16_t)((id >> 16) & 0x1FFFu); }
static inline bool     duet_id_response(uint32_t id) { return ((id >> 15) & 1u) != 0u; }
static inline uint8_t  duet_id_src(uint32_t id)      { return (uint8_t)((id >> 8) & 0x7Fu); }
static inline uint8_t  duet_id_dst(uint32_t id)      { return (uint8_t)(id & 0x7Fu); }

/* ---- message types (13 bit; lower number = higher bus priority) ---- */
enum
{
    DUET_MSG_EMERGENCY_STOP             = 0,
    DUET_MSG_STARTUP                    = 10,
    DUET_MSG_CONTROLLED_STOP            = 20,
    DUET_MSG_TIME_SYNC                  = 30,
    DUET_MSG_POWER_FAILING              = 40,
    DUET_MSG_STOP_MOVEMENT              = 45,
    DUET_MSG_INSERT_HICCUP              = 46,
    DUET_MSG_REVERT_POSITION            = 47,
    DUET_MSG_MOVEMENT_LINEAR_SHAPED     = 52,
    DUET_MSG_EVENT                      = 102,
    DUET_MSG_INPUT_STATE_CHANGED_V2     = 106,
    DUET_MSG_SET_ADDRESS_AND_TIMING     = 2010,
    DUET_MSG_RESET                      = 2012,
    DUET_MSG_START_CLOSED_LOOP_DATA     = 4015,
    DUET_MSG_STANDARD_REPLY             = 4510,
    DUET_MSG_DRIVERS_STATUS_REPORT      = 4519,
    DUET_MSG_CLOSED_LOOP_DATA           = 4523,
    DUET_MSG_ANNOUNCE_V1                = 4525,
    DUET_MSG_BOARD_STATUS_REPORT_V1     = 4530,
    DUET_MSG_M569                       = 6018,
    DUET_MSG_M915                       = 6020,
    DUET_MSG_SET_DRIVER_STATES          = 6023,
    DUET_MSG_RETURN_INFO                = 6024,
    DUET_MSG_UPDATE_FIRMWARE            = 6025,
    DUET_MSG_ACKNOWLEDGE_ANNOUNCE       = 6038,
    DUET_MSG_M569P1                     = 6041,
    DUET_MSG_SET_STEPS_PER_MM           = 6042,
    DUET_MSG_SET_MOTOR_CURRENTS         = 6043,
    DUET_MSG_SET_PRESSURE_ADVANCE_V1    = 6044,
    DUET_MSG_SET_STANDSTILL_CURRENT     = 6045,
    DUET_MSG_M569P2                     = 6050,
    DUET_MSG_M569P6                     = 6051,
    DUET_MSG_M569P7                     = 6052,
    DUET_MSG_M569P4                     = 6056,
    DUET_MSG_SET_INPUT_SHAPING_V1       = 6062,
    DUET_MSG_ENABLE_STALL_ENDSTOP       = 6065,
    DUET_MSG_M111                       = 6066,
    DUET_MSG_SET_PRESSURE_ADVANCE_V2    = 6070,
    DUET_MSG_SET_CONNECTION_TIMEOUT     = 6071
};

/* ---- request IDs (12 bit, first field of most configuration requests) ---- */
#define DUET_REQID_MASK           0x0FFFu
#define DUET_REQID_NO_REPLY       0x0FFEu   /* sender does not want a reply */
#define DUET_REQID_ACCEPT_ALWAYS  0x0FFFu   /* used for error replies to malformed requests */

/* ---- result codes carried in a standard reply (GCodeResult) ---- */
enum
{
    DUET_RESULT_NOT_FINISHED  = 0,
    DUET_RESULT_OK            = 1,
    DUET_RESULT_WARNING       = 2,
    DUET_RESULT_ERROR         = 4,
    DUET_RESULT_NOT_SUPPORTED = 5,
    DUET_RESULT_BAD_PARAM     = 8
};

/* ---- returnInfo request types ---- */
enum
{
    DUET_INFO_FIRMWARE_VERSION = 0,
    DUET_INFO_BOARD_NAME       = 1,
    DUET_INFO_BOOTLOADER_NAME  = 4,
    DUET_INFO_UNIQUE_ID        = 5,
    DUET_INFO_DIAGNOSTICS_0    = 100
};

/* ---- time ---- */
#define DUET_STEP_CLOCK_HZ        750000u   /* master step clock = 48 MHz / 64 */
#define DUET_TICKS_PER_MS         750u

/* ---- payload accessors (little-endian) ---- */
static inline uint16_t duet_rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, sizeof v); return v; }
static inline uint32_t duet_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, sizeof v); return v; }
static inline void duet_wr16(uint8_t *p, uint16_t v) { memcpy(p, &v, sizeof v); }
static inline void duet_wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, sizeof v); }

/* ---- CAN FD frame length coding ---- */
/* Round a payload length up to the next length a CAN FD frame can carry. */
static inline uint8_t duet_padded_len(size_t len)
{
    if (len <= 8u)  { return (uint8_t)len; }
    if (len <= 12u) { return 12u; }
    if (len <= 16u) { return 16u; }
    if (len <= 20u) { return 20u; }
    if (len <= 24u) { return 24u; }
    if (len <= 32u) { return 32u; }
    if (len <= 48u) { return 48u; }
    return 64u;
}
/* DLC code (0..15) to byte count */
static inline uint8_t duet_dlc_to_len(uint32_t dlc)
{
    static const uint8_t tbl[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64 };
    return tbl[dlc & 0xFu];
}
/* Byte count (already a valid CAN FD length) to DLC code */
static inline uint8_t duet_len_to_dlc(uint8_t len)
{
    if (len <= 8u)  { return len; }
    if (len <= 12u) { return 9u; }
    if (len <= 16u) { return 10u; }
    if (len <= 20u) { return 11u; }
    if (len <= 24u) { return 12u; }
    if (len <= 32u) { return 13u; }
    if (len <= 48u) { return 14u; }
    return 15u;
}

/* ---- CAN bit timing as carried in setAddressAndNormalTiming (M952) ----
 * Expressed in time quanta of the 48 MHz Duet CAN clock. Wire layout (10 bytes):
 *   u16 period | u16 nTseg1 | u16 nJumpWidth | u16 (dataRateMultiplier:4, dTseg1:8, spare:4) | u16 (dJumpWidth:8, spare:8)
 * period = quanta per bit; nTseg1 = quanta from the start of the bit to the sample point, minus 1
 * (so Duet's default 36 puts the sample point 37 quanta into a 48 quanta bit). */
#define DUET_CAN_CLOCK_HZ           48000000u
#define DUET_CAN_TIMING_WIRE_LEN    10u
#define DUET_CAN_TIMING_UNSET       0xFFFFu

typedef struct
{
    uint16_t period;
    uint16_t n_tseg1;
    uint16_t n_jump_width;
    uint8_t  data_rate_mult;    /* data rate / nominal rate - 1; 0 or 0x0F = no bit rate switching */
    uint8_t  d_tseg1;
    uint8_t  d_jump_width;
} duet_can_timing_t;

static inline void duet_timing_default(duet_can_timing_t *t)
{
    t->period = 48u;            /* 1 Mbit/s */
    t->n_tseg1 = 36u;           /* sample point 77 % */
    t->n_jump_width = 11u;
    t->data_rate_mult = 0u;
    t->d_tseg1 = 0u;
    t->d_jump_width = 0u;
}

/* Quanta available for tseg2 (after sync segment and tseg1). */
static inline uint16_t duet_timing_tseg2(const duet_can_timing_t *t)
{
    return (uint16_t)(t->period - 1u - t->n_tseg1);
}

/* Usable on the PSOC CAN-FD controller at prescaler 1: nominal tseg1 2..256 and tseg2 2..128 quanta
 * (the controller stores them minus 1 and needs a non-zero value), jump width 1..tseg2. */
static inline bool duet_timing_valid(const duet_can_timing_t *t)
{
    if (t->period < 8u || t->period > 385u || t->n_tseg1 < 2u || t->n_tseg1 > (uint16_t)(t->period - 3u))
    {
        return false;
    }
    const uint16_t tseg2 = duet_timing_tseg2(t);
    return t->n_tseg1 <= 256u && tseg2 >= 2u && tseg2 <= 128u
        && t->n_jump_width >= 1u && t->n_jump_width <= tseg2;
}

/* `avail` is the number of bytes present; main boards before RRF 3.7 omit the data phase fields. */
static inline void duet_timing_parse(duet_can_timing_t *t, const uint8_t *p, size_t avail)
{
    t->period = duet_rd16(p + 0);
    t->n_tseg1 = duet_rd16(p + 2);
    t->n_jump_width = duet_rd16(p + 4);
    t->data_rate_mult = 0u;
    t->d_tseg1 = 0u;
    t->d_jump_width = 0u;
    if (avail >= DUET_CAN_TIMING_WIRE_LEN)
    {
        const uint16_t w = duet_rd16(p + 6);
        t->data_rate_mult = (uint8_t)(w & 0xFu);
        t->d_tseg1 = (uint8_t)((w >> 4) & 0xFFu);
        t->d_jump_width = (uint8_t)(duet_rd16(p + 8) & 0xFFu);
    }
}

static inline void duet_timing_serialize(const duet_can_timing_t *t, uint8_t *p)
{
    duet_wr16(p + 0, t->period);
    duet_wr16(p + 2, t->n_tseg1);
    duet_wr16(p + 4, t->n_jump_width);
    duet_wr16(p + 6, (uint16_t)((t->data_rate_mult & 0xFu) | ((uint16_t)t->d_tseg1 << 4)));
    duet_wr16(p + 8, (uint16_t)t->d_jump_width);
}

#endif /* DUET_WIRE_H */
