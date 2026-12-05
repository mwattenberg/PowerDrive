/*
 * crc32.c - bitwise CRC-32; small and fast enough for the few hundred bytes of NVM data.
 */
#include "crc32.h"

uint32_t crc32_update(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    while (len-- > 0u)
    {
        crc ^= *p++;
        for (unsigned bit = 0; bit < 8u; ++bit)
        {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}
