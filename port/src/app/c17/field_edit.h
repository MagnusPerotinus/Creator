/* The GEM item, limits and format are big-endian words in a 14-byte
   field record. Some pages also supply 32-bit bounds in the panel. */
#ifndef CREATOR_FIELD_EDIT_H
#define CREATOR_FIELD_EDIT_H

#include "song_panel.h"

enum {
    word_bits_in_long = 16,
    field_bytes = 14,
    field_item = 0,
    field_offset = 2,
    field_minimum = 4,
    field_maximum = 6,
    field_multiplier = 8,
    field_format = 10,
    field_flags = 12,
    format_mask = 0x1ff,
    drag_top_flag = 0x200,
    drag_value_flag = 0x2000,
    mouse_input = 1,
    channel_format = 0x0d,
    slider_format = 0x29,
    tempo_digits = 0xa4,
    position_limit = 32000,
    time_limit = 32001,
    tempo_limit = 32002,
    signed_limit = 32003,
    minute_format = 0x32,
    locator_format = 0x3c,
    editor_format = 0x42,
    length_format = 0x46,
    short_position_format = 0x48,
    arrange_start_format = 0x4c,
    arrange_end_format = 0x4d,
    bars_width = 36,
    first_time_separator = 18
};

static inline short descriptor_word(const void *descriptor, int offset)
{
    return (short)be_read16((const unsigned char *)descriptor + offset);
}

static inline unsigned char *page_descriptor(short index)
{
    return st_cell_pointer(st_page_table_long) + index * field_bytes;
}

static inline bool mouse_edit(void)
{
    return st_word(st_field_input_word) == mouse_input;
}

static inline void store_modal_value(long descriptor, long page, long value, long context, short index)
{
    if (st_word(st_modal_input_word))
        write_field_value(descriptor, page, (short)((uint32_t)value >> word_bits_in_long), (short)value, context, index);
}

static inline void draw_other_field(long value, short format, short left, short baseline, long context)
{
    if (!left)
        return;
    if (st_word(st_track_height_word) != st_word(st_font_height_word))
        set_font_for_32_tracks();
    draw_parameter_field(value, format, left, baseline, context, 0);
    restore_parameter_font();
}

#endif
