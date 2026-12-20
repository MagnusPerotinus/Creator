/* Standard MIDI File numbers are big endian. Variable lengths use seven bits per byte. */
#include "song_files.h"

enum { more_bytes = 0x80, septet = 0x7f, group_bits = 7, maximum_groups = 4 };

static short read_groups(uint32_t *result, long available)
{
    uint32_t number = 0;
    short count = 0;
    for (;;) {
        if (count >= available)
            return 0;
        short value = read_file_buffered(0);
        if (value < 0)
            return 0;
        number = (number << group_bits) | (uint32_t)(value & septet);
        ++count;
        if (!(value & more_bytes))
            break;
        if (count == maximum_groups) {
            count = 0;
            break;
        }
    }
    *result = number;
    return count;
}

/* 0x12D9C4 read_variable_length */
short read_variable_length(void *result)
{
    uint32_t number = 0;
    short count = read_groups(&number, maximum_groups);
    be_write32(result, number);
    return count;
}

bool midi_read_length(long *remaining, uint32_t *number)
{
    short count = read_groups(number, *remaining);
    *remaining -= count;
    return count != 0;
}

/* 0x12DFC8 write_variable_length */
void write_variable_length(long value)
{
    unsigned char groups[maximum_groups];
    int count = 0;
    groups[count++] = (unsigned char)(value & septet);
    while (value > septet && count < maximum_groups) {
        value >>= group_bits;
        groups[count++] = (unsigned char)(more_bytes | (value & septet));
    }
    while (count)
        write_file_byte(groups[--count]);
}

/* 0x12DF9E write_file_bytes */
void write_file_bytes(short count, void *data)
{
    const unsigned char *bytes = data;
    for (int index = 0; index < count; ++index) {
        if (write_file_byte(bytes[index]))
            break;
    }
}

/* 0x12DF74 write_file_24bit */
void write_file_24bit(long value)
{
    unsigned char bytes[4];
    be_write32(bytes, (uint32_t)value);
    write_file_bytes(3, bytes + 1);
}

/* 0x12DF8C write_file_long */
void write_file_long(long value)
{
    unsigned char bytes[4];
    be_write32(bytes, (uint32_t)value);
    write_file_bytes(4, bytes);
}
