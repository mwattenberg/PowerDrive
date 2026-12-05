/*
 * nvm.h - persistent settings in U16 (24LC64, 8 KB), see Design/04 section 12.4.
 *
 * Every block carries a CRC-32 and a sequence number and is stored twice (A/B). A write always
 * goes to the older copy, and a read uses the valid copy with the newer sequence number, so a power
 * loss in the middle of a write never destroys the previous contents.
 *
 * Layout (byte offsets in the EEPROM):
 *   0x0000  header (32 B)        magic, layout version
 *   0x0020  identity A (32 B)    CAN address and bit timing
 *   0x0040  identity B (32 B)
 *   0x0100  board A (256 B)      reserved: board calibration (C1..C3)
 *   0x0200  board B (256 B)
 *   0x0300  motor A (3 KiB)      reserved: motor calibration (C4..C10)
 *   0x0F00  motor B (3 KiB)
 */
#ifndef NVM_H
#define NVM_H

#include <stdbool.h>
#include <stdint.h>

#include "../duet/duet_wire.h"

typedef struct
{
    uint8_t           can_address;      /* 1..126 */
    bool              timing_valid;     /* false: use the default timing */
    duet_can_timing_t timing;
} nvm_identity_t;

typedef struct
{
    bool     eeprom_present;
    bool     identity_valid;            /* a valid identity block was found */
    uint16_t identity_seq;
    uint32_t read_errors;               /* bad CRC / bad content found while loading */
    uint32_t write_errors;
} nvm_status_t;

/* Initialise the bus and look for the EEPROM. Call once at boot. */
void nvm_init(void);

/* Load the identity. Returns false (leaving `out` untouched) if there is none or it is damaged. */
bool nvm_load_identity(nvm_identity_t *out);

/* Store the identity (to the older of the two copies, writing the header first if needed). */
bool nvm_store_identity(const nvm_identity_t *in);

const nvm_status_t *nvm_status(void);

#endif /* NVM_H */
