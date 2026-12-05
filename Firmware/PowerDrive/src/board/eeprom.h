/*
 * eeprom.h - driver for U16, the 24LC64 (8 KB) I2C EEPROM on the internal bus (SCB2).
 *
 * 7-bit address 0x50, 16 bit word address, 32 byte pages, 5 ms write cycle. All calls block
 * and must run in main-loop context.
 */
#ifndef EEPROM_H
#define EEPROM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EEPROM_SIZE_BYTES   8192u
#define EEPROM_PAGE_BYTES   32u

/* Start the I2C master. Returns false if the peripheral could not be initialised. */
bool eeprom_init(void);

/* True if the EEPROM acknowledges its address. */
bool eeprom_present(void);

bool eeprom_read(uint16_t addr, void *dst, size_t len);

/* Writes across page boundaries as needed and waits for each write cycle to complete. */
bool eeprom_write(uint16_t addr, const void *src, size_t len);

#endif /* EEPROM_H */
