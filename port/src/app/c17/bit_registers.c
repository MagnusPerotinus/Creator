/* The byte-code adder exposes both its sum and the carry into each bit.
   Each carry occupies one big-endian word in the caller's work area. */
#include "creator_c.h"
#include "st_memory.h"
#include <string.h>

enum { high_bit = 31, carry_bytes = 64 };

/* 0x124248 combine_bit_register_level: the carry into bit `level` of left + right, found recursively
   from the lower bits; `ready` marks the levels already computed. */
short combine_bit_register_level(short level, long left, long right, void *carries, void *ready)
{
    unsigned char *carry = carries;
    unsigned char *valid = ready;
    if (!be_read16(valid + 2 * level)) {
        short incoming = 0;
        if (level > 0) {
            short lower = (short)(level - 1);
            short previous = combine_bit_register_level(lower, left, right, carry, valid);
            int ones = (int)(((uint32_t)left >> lower) & 1u) + (int)(((uint32_t)right >> lower) & 1u);
            incoming = (short)(ones + previous > 1);
        }
        be_write16(carry + 2 * level, (uint16_t)incoming);
        be_write16(valid + 2 * level, 1);
    }
    return (short)be_read16(carry + 2 * level);
}

static void add_bits(short bit, long left, long right, unsigned char *sum,
                     unsigned char *carry, unsigned char *valid)
{
    if (bit == high_bit) {
        be_write32(sum, 0);
        memset(carry, 0, carry_bytes);
        memset(valid, 0, carry_bytes);
    }
    for (; bit >= 0; --bit) {
        unsigned incoming = (unsigned)combine_bit_register_level(bit, left, right, carry, valid);
        unsigned different = ((uint32_t)left ^ (uint32_t)right) >> bit;
        if ((different ^ incoming) & 1u)
            set_long_bit((char)bit, sum);
    }
}

/* 0x1242D2 combine_bit_registers */
void combine_bit_registers(short pass, short bit, long first, void *sum, void *carries,
                           long flags, long second, long extra)
{
    unsigned char *valid = st_pointer((uint32_t)flags);
    add_bits(bit, second, extra, sum, carries, valid);
    if (!pass)
        add_bits(high_bit, first, (long)be_read32(sum), sum, carries, valid);
}
