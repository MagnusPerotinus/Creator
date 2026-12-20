/* Arrangement entries occupy four six-byte events. The final two carry
   the name, sharing the last word with the second channel mask. */
#include "creator_c.h"
#include "arrange_name.h"
#include "st_memory.h"
#include <stdbool.h>
#include <string.h>

enum {
    event_size = 6,
    first_bar = 0x1e00,
    tick_mask = 0xfffff,
    name_length = 9,
    character_count = 14,
    channel_eight = 0x0080,
    channel_sixteen = 0x8000,
    channel_payload = 0x7f7f,
    header_eight = 0x01000000,
    header_sixteen = 0x02000000,
    extension_flags = 7,
    high_bit = 0x80,
    high_byte = 0xff00
};

static const uint32_t extension_bit = 0x80000000u;

/* 0x111850 read_arrange_entry */
void read_arrange_entry(void)
{
    st_set_cursor(st_cursor_value() + event_size);
    be_write32(atari_mem + st_entry_offset_long, (uint32_t)decode_arrange_event());
    st_set_cursor(st_cursor_value() - event_size);
    st_run_cursor(st_decode_callback);
    uint32_t tick = be_read32(st_cell_pointer(st_tick_ptr));
    be_write32(atari_mem + st_entry_time_long, tick - first_bar - be_read32(atari_mem + st_entry_offset_long));
}

/* 0x111890 write_arrange_entry */
void write_arrange_entry(void)
{
    uint32_t tick = be_read32(atari_mem + st_entry_offset_long) + be_read32(atari_mem + st_entry_time_long);
    be_write32(st_cell_pointer(st_tick_ptr), tick + first_bar);
    st_run_cursor(st_encode_callback);
    st_set_cursor(st_cursor_value() + event_size);
    store_arrange_position((long)be_read32(atari_mem + st_entry_offset_long));
    st_set_cursor(st_cursor_value() - event_size);
}

/* 0x1118D0 store_arrange_position */
void store_arrange_position(long relative_tick)
{
    unsigned char *event = st_pointer(st_cursor_value());
    uint16_t channels = be_read16(atari_mem + st_channels_first_word);
    uint32_t head = extension_bit | (((uint32_t)relative_tick + first_bar) & tick_mask);

    /* Each channel byte has seven payload bits. The two high bits
       travel separately in the extension header. */
    if (channels & channel_eight)
        head |= header_eight;
    if (channels & channel_sixteen)
        head |= header_sixteen;
    be_write32(event, head);
    be_write16(event + 4, channels);
    if (event[2 * event_size] & high_bit)
        be_write16(event + 2 * event_size + 4, be_read16(atari_mem + st_channels_second_word));
}

/* 0x11191C decode_arrange_event */
long decode_arrange_event(void)
{
    const unsigned char *event = st_pointer(st_cursor_value());
    st_run_cursor(st_decode_callback);
    uint32_t head = be_read32(event);
    uint16_t channels = be_read16(event + 4) & channel_payload;
    if (head & header_eight)
        channels |= channel_eight;
    if (head & header_sixteen)
        channels |= channel_sixteen;
    be_write16(atari_mem + st_channels_first_word, channels);
    be_write16(atari_mem + st_channels_second_word, be_read16(event + 2 * event_size + 4));
    return (long)(head & tick_mask) - first_bar;
}

/* 0x11196E read_arrange_entry_name */
void read_arrange_entry_name(void *destination)
{
    unsigned char *name = destination;
    uint32_t saved = st_cursor_value();
    st_set_cursor(saved + 2 * event_size);
    read_event_chars(name);
    st_set_cursor(st_cursor_value() + event_size);
    be_write16(atari_mem + st_arrange_text_word, 0);
    read_event_chars(name + event_size);
    be_write16(atari_mem + st_arrange_text_word, 1);
    name[name_length] = 0;
    st_set_cursor(saved);
}

static void store_name(unsigned char *name, bool complete_records)
{
    uint32_t saved = st_cursor_value();
    st_set_cursor(saved + 2 * event_size);
    name[name_length] = 0;
    pad_and_terminate_text(name_length, ' ', name);
    write_event_chars(name);
    st_set_cursor(st_cursor_value() + event_size);

    /* A full ST record carries two more bytes after the terminator.
       These remain in decoded words even after restoring the channel mask. */
    unsigned char tail[event_size] = {0};
    memcpy(tail, name + event_size, complete_records ? event_size : name_length - event_size);
    unsigned char *last = st_pointer(st_cursor_value());
    uint16_t channels = be_read16(last + 4);
    write_event_chars(tail);
    be_write16(last + 4, channels);
    be_write16(last, be_read16(last) | high_bit);
    st_set_cursor(saved);
}

/* 0x1119B6 write_arrange_entry_text */
void write_arrange_entry_text(void *text)
{
    store_name(text, false);
}

void write_arrange_name_records(unsigned char name[static arrange_name_bytes])
{
    store_name(name, true);
}

/* 0x111A0C encode_event_character */
short encode_event_character(short character)
{
    /* CMP.B compares raw bytes, including extended characters above 127.
       MOVE.B replaces only the low byte of D0. */
    for (unsigned index = 0; index < character_count; ++index) {
        if ((uint8_t)character == atari_mem[st_inputs_byte + index])
            return (short)((character & high_byte) | atari_mem[st_codes_byte + index]);
    }
    return character;
}

/* 0x111A2C write_event_chars */
short write_event_chars(void *source)
{
    const unsigned char *text = source;
    unsigned char *status = st_cell_pointer(st_status_ptr);
    unsigned char *flags = st_cell_pointer(st_flags_ptr);
    short last = 0;
    be_write16(flags, 0);
    for (short index = 0; index < event_size; ++index) {
        uint8_t value = text[index];
        if ((value & high_bit) && be_read16(atari_mem + st_event_text_word))
            value = (uint8_t)encode_event_character(value);
        be_write16(status + index * 2, (uint16_t)(int8_t)value);
        if (!text[index] && !be_read16(flags))
            be_write16(flags, index);
        if (text[index] != ' ')
            last = index;
    }
    if (!be_read16(flags))
        be_write16(flags, event_size);
    st_run_cursor(st_encode_callback);
    return (short)(last + 1);
}

/* 0x111AAE read_event_chars */
short read_event_chars(void *destination)
{
    unsigned char *text = destination;
    st_run_cursor(st_decode_callback);
    uint16_t length = be_read16(st_cell_pointer(st_flags_ptr));
    /* The loader returns a three-bit extension mask. The last name
       record can have all three bits set when both channels are marked. */
    if (!length || length > extension_flags)
        return 1;

    const unsigned char *status = st_cell_pointer(st_status_ptr);
    for (unsigned index = 0; index < event_size; ++index) {
        int8_t code = (int8_t)status[index * 2 + 1];
        /* The original indexed addressing mode sign-extends the byte. */
        if (code < ' ' && be_read16(atari_mem + st_event_text_word))
            text[index] = atari_mem[st_decode_table_long + code];
        else if (code >= 'A' && be_read16(st_cell_pointer(st_upper_ptr)))
            text[index] = (uint8_t)code | high_bit;
        else
            text[index] = (uint8_t)code;
    }
    if (be_read16(atari_mem + st_arrange_text_word))
        text[length + 1] = 0;
    return 0;
}
