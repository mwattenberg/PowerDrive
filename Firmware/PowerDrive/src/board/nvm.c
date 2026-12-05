/*
 * nvm.c - see nvm.h
 */
#include "nvm.h"

#include <string.h>

#include "eeprom.h"
#include "../util/crc32.h"

#define NVM_OFFSET_HEADER      0x0000u
#define NVM_OFFSET_IDENTITY_A  0x0020u
#define NVM_OFFSET_IDENTITY_B  0x0040u

#define NVM_MAGIC              0x56524450u      /* "PDRV" */
#define NVM_LAYOUT_VERSION     1u

#define BLOCK_BYTES            32u
#define BLOCK_HEADER_BYTES     8u               /* crc32 (4) | sequence (2) | payload length (2) */
#define BLOCK_PAYLOAD_MAX      (BLOCK_BYTES - BLOCK_HEADER_BYTES)

#define IDENTITY_VERSION       1u
#define IDENTITY_PAYLOAD_LEN   (3u + DUET_CAN_TIMING_WIRE_LEN)    /* version, address, timing_valid, timing */

static nvm_status_t s_status;

void nvm_init(void)
{
    memset(&s_status, 0, sizeof s_status);
    if (eeprom_init())
    {
        s_status.eeprom_present = eeprom_present();
    }
}

/* ---- generic block helpers ---- */

static bool block_read(uint16_t offset, uint16_t *seq, uint8_t *payload, uint16_t *len)
{
    uint8_t raw[BLOCK_BYTES];
    if (!eeprom_read(offset, raw, sizeof raw))
    {
        return false;
    }
    const uint32_t stored_crc = duet_rd32(raw);
    const uint16_t plen = duet_rd16(raw + 6);
    if (plen > BLOCK_PAYLOAD_MAX || stored_crc != crc32_update(0u, raw + 4, BLOCK_BYTES - 4u))
    {
        return false;
    }
    *seq = duet_rd16(raw + 4);
    *len = plen;
    memcpy(payload, raw + BLOCK_HEADER_BYTES, plen);
    return true;
}

static bool block_write(uint16_t offset, uint16_t seq, const uint8_t *payload, uint16_t len)
{
    uint8_t raw[BLOCK_BYTES];
    memset(raw, 0, sizeof raw);
    duet_wr16(raw + 4, seq);
    duet_wr16(raw + 6, len);
    memcpy(raw + BLOCK_HEADER_BYTES, payload, len);
    duet_wr32(raw, crc32_update(0u, raw + 4, BLOCK_BYTES - 4u));
    return eeprom_write(offset, raw, sizeof raw);
}

/* Sequence numbers wrap; "a is newer than b" in modular arithmetic. */
static bool seq_newer(uint16_t a, uint16_t b)
{
    return (int16_t)(uint16_t)(a - b) > 0;
}

static bool header_valid(void)
{
    uint8_t raw[BLOCK_BYTES];
    if (!eeprom_read(NVM_OFFSET_HEADER, raw, sizeof raw))
    {
        return false;
    }
    return duet_rd32(raw) == crc32_update(0u, raw + 4, BLOCK_BYTES - 4u)
        && duet_rd32(raw + 4) == NVM_MAGIC
        && duet_rd16(raw + 8) == NVM_LAYOUT_VERSION;
}

static bool header_write(void)
{
    uint8_t raw[BLOCK_BYTES];
    memset(raw, 0, sizeof raw);
    duet_wr32(raw + 4, NVM_MAGIC);
    duet_wr16(raw + 8, NVM_LAYOUT_VERSION);
    duet_wr32(raw, crc32_update(0u, raw + 4, BLOCK_BYTES - 4u));
    return eeprom_write(NVM_OFFSET_HEADER, raw, sizeof raw);
}

/* ---- identity ---- */

/* Which of the two copies is current, and which should be overwritten next. */
typedef struct
{
    bool     have_a, have_b;
    uint16_t seq_a, seq_b;
    uint8_t  payload_a[BLOCK_PAYLOAD_MAX], payload_b[BLOCK_PAYLOAD_MAX];
    uint16_t len_a, len_b;
} identity_scan_t;

static void identity_scan(identity_scan_t *s)
{
    memset(s, 0, sizeof *s);
    s->have_a = block_read(NVM_OFFSET_IDENTITY_A, &s->seq_a, s->payload_a, &s->len_a);
    s->have_b = block_read(NVM_OFFSET_IDENTITY_B, &s->seq_b, s->payload_b, &s->len_b);
}

static bool identity_decode(const uint8_t *p, uint16_t len, nvm_identity_t *out)
{
    if (len < IDENTITY_PAYLOAD_LEN || p[0] != IDENTITY_VERSION)
    {
        return false;
    }
    nvm_identity_t id;
    id.can_address = p[1];
    id.timing_valid = (p[2] != 0u);
    duet_timing_parse(&id.timing, p + 3, DUET_CAN_TIMING_WIRE_LEN);
    if (id.can_address == 0u || id.can_address >= DUET_BROADCAST_ADDRESS
        || (id.timing_valid && !duet_timing_valid(&id.timing)))
    {
        return false;
    }
    *out = id;
    return true;
}

bool nvm_load_identity(nvm_identity_t *out)
{
    if (!s_status.eeprom_present)
    {
        return false;
    }

    identity_scan_t s;
    identity_scan(&s);

    /* newest valid copy first, falling back to the other if the content does not decode */
    const bool a_first = s.have_a && (!s.have_b || !seq_newer(s.seq_b, s.seq_a));
    nvm_identity_t id;
    bool ok = false;
    if (a_first)
    {
        ok = identity_decode(s.payload_a, s.len_a, &id);
        if (ok) { s_status.identity_seq = s.seq_a; }
        else if (s.have_b && (ok = identity_decode(s.payload_b, s.len_b, &id))) { s_status.identity_seq = s.seq_b; }
    }
    else if (s.have_b)
    {
        ok = identity_decode(s.payload_b, s.len_b, &id);
        if (ok) { s_status.identity_seq = s.seq_b; }
        else if (s.have_a && (ok = identity_decode(s.payload_a, s.len_a, &id))) { s_status.identity_seq = s.seq_a; }
    }

    if ((s.have_a || s.have_b) && !ok)
    {
        ++s_status.read_errors;
    }
    s_status.identity_valid = ok;
    if (ok)
    {
        *out = id;
    }
    return ok;
}

bool nvm_store_identity(const nvm_identity_t *in)
{
    if (!s_status.eeprom_present)
    {
        return false;
    }

    if (!header_valid() && !header_write())
    {
        ++s_status.write_errors;
        return false;
    }

    uint8_t payload[IDENTITY_PAYLOAD_LEN];
    payload[0] = IDENTITY_VERSION;
    payload[1] = in->can_address;
    payload[2] = in->timing_valid ? 1u : 0u;
    duet_timing_serialize(&in->timing, payload + 3);

    identity_scan_t s;
    identity_scan(&s);

    /* overwrite the older (or an invalid) copy; the newer one stays intact until the write is done */
    uint16_t offset;
    uint16_t seq;
    if (!s.have_a && !s.have_b)      { offset = NVM_OFFSET_IDENTITY_A; seq = 1u; }
    else if (!s.have_a)              { offset = NVM_OFFSET_IDENTITY_A; seq = (uint16_t)(s.seq_b + 1u); }
    else if (!s.have_b)              { offset = NVM_OFFSET_IDENTITY_B; seq = (uint16_t)(s.seq_a + 1u); }
    else if (seq_newer(s.seq_a, s.seq_b)) { offset = NVM_OFFSET_IDENTITY_B; seq = (uint16_t)(s.seq_a + 1u); }
    else                             { offset = NVM_OFFSET_IDENTITY_A; seq = (uint16_t)(s.seq_b + 1u); }

    if (!block_write(offset, seq, payload, sizeof payload))
    {
        ++s_status.write_errors;
        return false;
    }

    /* read back through the normal path so a bad write is noticed now, not at the next boot */
    nvm_identity_t check;
    if (!nvm_load_identity(&check) || check.can_address != in->can_address)
    {
        ++s_status.write_errors;
        return false;
    }
    return true;
}

const nvm_status_t *nvm_status(void)
{
    return &s_status;
}
