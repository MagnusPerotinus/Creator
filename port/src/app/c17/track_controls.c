/* Track dialogs share field descriptors with the GEM object tree. */
#include "page_focus.h"

#include <stdarg.h>

/* source_right, destination_left, destination_right: byte offsets of x2, and of
   the destination x1 and x2, in a VDI copy rectangle (pxyarray).
   indirect_list: set_objects_hidden flag; the field numbers come from a word list.
   transpose_fields: byte offset of the field table in st_length_fields_words.
   transpose_dialog: resource tree number; transpose_data: song header offset. */
enum {
    transpose_count = 6, redraw_margin = 3, source_right = 4, destination_left = 8, destination_right = 12,
    indirect_list = 0x100, transpose_fields = 0xae * 2, transpose_dialog = 21, transpose_data = 0x42
};

/* Set the hidden flag of a page field's object; redraw the page if it changed
   while the page values are on screen. */
static void show_field(void *tree, short index, int hidden)
{
    unsigned char *fields = st_cell_pointer(st_page_table_long);
    short item = descriptor_word(field_at(fields, index), field_item);
    unsigned char *flags = page_object(tree, item) + object_flags;
    int previous = be_read16(flags);
    if ((previous & object_hidden) == hidden)
        return;
    be_write16(flags, (uint16_t)((previous & ~object_hidden) | hidden));
    if (st_word(st_page_values_word)) {
        uint32_t data = (uint32_t)st_long(st_page_data_long);
        draw_field_page((long)st_address(tree), (short)-index, st_long(st_page_table_long),
                        (short)(data >> word_bits_in_long), (short)data, 0);
    }
}

/* A zero field number terminates both lists. Direct arguments are promoted
   to int, while indirect entries are stored in the ST's byte order. */
/* 0x100F12 set_objects_hidden */
void set_objects_hidden(int flags, ...)
{
    void *tree = st_cell_pointer(st_page_tree_ptr);
    va_list values = {0};
    va_start(values, flags);
    const unsigned char *list = NULL;
    if (flags & indirect_list) {
        list = va_arg(values, unsigned char *);
        flags &= UINT8_MAX;
    }
    for (;;) {
        short index = list ? (short)be_read16(list) : (short)va_arg(values, int);
        if (!index)
            break;
        show_field(tree, index, flags ? object_hidden : 0);
        if (list)
            list += 2;
    }
    va_end(values);
}

/* 0x10467E draw_object_text_padded */
void draw_object_text_padded(short length, short item, void *text, void *tree)
{
    objc_offset(tree, item, atari_mem + st_padded_x_word, atari_mem + st_padded_y_word);
    short baseline = (short)(st_word(st_baseline_word) + st_word(st_padded_y_word));
    draw_text_padded(length, st_word(st_padded_x_word), baseline, text);
}

/* 0x11571A edit_disable_transpose */
void edit_disable_transpose(void)
{
    void *data = st_pointer((uint32_t)svc_14(transpose_data));
    run_dialog_default(transpose_dialog, 0, 0, atari_mem + st_length_fields_words + transpose_fields, data, transpose_count);
}

/* 0x117FB8 update_panel_object_visibility
   Show (action 0) or hide an object and redraw it with a small margin; both_buttons
   only redraws. Returns 0 when the visibility was already right. */
short update_panel_object_visibility(short action, short item, void *tree)
{
    if (action != both_buttons) {
        short hidden = action ? object_hidden : 0;
        if (object_flags_test(item, object_hidden, tree) == hidden)
            return 0;
        set_tree_objects_hidden(hidden, (long)st_address(tree), item, 0);
    }
    unsigned char left[2] = {0}, top[2] = {0}, width[2] = {0}, height[2] = {0};
    object_rectangle(item, tree, left, (long)st_address(top), (long)st_address(width), (long)st_address(height));
    objc_draw(tree, 0, gem_depth, (short)(be_read16(left) - redraw_margin), (short)(be_read16(top) - redraw_margin),
              (short)(be_read16(width) + 2 * redraw_margin), (short)(be_read16(height) + 2 * redraw_margin));
    return 1;
}

/* 0x12C602 copy_raster_block */
void copy_raster_block(short unused_x, short unused_y, long coordinates, short source_high,
                       short source_low, long destination)
{
    (void)unused_x;
    (void)unused_y;
    unsigned char *points = st_pointer((uint32_t)coordinates);
    int width = be_read16(points + source_right) - be_read16(points);
    be_write16(points + destination_right, (uint16_t)(be_read16(points + destination_left) + width));
    uint32_t source = ((uint32_t)(uint16_t)source_high << word_bits_in_long) | (uint16_t)source_low;
    vro_cpyfm(st_word(st_vdi_word), 3, (void *)points, /* mode 3: replace */ (void *)st_pointer(source),
              (void *)st_pointer((uint32_t)destination));
}

/* 0x12FBD0 set_tree_objects_hidden */
void set_tree_objects_hidden(short hide, long tree_address, ...)
{
    void *tree = st_pointer((uint32_t)tree_address);
    va_list values = {0};
    va_start(values, tree_address);
    for (;;) {
        short item = (short)va_arg(values, int);
        if (!item)
            break;
        if (hide)
            object_set_flags(item, object_hidden, tree);
        else
            object_clear_flags(item, object_hidden, tree);
    }
    va_end(values);
}
