/* Parameters share the ST formatter's text area. The historical byte
   labels start at the third byte, after the leading space and sign. */
#ifndef CREATOR_PARAMETER_H
#define CREATOR_PARAMETER_H

#include "field_edit.h"

struct parameter {
    long value, context;
    short format, left, baseline, item;
};

enum {
    text_columns = 16,
    label_width = 8,
    decimal = 10,
    /* number_to_text right-aligns in nine bytes, after the sign. */
    three_digits = 5,
    two_digits = 6,
    one_digit = 7,
    binary = 2,
    channel_bits = 15,
    /* draw_parameter_field format numbers. */
    short_transform = 0xa3,
    timecode_format = 0x43,
    bar_number_format = 0x47,
    fraction_format = 0x4a,
    millisecond_format = 0x3d,
    seconds_format = 0x41,
    grid_delay = 0x1e1,
    plain_delay = 0x16,
    glyph_delay = 0x17,     /* like plain_delay, drawn with the remapped digit glyphs */
    delay_format = 0x18,    /* a grid value, or milliseconds when st_delay_ms_word is set */
    /* Offsets in atari_mem (ST 0x13xxxx data). display_division is a two-character text
       drawn before a grid denominator or power of two; the sync_* entries are resource text
       keys for find_text, shown when resolve_sync_time_reference fails with error 1, 2, 3+. */
    display_division = 0x317f6,
    sync_missing = 0x31856,
    sync_unresolved = 0x31859,
    sync_too_far = 0x3185c
};

static inline unsigned char *parameter_buffer(void)
{
    return atari_mem + st_buffer_byte;
}

static inline unsigned char *text_byte(int index)
{
    return parameter_buffer() + 1 + index;
}

static inline short field_text(struct parameter field, void *text)
{
    return draw_field_text(field.left, field.baseline, text);
}

static inline short field_number(struct parameter field, int offset, short number, short skip)
{
    return draw_number_field(st_word(st_vdi_word), (short)(field.left + offset), field.baseline, number, skip);
}

static inline short field_digits(struct parameter field, int offset, short number, short skip)
{
    return draw_number_field_zero_filled(st_word(st_vdi_word), (short)(field.left + offset),
                                         field.baseline, number, skip);
}

short draw_time_parameter(struct parameter field);
short draw_label_parameter(struct parameter field);
short draw_grid_label(struct parameter field, bool extended);
short draw_status_label(struct parameter field);
short draw_decimal_label(struct parameter field, short skip);
short draw_note_label(struct parameter field, unsigned char *names);
short draw_channel_label(struct parameter field);
short draw_hex_label(struct parameter field, bool prefix);
short draw_character_label(struct parameter field, bool small);
short draw_denominator(struct parameter field);

#endif
