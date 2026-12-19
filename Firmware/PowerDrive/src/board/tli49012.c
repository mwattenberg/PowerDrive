/*
 * tli49012.c - see tli49012.h
 */
#include "tli49012.h"

#include "cy_pdl.h"
#include "cybsp.h"

#define WAIT_LIMIT       50000u     /* polling iterations before giving up on the FIFO (a frame takes ~7 us) */

static cy_stc_scb_spi_context_t s_ctx;
static bool s_initialised;
static tli49012_stats_t s_stats;

volatile uint8_t g_tli_tx[4], g_tli_rx[4];   /* last frame, bring-up debug */

uint8_t tli49012_crc8(const uint8_t *data, unsigned len)
{
    uint8_t crc = 0xFFu;                                /* seed */
    for (unsigned i = 0; i < len; ++i)
    {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8u; ++bit)
        {
            crc = (uint8_t)((crc & 0x80u) ? ((crc << 1) ^ 0x1Du) : (crc << 1));
        }
    }
    return (uint8_t)(crc ^ 0xFFu);                      /* final XOR */
}

bool tli49012_init(void)
{
    if (!s_initialised)
    {
        if (Cy_SCB_SPI_Init(SPI_HW, &SPI_config, &s_ctx) != CY_SCB_SPI_SUCCESS)
        {
            return false;
        }
        Cy_SCB_SPI_SetActiveSlaveSelect(SPI_HW, CY_SCB_SPI_SLAVE_SELECT0);
        Cy_SCB_SPI_Enable(SPI_HW);
        s_initialised = true;
    }
    return true;
}

/* One 32 bit frame as two 16 bit words, nCS low throughout (both words are queued before the first one finishes, so
 * the hardware does not release nCS in between). */
static bool exchange(const uint8_t tx[4], uint8_t rx[4])
{
    Cy_SCB_SPI_ClearRxFifo(SPI_HW);
    (void)Cy_SCB_SPI_Write(SPI_HW, (uint32_t)((tx[0] << 8) | tx[1]));
    (void)Cy_SCB_SPI_Write(SPI_HW, (uint32_t)((tx[2] << 8) | tx[3]));

    unsigned guard = WAIT_LIMIT;
    while (Cy_SCB_SPI_GetNumInRxFifo(SPI_HW) < 2u && guard > 0u)
    {
        --guard;
    }
    if (guard == 0u)
    {
        return false;
    }
    const uint32_t w0 = Cy_SCB_SPI_Read(SPI_HW);
    const uint32_t w1 = Cy_SCB_SPI_Read(SPI_HW);
    rx[0] = (uint8_t)(w0 >> 8);
    rx[1] = (uint8_t)w0;
    rx[2] = (uint8_t)(w1 >> 8);
    rx[3] = (uint8_t)w1;

    /* let nCS rise and stay high a moment before the next frame (datasheet: nCS high time between frames) */
    guard = WAIT_LIMIT;
    while (!Cy_SCB_SPI_IsTxComplete(SPI_HW) && guard > 0u)
    {
        --guard;
    }
    Cy_SysLib_DelayUs(1u);
    return true;
}

/* Build the request, run the frame, check the response CRC and record the status. */
static bool transact(uint8_t reg, bool write, uint16_t data, uint8_t clear_status, uint16_t *result)
{
    if (!s_initialised)
    {
        return false;
    }

    uint8_t tx[4];
    tx[0] = (uint8_t)(((reg & 0x7Fu) << 1) | (write ? 1u : 0u));
    if (write)
    {
        tx[1] = (uint8_t)(data >> 8);
        tx[2] = (uint8_t)data;
    }
    else
    {
        tx[1] = 0x00u;
        tx[2] = clear_status;
    }
    tx[3] = tli49012_crc8(tx, 3u);

    uint8_t rx[4];
    ++s_stats.frames;
    if (!exchange(tx, rx))
    {
        ++s_stats.timeouts;
        return false;
    }

    /* bring-up debug: raw bytes of the last frame, readable through J-Link / PowerBench */
    for (unsigned i = 0; i < 4u; i++) { g_tli_tx[i] = tx[i]; g_tli_rx[i] = rx[i]; }

    /* the response CRC covers the request's 7 bit address (with a leading zero) and the three response bytes */
    const uint8_t covered[4] = { (uint8_t)(tx[0] >> 1), rx[0], rx[1], rx[2] };
    if (tli49012_crc8(covered, sizeof covered) != rx[3])
    {
        ++s_stats.crc_errors;                           /* also how the sensor flags a read it could not serve */
        return false;
    }

    s_stats.status = rx[0];
    if ((rx[0] & TLI49012_ST_OFC) != 0u || (rx[0] & TLI49012_ST_LFOK) == 0u)
    {
        ++s_stats.frame_errors;                         /* data is fine, but the sensor saw a damaged request */
    }
    if (result != NULL)
    {
        *result = (uint16_t)((rx[1] << 8) | rx[2]);
    }
    return true;
}

bool tli49012_read_register(uint8_t reg, uint16_t *data, uint8_t clear_status)
{
    return transact(reg, false, 0u, clear_status, data);
}

bool tli49012_write_register(uint8_t reg, uint16_t data)
{
    return transact(reg, true, data, 0u, NULL);
}

bool tli49012_read_angle(uint16_t *counts)
{
    return tli49012_read_register(TLI49012_REG_ANGLE, counts, 0u);
}

bool tli49012_read_velocity(int16_t *counts, float *rpm)
{
    uint16_t raw;
    if (!tli49012_read_register(TLI49012_REG_VELOCITY, &raw, 0u))
    {
        return false;
    }
    *counts = (int16_t)raw;
    if (rpm != NULL)
    {
        *rpm = (float)(int16_t)raw * (60.0f * 40.0e6f / 268435456.0f);
    }
    return true;
}

const tli49012_stats_t *tli49012_stats(void)
{
    return &s_stats;
}
