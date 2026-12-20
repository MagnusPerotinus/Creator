/* Unaligned Atari data in C17 and C++ code. */
#ifndef CREATOR_ST_BYTES_H
#define CREATOR_ST_BYTES_H

#include <stdint.h>

static inline uint16_t be_read16(const void *pointer)
{
    const uint8_t *bytes = (const uint8_t *)pointer;
    return (uint16_t)((bytes[0] << 8) | bytes[1]);
}
static inline uint32_t be_read32(const void *pointer)
{
    const uint8_t *bytes = (const uint8_t *)pointer;
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) | bytes[3];
}
static inline void be_write16(void *pointer, uint16_t raw_value)
{
    uint8_t *bytes = (uint8_t *)pointer;
    bytes[0] = (uint8_t)(raw_value >> 8);
    bytes[1] = (uint8_t)raw_value;
}
static inline void be_write32(void *pointer, uint32_t raw_value)
{
    uint8_t *bytes = (uint8_t *)pointer;
    bytes[0] = (uint8_t)(raw_value >> 24);
    bytes[1] = (uint8_t)(raw_value >> 16);
    bytes[2] = (uint8_t)(raw_value >> 8);
    bytes[3] = (uint8_t)raw_value;
}

#endif
