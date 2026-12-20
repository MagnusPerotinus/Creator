/* GEM field pages. A page may repaint a range of objects, one group,
   or a single cell inside a repeated field. */
#include "page_focus.h"

enum {
    all_cells = -1,         /* draw every cell of a repeated field */
    active_tree = -1,       /* draw_field_page tree argument: repaint the installed page */
    frame_buffer_bytes = 20,
    state_offset = 10,      /* ob_state in a 24-byte GEM OBJECT */
    state_mask = 15,        /* SELECTED | CROSSED | CHECKED | DISABLED */
    format_byte = 0xff,
    button_format = 200,    /* formats from 200 up draw a GEM button's state, not a value */
    checked_button = 201,
    inverted_button = 204,  /* like checked_button, but selected while the value is 0 */
    tall_row = 17,          /* row height of a vertical cell field in high resolution */
    short_row = 9,
    user_line_style = 7     /* VDI USERLINE, the dotted style set by set_default_fill_style */
};

struct page_style {
    bool outline, fill;
};

static struct page_style dialog_style(void)
{
    bool active = st_word(st_dialog_active_word) != 0;
    return (struct page_style){
        active && st_word(st_dialog_layout_word),
        active && st_word(st_dialog_style_word)
    };
}

static void outline(const struct page_cursor *box)
{
    unsigned char points[frame_buffer_bytes];
    draw_frame_points(box->left, box->baseline, box->width, points, box->height);
}

static void fill(const struct page_cursor *box)
{
    fill_object_rectangle(box->left, box->baseline, box->width, box->height);
}

static void render(long value, short format, const struct page_cursor *box, void *tree)
{
    draw_parameter_field(value, format, box->left, box->baseline, (long)st_address(tree), box->item);
}

/* 0x100ED0 set_fill_style
   Fills a rectangle with pattern style 1, then restores style 4 (set_default_fill_style).
   draw_item uses it to shade fields whose GEM object is hidden. */
void set_fill_style(short left, short baseline, short width, short height)
{
    vsf_style(st_word(st_vdi_word), 1);
    fill_frame_pattern(left, (short)(baseline - st_word(st_baseline_word)), width, height);
    vsf_style(st_word(st_vdi_word), 4);
}

/* 0x10184C draw_dialog_value_field */
void draw_dialog_value_field(short field_index)
{
    void *tree = st_cell_pointer(st_page_tree_ptr);
    unsigned char *field = page_descriptor(field_index);
    struct page_cursor box = object_cursor(tree, field_index, descriptor_word(field, field_item));
    /* Layout 2 outlines a group's children even when no dialog is active. */
    if (dialog_style().outline || st_word(st_dialog_layout_word) == 2)
        outline(&box);
    long value = read_field_value(field, st_cell_pointer(st_page_data_long));
    render(value, descriptor_word(field, field_format), &box, tree);
}

/* 0x101626 draw_page_parameter_value
   Redraws one cell of a repeated field with the page index set to that cell. */
void draw_page_parameter_value(short field_index, short cell)
{
    unsigned char *field = page_descriptor(field_index);
    unsigned char *value_field = page_descriptor(descriptor_word(field, cell_descriptor));
    struct page_cursor box = object_cursor(st_cell_pointer(st_page_tree_ptr), field_index,
                                           descriptor_word(field, field_item));
    short left = (short)(box.left + cell * descriptor_word(field, cell_size));
    short displacement = (short)(cell * descriptor_word(field, cell_stride));
    uint32_t data = (uint32_t)st_long(st_page_data_long) + (uint32_t)displacement;
    short previous = st_word(st_page_index_word);
    st_put_word(st_page_index_word, cell);
    long value = read_field_value(value_field, st_pointer(data));
    draw_parameter_field(value, descriptor_word(value_field, field_format), left, box.baseline, 0, 0);
    st_put_word(st_page_index_word, previous);
}

/* 0x1016CC draw_page_field
   Draws a horizontal cell field: one cell, or with cell < 0 every cell up to the object's right edge. */
void draw_page_field(short field_index, short cell)
{
    void *tree = st_cell_pointer(st_page_tree_ptr);
    unsigned char *field = page_descriptor(field_index);
    struct page_cursor box = object_cursor(tree, field_index, descriptor_word(field, field_item));
    unsigned char *value_field = page_descriptor(descriptor_word(field, cell_descriptor));
    short format = descriptor_word(value_field, field_format);
    short step = descriptor_word(field, cell_size);
    short stride = descriptor_word(field, cell_stride);
    short right = (short)(box.left + box.width);
    uint32_t data = (uint32_t)st_long(st_page_data_long);
    if (cell >= 0) {
        data += (uint32_t)(short)(cell * stride);
        box.left = (short)(box.left + cell * step);
    }
    if (dialog_style().fill)
        fill(&box);
    box.width = (short)(step - st_word(st_horizontal_inset_word));
    compute_field_drawing_bounds(box.width, box.height, value_field);
    short previous = st_word(st_page_index_word);
    st_put_word(st_page_index_word, 0);
    do {
        if (dialog_style().outline && (format & format_mask) != character_format)
            outline(&box);
        render(read_field_value(value_field, st_pointer(data)), format, &box, tree);
        data += (uint32_t)stride;
        box.left = (short)(box.left + step);
        st_put_word(st_page_index_word, (short)(st_word(st_page_index_word) + 1));
    } while (cell < 0 && step > 0 && box.left < right);
    st_put_word(st_page_index_word, previous);
}

/* 0x101400 draw_field_page_item
   Draws a field group: shows its target subtree over the source object, draws all children or
   only child draw_mode, then hides the subtree again. */
short draw_field_page_item(short field_index, short draw_mode)
{
    unsigned char *group = page_descriptor(field_index);
    short target = descriptor_word(group, group_target);
    object_unhide(target, st_cell_pointer(st_page_tree_ptr));
    short previous = st_word(st_data_offset_word);
    prepare_field_page_item(field_index);
    /* A negative item number makes fill_object_rectangle clear that object's rectangle. */
    if (st_word(st_page_hidden_word) && st_word(st_dialog_active_word))
        fill_object_rectangle((short)-descriptor_word(group, field_item), 0, 0, 0);

    short first = descriptor_word(group, first_child);
    short count = descriptor_word(group, child_count);
    if (draw_mode != all_cells) {
        first = (short)(first + draw_mode);
        count = 1;
    }
    short end = (short)(first + count);
    for (short index = first; index < end; ++index) {
        unsigned char *child = page_descriptor(index);
        if (descriptor_word(child, field_flags) == horizontal_cells) {
            draw_page_field(index, all_cells);
        } else {
            if (descriptor_word(child, field_format) & drag_top_flag)
                size_field_from_object(index);
            draw_dialog_value_field(index);
        }
    }
    st_put_word(st_data_offset_word, previous);
    return object_hide(target, st_cell_pointer(st_page_tree_ptr));
}

static void draw_column(struct page_cursor box, void *tree, unsigned char *field, void *fields,
                        uint32_t data, struct page_style style)
{
    short step = descriptor_word(field, cell_size);
    /* The lower resolution uses half-height rows. The ST writes the
       adjusted size back so mouse selection follows the new geometry. */
    if (st_word(st_resolution_word) != high_resolution && step == tall_row) {
        step = short_row;
        be_write16(field + cell_size, short_row);
    }
    unsigned char *value_field = field_at(fields, descriptor_word(field, cell_descriptor));
    short stride = descriptor_word(field, cell_stride);
    short bottom = (short)(box.baseline + box.height);
    short format = descriptor_word(value_field, field_format);
    short height = (short)(step - st_word(st_vertical_inset_word));
    compute_field_drawing_bounds(box.width, height, value_field);
    if (style.fill)
        fill(&box);
    box.height = height;
    /* Columns leave the row count in the page index. */
    st_put_word(st_page_index_word, 0);
    do {
        if (style.outline)
            outline(&box);
        render(read_field_value(value_field, st_pointer(data)), format, &box, tree);
        data += (uint32_t)stride;
        box.baseline = (short)(box.baseline + step);
        st_put_word(st_page_index_word, (short)(st_word(st_page_index_word) + 1));
    } while (step > 0 && box.baseline < bottom);
}

/* While a dialog is active, a button is only redrawn when its GEM state disagrees with the value. */
static void draw_button_state(long value, short format, const struct page_cursor *box, void *tree)
{
    if (st_word(st_dialog_active_word)) {
        if (format == inverted_button) {
            value = !value;
            format = checked_button;
        }
        short state = descriptor_word(page_object(tree, box->item), state_offset);
        if (((state & state_mask) != 0) == (value != 0))
            return;
    }
    render(value, format, box, tree);
}

static void draw_item(void *tree, void *fields, uint32_t data, short index, short cell, struct page_style style)
{
    unsigned char *field = field_at(fields, index);
    short item = descriptor_word(field, field_item);
    struct page_cursor box = object_cursor(tree, index, item);
    if (descriptor_word(page_object(tree, item), object_flags) & object_hidden) {
        set_fill_style(box.left, box.baseline, box.width, box.height);
        if (style.outline)
            outline(&box);
        return;
    }
    st_put_word(st_selected_page_word, index);
    long value = read_field_value(field, st_pointer(data));
    short format = descriptor_word(field, field_format);
    if ((format & format_byte) >= button_format) {
        draw_button_state(value, format, &box, tree);
        return;
    }
    switch (descriptor_word(field, field_flags)) {
    case horizontal_cells:
        draw_page_field(index, cell);
        break;
    case vertical_cells:
        draw_column(box, tree, field, fields, data, style);
        break;
    case field_group:
        draw_field_page_item(index, all_cells);
        break;
    default:
        compute_field_drawing_bounds(box.width, box.height, field);
        if (style.outline)
            outline(&box);
        if (style.fill)
            fill(&box);
        render(value, format, &box, tree);
        break;
    }
}

/* Runs the page's layout hook, if enabled, with st_page_values_word cleared during the call. */
static void update_layout(void)
{
    if (!st_word(st_page_layout_word))
        return;
    typedef void layout_fn(void);
    layout_fn *layout = (layout_fn *)(uintptr_t)st_cell_pointer(st_page_layout_hook);
    st_put_word(st_page_values_word, 0);
    layout();
    st_put_word(st_page_values_word, 1);
}

/* 0x101002 draw_field_page
   Draws the fields of a page; high:low is the ST address of the page data. */
void draw_field_page(long tree, short count, long fields, short high, short low, short index)
{
    short previous_offset = st_word(st_data_offset_word);
    st_put_word(st_data_offset_word, 0);
    vsl_type(st_word(st_vdi_word), 1);
    short boxed = st_word(st_boxed_text_word);
    st_put_word(st_boxed_text_word, 0);

    short first = 0;
    short cell = all_cells;
    if (tree == active_tree) {
        /* Repaint from the requested index to the end of the current page. */
        first = count;
        count = st_word(st_page_count_word);
        tree = st_long(st_page_tree_ptr);
    } else if (count < 0) {
        /* A negative count selects one field and optionally one cell. */
        first = (short)-count;
        count = (short)(first + 1);
        cell = index;
    } else {
        update_layout();
    }
    struct page_style style = dialog_style();
    uint32_t data = ((uint32_t)high << word_bits_in_long) | (uint16_t)low;
    for (short item = first; item < count; ++item)
        draw_item(st_pointer((uint32_t)tree), st_pointer((uint32_t)fields), data, item, cell, style);

    st_put_word(st_boxed_text_word, boxed);
    vsl_type(st_word(st_vdi_word), user_line_style);
    st_put_word(st_data_offset_word, previous_offset);
}

/* 0x100FAE redraw_page_preserving_field */
void redraw_page_preserving_field(short first)
{
    short selected = st_word(st_selected_page_word);
    long data = st_long(st_page_data_long);
    draw_field_page(active_tree, first, st_long(st_page_table_long),
                    (short)((uint32_t)data >> word_bits_in_long), (short)data, 0);
    short item = descriptor_word(page_descriptor(selected), field_item);
    st_put_word(st_selected_page_word, selected);
    update_page_field_size(item < 0 ? (short)-item : selected);
}

/* 0x1013DA redraw_field_page_with_data */
void redraw_field_page_with_data(void *data)
{
    uint32_t address = st_address(data);
    st_put_long(st_page_data_long, (long)address);
    draw_field_page(st_long(st_page_tree_ptr), st_word(st_page_count_word), st_long(st_page_table_long),
                    (short)(address >> word_bits_in_long), (short)address, 0);
}
