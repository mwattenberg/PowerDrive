/*
 * eeprom.c - see eeprom.h
 */
#include "eeprom.h"

#include "cy_pdl.h"
#include "cybsp.h"

#define EEPROM_I2C_ADDRESS   0x50u
#define I2C_TIMEOUT_MS       5u
#define WRITE_CYCLE_POLLS    20u        /* ack polling: up to 20 ms for a 5 ms (max) write cycle */

static cy_stc_scb_i2c_context_t s_ctx;
static bool s_initialised;

bool eeprom_init(void)
{
    if (Cy_SCB_I2C_Init(I2C_HW, &I2C_config, &s_ctx) != CY_SCB_I2C_SUCCESS)
    {
        return false;
    }
    Cy_SCB_I2C_Enable(I2C_HW);
    s_initialised = true;
    return true;
}

static void stop(void)
{
    (void)Cy_SCB_I2C_MasterSendStop(I2C_HW, I2C_TIMEOUT_MS, &s_ctx);
}

/* Address phase of a transfer: start, device address, 16 bit word address. */
static bool begin_with_address(uint16_t addr)
{
    if (Cy_SCB_I2C_MasterSendStart(I2C_HW, EEPROM_I2C_ADDRESS, CY_SCB_I2C_WRITE_XFER, I2C_TIMEOUT_MS, &s_ctx) != CY_SCB_I2C_SUCCESS)
    {
        stop();
        return false;
    }
    if (Cy_SCB_I2C_MasterWriteByte(I2C_HW, (uint8_t)(addr >> 8), I2C_TIMEOUT_MS, &s_ctx) != CY_SCB_I2C_SUCCESS
        || Cy_SCB_I2C_MasterWriteByte(I2C_HW, (uint8_t)(addr & 0xFFu), I2C_TIMEOUT_MS, &s_ctx) != CY_SCB_I2C_SUCCESS)
    {
        stop();
        return false;
    }
    return true;
}

bool eeprom_present(void)
{
    if (!s_initialised)
    {
        return false;
    }
    const bool ok = Cy_SCB_I2C_MasterSendStart(I2C_HW, EEPROM_I2C_ADDRESS, CY_SCB_I2C_WRITE_XFER, I2C_TIMEOUT_MS, &s_ctx) == CY_SCB_I2C_SUCCESS;
    stop();
    return ok;
}

bool eeprom_read(uint16_t addr, void *dst, size_t len)
{
    uint8_t *out = (uint8_t *)dst;
    if (!s_initialised || len == 0u || (size_t)addr + len > EEPROM_SIZE_BYTES)
    {
        return false;
    }

    if (!begin_with_address(addr))
    {
        return false;
    }
    /* repeated start turns the transfer around into a sequential read */
    if (Cy_SCB_I2C_MasterSendReStart(I2C_HW, EEPROM_I2C_ADDRESS, CY_SCB_I2C_READ_XFER, I2C_TIMEOUT_MS, &s_ctx) != CY_SCB_I2C_SUCCESS)
    {
        stop();
        return false;
    }
    for (size_t i = 0; i < len; ++i)
    {
        const cy_en_scb_i2c_command_t resp = (i + 1u < len) ? CY_SCB_I2C_ACK : CY_SCB_I2C_NAK;     /* NAK ends the read */
        if (Cy_SCB_I2C_MasterReadByte(I2C_HW, resp, &out[i], I2C_TIMEOUT_MS, &s_ctx) != CY_SCB_I2C_SUCCESS)
        {
            stop();
            return false;
        }
    }
    stop();
    return true;
}

/* Wait for the internal write cycle: the device does not acknowledge its address until it is done. */
static bool wait_write_complete(void)
{
    for (unsigned i = 0; i < WRITE_CYCLE_POLLS; ++i)
    {
        const bool ack = Cy_SCB_I2C_MasterSendStart(I2C_HW, EEPROM_I2C_ADDRESS, CY_SCB_I2C_WRITE_XFER, I2C_TIMEOUT_MS, &s_ctx) == CY_SCB_I2C_SUCCESS;
        stop();
        if (ack)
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

        if (!begin_with_address(addr))
        {
            return false;
        }
        for (size_t i = 0; i < chunk; ++i)
        {
            if (Cy_SCB_I2C_MasterWriteByte(I2C_HW, in[i], I2C_TIMEOUT_MS, &s_ctx) != CY_SCB_I2C_SUCCESS)
            {
                stop();
                return false;
            }
        }
        stop();                         /* the stop condition starts the write cycle */
        if (!wait_write_complete())
        {
            return false;
        }

        addr = (uint16_t)(addr + chunk);
        in += chunk;
        len -= chunk;
    }
    return true;
}
