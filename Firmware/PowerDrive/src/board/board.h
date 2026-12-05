/*
 * board.h - small board-level services used by the protocol layer.
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

/* Power stage off immediately. Must be safe to call from any context, repeatedly. */
void board_emergency_stop(void);

/* Connection to the master lost beyond the timeout: bring the drive to a safe state. */
void board_safe_state(void);

/* Reset the MCU. Does not return. */
void board_reset(void);

/* 16 byte unique ID: the 64 bit die ID, little endian, zero padded. */
void board_unique_id(uint8_t id[16]);

#endif /* BOARD_H */
