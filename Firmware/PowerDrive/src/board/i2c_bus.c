/*
 * i2c_bus.c - see i2c_bus.h
 */
#include "i2c_bus.h"

#include "cybsp.h"

#define I2C_TIMEOUT_MS   5u

static cy_stc_scb_i2c_context_t s_ctx;
static bool s_initialised;

bool i2c_bus_init(void)
{
    if (!s_initialised)
    {
        if (Cy_SCB_I2C_Init(I2C_HW, &I2C_config, &s_ctx) != CY_SCB_I2C_SUCCESS)
        {
            return false;
        }
        Cy_SCB_I2C_Enable(I2C_HW);
        s_initialised = true;
    }
    return true;
}

bool i2c_bus_transfer(uint8_t addr7, const uint8_t *wr, size_t wlen, uint8_t *rd, size_t rlen)
{
    bool ok = Cy_SCB_I2C_MasterSendStart(I2C_HW, addr7, CY_SCB_I2C_WRITE_XFER, I2C_TIMEOUT_MS, &s_ctx) == CY_SCB_I2C_SUCCESS;

    for (size_t i = 0; ok && i < wlen; ++i)
    {
        ok = Cy_SCB_I2C_MasterWriteByte(I2C_HW, wr[i], I2C_TIMEOUT_MS, &s_ctx) == CY_SCB_I2C_SUCCESS;
    }

    if (ok && rlen > 0u)
    {
        /* repeated start turns the transfer around; NAK on the last byte ends the read */
        ok = Cy_SCB_I2C_MasterSendReStart(I2C_HW, addr7, CY_SCB_I2C_READ_XFER, I2C_TIMEOUT_MS, &s_ctx) == CY_SCB_I2C_SUCCESS;
        for (size_t i = 0; ok && i < rlen; ++i)
        {
            const cy_en_scb_i2c_command_t resp = (i + 1u < rlen) ? CY_SCB_I2C_ACK : CY_SCB_I2C_NAK;
            ok = Cy_SCB_I2C_MasterReadByte(I2C_HW, resp, &rd[i], I2C_TIMEOUT_MS, &s_ctx) == CY_SCB_I2C_SUCCESS;
        }
    }

    (void)Cy_SCB_I2C_MasterSendStop(I2C_HW, I2C_TIMEOUT_MS, &s_ctx);
    return ok;
}
