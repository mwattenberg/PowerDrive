/*
 * eeprom.c - see eeprom.h
 */
#include "eeprom.h"

#include "cy_pdl.h"

#include "i2c_bus.h"

#define EEPROM_I2C_ADDRESS   0x50u
#define WRITE_CYCLE_POLLS    20u        /* ack polling: up to 20 ms for a 5 ms (max) write cycle */

static bool s_initialised;

bool eeprom_init(void)
{
    s_initialised = i2c_bus_init();
    return s_initialised;
}

bool eeprom_present(void)
{
    return s_initialised && i2c_bus_transfer(EEPROM_I2C_ADDRESS, NULL, 0u, NULL, 0u);
}

bool eeprom_read(uint16_t addr, void *dst, size_t len)
{
    if (!s_initialised || len == 0u || (size_t)addr + len > EEPROM_SIZE_BYTES)
    {
        return false;
    }
    const uint8_t word_addr[2] = { (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFFu) };
    return i2c_bus_transfer(EEPROM_I2C_ADDRESS, word_addr, sizeof word_addr, (uint8_t *)dst, len);
}

/* Wait for the internal write cycle: the device does not acknowledge its address until it is done. */
static bool wait_write_complete(void)
{
    for (unsigned i = 0; i < WRITE_CYCLE_POLLS; ++i)
    {
        if (i2c_bus_transfer(EEPROM_I2C_ADDRESS, NULL, 0u, NULL, 0u))
        {
            return true;
        }
        Cy_SysLib_Delay(1u);
    }
    return false;
}

bool eeprom_write(uint16_t addr, const void *src, size_t len)
{
    const uint8_t *in = (const uint8_t *)src;
    if (!s_initialised || len == 0u || (size_t)addr + len > EEPROM_SIZE_BYTES)
    {
        return false;
    }

    while (len > 0u)
    {
        /* a write may not cross a page boundary, or the address wraps inside the page */
        size_t chunk = EEPROM_PAGE_BYTES - (addr % EEPROM_PAGE_BYTES);
        if (chunk > len)
        {
            chunk = len;
        }

        uint8_t frame[2u + EEPROM_PAGE_BYTES];
        frame[0] = (uint8_t)(addr >> 8);
        frame[1] = (uint8_t)(addr & 0xFFu);
        for (size_t i = 0; i < chunk; ++i)
        {
            frame[2u + i] = in[i];
        }
        /* the stop condition at the end of the transfer starts the write cycle */
        if (!i2c_bus_transfer(EEPROM_I2C_ADDRESS, frame, 2u + chunk, NULL, 0u) || !wait_write_complete())
        {
            return false;
        }

        addr = (uint16_t)(addr + chunk);
        in += chunk;
        len -= chunk;
    }
    return true;
}
