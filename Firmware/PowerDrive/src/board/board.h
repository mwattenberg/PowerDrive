/*
 * board.h - small board-level services used by the protocol layer.
 */
#ifndef BOARD_H
#define BOARD_H

#include <stddef.h>
#include <stdint.h>

#include "../duet/duet_wire.h"

/* Power stage off immediately. Must be safe to call from any context, repeatedly. */
void board_emergency_stop(void);

/* Connection to the master lost beyond the timeout: bring the drive to a safe state. */
void board_safe_state(void);

/* Reset the MCU. Does not return. */
void board_reset(void);

/* 16 byte unique ID: the 64 bit die ID, little endian, zero padded. */
void board_unique_id(uint8_t id[16]);

/* Persist a new CAN address (0 = unchanged) and/or CAN timing (NULL = unchanged), merging with what
 * is already stored. They take effect after the next reset. */
bool board_store_identity(uint8_t new_address, const duet_can_timing_t *timing);

/* One line about the persistent storage state (for M122). */
void board_nvm_summary(char *buf, size_t cap);

/* A few lines describing the drive, for M122. */
void board_drive_summary(char *buf, size_t cap);

#endif /* BOARD_H */
