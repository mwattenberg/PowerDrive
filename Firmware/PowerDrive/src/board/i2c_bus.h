/*
 * i2c_bus.h - the internal I2C bus (SCB2, P7.0 SCL / P7.1 SDA): XDP720 eFuse (PMBus) and the EEPROM share it.
 * Main-loop context only; all transfers block. One master context, so the devices must not be used from interrupts.
 */
#ifndef I2C_BUS_H
#define I2C_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cy_pdl.h"

/* Start the I2C master (idempotent). Returns false if the peripheral could not be initialised. */
bool i2c_bus_init(void);

/* Write len bytes to a 7-bit address, optionally followed by a repeated start and a read of rlen bytes.
 * Returns false on NAK or timeout (a stop is always sent). */
bool i2c_bus_transfer(uint8_t addr7, const uint8_t *wr, size_t wlen, uint8_t *rd, size_t rlen);

#endif /* I2C_BUS_H */
