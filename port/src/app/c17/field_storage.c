/* A page can store several independent settings in one byte or word.
   The multiplier selects a digit in a mixed-radix encoding. */
#include "field_edit.h"

enum {
    storage_mask = 3,        /* field flags bits 0-1: size of the stored value */
    word_storage = 0,
    byte_storage = 1,
    long_storage = 2,
    top_bit = 0x8000,        /* multiplier 0x8000: an on/off flag in bit 15 of a word */
    compact_label = 0x4000,  /* format flag: the label under a slider is only 10 pixels high */
    compact_height = 10,
    inset_unit = 128         /* st_draw_inset_word is in 1/128 pixel per value step */
};

/* 0x102CF6 compute_field_drawing_bounds */
void compute_field_drawing_bounds(short width, short height, void *descriptor)
{
    short limit = st_word(st_draw_limit_word);
    short spare = width > limit ? (short)(width - limit) : 0;
    st_put_word(st_field_center_word, spare >> 1);
    st_put_word(st_draw_width_word, width > limit ? limit : width);

    short format = descriptor_word(descriptor, field_format);
    if (format != slider_format) {
        short label = (format & compact_label) ? compact_height : st_word(st_font_height_word);
        height = (short)(height - label);
    }
    short minimum = descriptor_word(descriptor, field_minimum);
    short range = (short)(descriptor_word(descriptor, field_maximum) - minimum);
    st_put_word(st_field_height_word, height);
    st_put_word(st_draw_format_word, minimum);
    /* The ST divides a signed 16-bit intermediate. A fixed value has
       no travel, so give it a zero inset. */
    st_put_word(st_draw_inset_word, range ? (short)(height * inset_unit) / range : 0);
}

/* Negative offsets select the auxiliary bytes. For a repeated item
   the selection moves by the distance from the page to the current row. */
static unsigned char *field_storage(const void *descriptor, uint32_t page)
{
    short offset = descriptor_word(descriptor, field_offset);
    if (offset >= 0) {
        short displacement = (short)(offset + st_word(st_data_offset_word));
        return st_pointer(page + (uint32_t)displacement);
    }
    uint32_t address = (uint32_t)st_long(st_selection_long) - (uint32_t)offset;
    if (descriptor_word(descriptor, field_item) < 0)
        address += page - (uint32_t)st_long(st_page_data_long);
    return st_pointer(address);
}

static short storage_kind(const void *descriptor)
{
    return (short)(descriptor_word(descriptor, field_flags) & storage_mask);
}

/* 0x102D66 read_page_field_word */
short read_page_field_word(short field_index)
{
    return (short)read_field_value(page_descriptor(field_index), st_cell_pointer(st_page_data_long));
}

/* 0x102D86 read_field_value */
long read_field_value(void *descriptor, void *page_data)
{
    const unsigned char *data = field_storage(descriptor, st_address(page_data));
    uint16_t scale = (uint16_t)descriptor_word(descriptor, field_multiplier);
    uint16_t maximum = (uint16_t)(descriptor_word(descriptor, field_maximum) * scale);
    uint16_t raw = 0;
    switch (storage_kind(descriptor)) {
    case long_storage:
        return (long)be_read32(data);
    case byte_storage:
        if (descriptor_word(descriptor, field_minimum) < 0)
            return (int8_t)*data;
        raw = *data;
        break;
    case word_storage:
        raw = be_read16(data);
        if (scale == top_bit)
            return (raw & top_bit) != 0;
        if ((scale == 1 && raw <= maximum) || descriptor_word(descriptor, field_minimum) < 0)
            return (short)raw;
        break;
    default:
        return 0;
    }
    uint16_t span = (uint16_t)(maximum + scale);
    if (!scale)
        return 0;
    return (span ? raw % span : raw) / scale;
}

/* 0x102E36 write_field_value */
void write_field_value(long descriptor, long page_data, short high_word, short low_word, long context, short field_index)
{
    unsigned char *field = st_pointer((uint32_t)descriptor);
    short scale = descriptor_word(field, field_multiplier);
    long previous = read_field_value(field, st_pointer((uint32_t)page_data));
    st_put_long(st_previous_field_long, previous);
    unsigned char *data = field_storage(field, (uint32_t)page_data);
    long value = (long)(((uint32_t)(uint16_t)high_word << word_bits_in_long) | (uint16_t)low_word);
    long scaled = pc_lmul(value, scale);
    /* Subtract only the old digit, leaving adjacent settings intact. */
    uint32_t delta = (uint32_t)scaled - (uint32_t)pc_lmul(previous, scale);
    switch (storage_kind(field)) {
    case word_storage:
        be_write16(data, (uint16_t)(be_read16(data) + delta));
        break;
    case byte_storage:
        *data = (unsigned char)(*data + delta);
        break;
    case long_storage:
        be_write32(data, (uint32_t)scaled);
        break;
    default:
        return;
    }
    if (st_word(st_page_change_word)) {
        typedef void change_fn(long, short, void *, void *, long);
        change_fn *changed = (change_fn *)(uintptr_t)st_cell_pointer(st_field_change_hook);
        changed(value, field_index, field, data, context);
    }
}
