/* GEM field pages use seven separate big-endian output words. Keep them
   at the call boundary and use a single cursor while selecting a cell. */
#ifndef CREATOR_PAGE_FOCUS_H
#define CREATOR_PAGE_FOCUS_H

#include "field_edit.h"

enum {
    /* The three parameter words have distinct roles for groups and cells. */
    first_child = field_minimum,
    child_count = field_maximum,
    group_target = field_multiplier,
    cell_descriptor = field_minimum,
    cell_stride = field_maximum,
    cell_size = field_multiplier,
    /* Values of the field_flags word. */
    horizontal_cells = 3,
    vertical_cells = 4,
    field_group = 5,
    skip_field = 0x1000,      /* format bit: the field is drawn but never focused or edited */
    character_format = 0x1a,  /* one text character per cell */
    /* Offsets in a 24-byte GEM OBJECT: ob_flags, ob_x, ob_y, ob_width, ob_height. */
    object_flags = 8,
    object_left = 16,
    object_top = 18,
    object_width = 20,
    object_height = 22,
    object_hidden = 0x80,     /* HIDETREE */
    /* draw_frame_and_check_dongle actions: draw the focus frame, remove it. */
    frame_select = 1,
    frame_clear = 3,
    /* Key handler results: Return, a key for the page's key hook, Shift+Return. */
    key_accept = -99,
    key_unhandled = -98,
    key_shift_accept = -97,
    /* st_field_input_word: mouse_input is 1 (field_edit.h). */
    keyboard_input = 2,
    idle_input = 3,
    /* Edit modes of edit_selected_page_field; 0..3 are the arrow directions. */
    initial_focus = -1,
    backspace_cell = -2,
    delete_cell = -3,
    clear_cells = -4,
    insert_cell = -5,
    move_left = 0,
    move_right = 1,
    move_up = 2,
    move_down = 3
};

struct page_cursor {
    short item, index, left, baseline, width, height, offset;
};

static inline unsigned char *field_at(void *fields, short index)
{
    return (unsigned char *)fields + index * field_bytes;
}

static inline unsigned char *page_object(void *tree, short item)
{
    return (unsigned char *)tree + item * item_size;
}

static inline short field_type(const void *field)
{
    return (short)(descriptor_word(field, field_format) & format_mask);
}

static inline short output_word(long address)
{
    return (short)be_read16(st_pointer((uint32_t)address));
}

static inline void set_output(long address, short value)
{
    be_write16(st_pointer((uint32_t)address), (uint16_t)value);
}

static inline void save_cursor(const struct page_cursor *cursor, long object_out, long index_out,
                               long x_out, long y_out, long width_out, long height_out, long offset_out)
{
    set_output(object_out, cursor->item);
    set_output(index_out, cursor->index);
    set_output(x_out, cursor->left);
    set_output(y_out, cursor->baseline);
    set_output(width_out, cursor->width);
    set_output(height_out, cursor->height);
    set_output(offset_out, cursor->offset);
}

struct object_bounds {
    short left, top, width, height;
};

static inline struct object_bounds measure_object(void *tree, short item)
{
    unsigned char left[2] = {0}, top[2] = {0};
    objc_offset(tree, item, left, top);
    const unsigned char *object = page_object(tree, item);
    return (struct object_bounds){
        (short)be_read16(left), (short)be_read16(top),
        descriptor_word(object, object_width), descriptor_word(object, object_height)
    };
}

static inline struct page_cursor object_cursor(void *tree, short index, short item)
{
    struct object_bounds box = measure_object(tree, item);
    return (struct page_cursor){
        item, index, box.left, (short)(box.top + st_word(st_baseline_word)), box.width, box.height, 0
    };
}

/* A repeated field specifies a cell size, a byte stride and an index
   into the same table for the descriptor of the value itself. */
static inline void select_cell(struct page_cursor *cursor, const void *field, short cell)
{
    short size = descriptor_word(field, cell_size);
    st_put_word(st_page_index_word, cell);
    cursor->index = descriptor_word(field, cell_descriptor);
    cursor->offset = (short)(cell * descriptor_word(field, cell_stride));
    if (descriptor_word(field, field_flags) == horizontal_cells) {
        cursor->left = (short)(cursor->left + cell * size);
        cursor->width = (short)(size - st_word(st_horizontal_inset_word));
    } else {
        cursor->baseline = (short)(cursor->baseline + cell * size);
        cursor->height = (short)(size - st_word(st_vertical_inset_word));
    }
}

static inline void report_page_value(long value)
{
    if (st_word(st_page_value_word)) {
        typedef void value_fn(long);
        value_fn *report = (value_fn *)(uintptr_t)st_cell_pointer(st_field_value_hook);
        report(value);
    }
    restore_mouse_shape((short)value);
}

#endif
