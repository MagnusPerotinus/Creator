/* Field selection uses the top bit of a value byte. The lower seven
   bits control the height of the bar in the sixteen groups of sixteen. */
#include "creator_c.h"
#include "editor_input.h"

enum {
    selection_item = 20, selection_start = 0x1d10, group_count = 16, group_size = 16,
    group_gap = 10, value_mask = 0x7f, selected_bit = 0x80,
    high_shift = 3, medium_shift = 4, base_field = 0x128, flag_masks = 0x142
};

/* 0x1175AA draw_field_selection_bars */
void draw_field_selection_bars(void)
{
    struct OBJECT *tree = (struct OBJECT *)st_cell_pointer(st_page_tree_ptr);
    objc_offset(tree, selection_item, atari_mem + st_selection_bars_x_word, atari_mem + st_selection_bars_y_word);
    st_put_word(st_selection_bars_y_word, st_word(st_selection_bars_y_word) + st_word(st_font_height_word));
    const unsigned char *values = st_cell_pointer(st_selection_long) + selection_start;
    short left = (short)(st_word(st_selection_bars_x_word) + 2);
    for (int group = 0; group < group_count; ++group) {
        for (int index = 0; index < group_size; ++index) {
            unsigned shift = st_word(st_resolution_word) == high_resolution ? high_shift : medium_shift;
            short height = (short)((*values++ & value_mask) >> shift);
            draw_vertical_bar(left, st_word(st_selection_bars_y_word), st_word(st_font_height_word), height, 1, 0);
            ++left;
        }
        left = (short)(left + group_gap);
    }
}

static short selection_base(void)
{
    return (short)be_read16(st_cell_pointer(st_page_table_long) + base_field);
}

/* 0x11854A test_field_selection_bit */
short test_field_selection_bit(short field_offset)
{
    /* The read uses a 16-bit displacement. The write below uses the full difference. */
    short index = (short)(field_offset - selection_base());
    return (short)(st_cell_pointer(st_selection_long)[index] & selected_bit);
}

/* 0x11856C set_field_selection_bit */
void set_field_selection_bit(short field_offset, short selected)
{
    int index = field_offset - selection_base();
    unsigned char *value = st_cell_pointer(st_selection_long) + index;
    if (selected)
        *value |= selected_bit;
    else
        *value &= value_mask;
}

/* 0x11858E update_flag_by_index */
void update_flag_by_index(short enabled, short index, void *flags)
{
    unsigned char *byte = flags;
    unsigned char mask = atari_mem[st_selection_table_words + flag_masks + index];
    if (enabled)
        *byte |= mask;
    else
        *byte &= (unsigned char)~mask;
}
