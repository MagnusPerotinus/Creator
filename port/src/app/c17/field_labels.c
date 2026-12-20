/* Supporting operations for parameter labels, fonts and channel masks. */
#include "field_edit.h"

/* 0x1002F2 draw_text_from_resource */
short draw_text_from_resource(short left, short baseline, void *resource_key)
{
    return draw_field_text(left, baseline, find_text(resource_key));
}

/* 0x10620C prepare_three_digit_glyphs */
void prepare_three_digit_glyphs(long address)
{
    st_put_long(st_digit_buffer_long, address);
    remap_digit_glyphs(3, st_pointer((uint32_t)address));
}

/* 0x10630A collapse_matching_channel_bits */
void collapse_matching_channel_bits(short channel_mask, short byte_offset, short channel_index,
                                    void *encoded_bits, void *length_out)
{
    /* Walk backwards to the first mismatch or the initial zero marker.
       The text bytes encode the channel flags in their low bits. */
    unsigned char *bytes = encoded_bits;
    if (!channel_index)
        bytes[0] = 0;
    unsigned char *cursor = bytes + byte_offset;
    while (*cursor && (*cursor & 1) == test_channel_mask_bit(channel_index, channel_mask)) {
        be_write16(length_out, (uint16_t)(be_read16(length_out) - 1));
        ++channel_index;
        --cursor;
    }
}

/* 0x12C6E0 select_screen_font */
short select_screen_font(short tall)
{
    enum { glyph_pointer = 0x4c, normal_height = 16, small_height = 8 }; /* 0x4C: GEM font header dat_table */
    unsigned char *font = st_cell_pointer(tall ? st_font_tall_ptr : st_font_small_ptr);
    st_put_word(st_cell_height_word, tall ? normal_height : small_height);
    st_put_long(st_glyph_data_long, (long)be_read32(font + glyph_pointer));
    return tall;
}
