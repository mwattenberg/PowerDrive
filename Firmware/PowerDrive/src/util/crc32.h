/*
 * crc32.h - CRC-32 (IEEE 802.3, reflected, poly 0xEDB88320), as used by zlib and Ethernet.
 */
#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

/* Continue a CRC over more data; start with crc = 0. */
uint32_t crc32_update(uint32_t crc, const void *data, size_t len);

#endif /* CRC32_H */
