/* Mouse and keyboard entry share the same packed page and descriptor
   addresses. Negative results are commands for the outer dialog loop. */
#include "page_focus.h"

enum {
    value_edited = 0x1267,   /* enter_value result: a value was changed (distinct from all key_* results) */
    /* st_page_key_word option bits. page_keypad: keypad Enter, and keypad 0 while no number is
       being typed, go to the page's key hook. page_cancel: so do Backspace and Esc. */
    page_keypad = 2,
    page_cancel = 4,
    /* ST scan codes in the high byte of a GEM key code. */
    keypad_enter = 0x7200,
    keypad_zero = 0x7000,
    no_navigation = -6,      /* the key is not a navigation or text-editing key */
    decimal_base = 10,
    arrow_left = 0x4b00,
    arrow_right = 0x4d00,
    arrow_up = 0x4800,
    arrow_down = 0x5000,
    backspace_scan = 0x0e00,
    delete_scan = 0x5300,
    escape_scan = 0x0100,
    insert_scan = 0x5200,
    /* Formats that display value + 1, so a typed digit is stored one lower. */
    one_based_choice = 0x15,
    one_based_number = 0x19
};

static void clear_frame(short mode, const struct page_cursor *cursor)
{
    /* The original call carries the old rectangle in reverse order. */
    draw_frame_and_check_dongle(mode, frame_clear, cursor->height, cursor->width, cursor->baseline, cursor->left);
}

static void change_page_value(long value, short step, unsigned char *field, void *tree,
                              const struct page_cursor *cursor, uint32_t data)
{
    long result = change_field_value(value, step, (long)st_address(field), cursor->left, cursor->baseline,
                                     0, 0, (long)st_address(tree), cursor->item, (long)data);
    report_page_value(result);
}

/* Handles a click on a GEM object that is not an editable cell. Alternate+Shift moves the object
   (modifiers > alternate_key); with st_dialog_option_word set, a hit group's layout is edited. */
static short click_item(short item, short modifiers, void *fields, long index_out)
{
    struct page_cursor empty = {0};
    if (!st_word(st_dialog_option_word)) {
        if (modifiers > alternate_key && item >= 0) {
            clear_frame((short)(modifiers - alternate_key), &empty);
            return move_dialog_object(item);
        }
    } else if (st_word(st_field_hit_word)) {
        clear_frame(frame_clear, &empty);
        short group = st_word(st_active_page_word);
        set_output(index_out, group);
        item = edit_dialog_layout(descriptor_word(field_at(fields, group), field_item), 1);
        if (st_word(st_active_page_word) >= st_word(st_page_count_word))
            set_output(index_out, (short)(st_word(st_page_count_word) - 1));
    }
    return item;
}

/* 0x101D6E field_page_click
   Moves the focus frame to the clicked cell and changes its value with the mouse step.
   Returns 0 after an edit, or the GEM object number / -1 when no editable cell was hit. */
short field_page_click(short field_count, void *tree, void *fields, long page_data, long object_out,
                       long index_out, long x_out, long y_out, long width_out, long height_out, long offset_out)
{
    unsigned char left[2] = {0}, baseline[2] = {0}, width[2] = {0}, height[2] = {0};
    short item = find_page_field_at_mouse(field_count, st_word(st_mouse_x_word), st_word(st_mouse_y_word),
                                          tree, fields, object_out, index_out, (long)st_address(left),
                                          (long)st_address(baseline), (long)st_address(width), (long)st_address(height),
                                          offset_out);
    short modifiers = (short)(st_word(st_event_keys_word) & (alternate_key | shift_keys));
    if (item)
        return click_item(item, modifiers, fields, index_out);

    hide_mouse();
    short step = mouse_value_step();
    struct page_cursor cursor = {
        output_word(object_out), output_word(index_out), (short)be_read16(left), (short)be_read16(baseline),
        (short)be_read16(width), (short)be_read16(height), output_word(offset_out)
    };
    if (cursor.left != output_word(x_out) || cursor.baseline != output_word(y_out)) {
        clear_frame(frame_clear, &cursor);
        draw_frame_and_check_dongle(frame_select, frame_select, cursor.left, cursor.baseline,
                                    cursor.width, cursor.height);
        save_cursor(&cursor, object_out, index_out, x_out, y_out, width_out, height_out, offset_out);
    }
    unsigned char *field = field_at(fields, cursor.index);
    if (field_type(field) == character_format)
        step = 0;
    clear_frame(frame_clear, &cursor);
    if (modifiers > alternate_key)
        return move_dialog_object(-1);
    uint32_t data = (uint32_t)page_data + (uint32_t)cursor.offset;
    long value = read_field_value(field, st_pointer(data));
    change_page_value(value, step, field, tree, &cursor, data);
    if (descriptor_word(field, field_maximum) == 1) /* an on/off field toggles once per click */
        wait_mouse_release();
    return 0;
}

/* Scan table at 0x1022B8. */
static short navigation_mode(short scan)
{
    switch (scan) {
    case arrow_left: return move_left;
    case arrow_right: return move_right;
    case arrow_up: return move_up;
    case arrow_down: return move_down;
    case backspace_scan: return backspace_cell;
    case delete_scan: return delete_cell;
    case escape_scan: return clear_cells;
    case insert_scan: return insert_cell;
    default: return no_navigation;
    }
}

/* Applies a typed digit, a character for a text cell, or a +/- step to the focused value. */
static short enter_value(short key, short step, unsigned char *field, void *tree,
                         const struct page_cursor *cursor, uint32_t data)
{
    short format = descriptor_word(field, field_format);
    long value = 0;
    bool typed = false;
    bool reserved_zero = (st_word(st_page_key_word) & page_keypad) && !st_word(st_digit_timeout_word) &&
                         st_word(st_scan_word) == keypad_zero;
    if (key >= '0' && key <= '9' && !reserved_zero) {
        typed = true;
        value = typed_number_digit((short)(key - '0'));
        if (format == one_based_choice || format == one_based_number)
            --value;
    }
    if ((format & format_mask) == character_format) {
        if (key < descriptor_word(field, field_minimum) || key > descriptor_word(field, field_maximum))
            return 0;
        typed = true;
        step = 0;
        value = key;
    }
    if (typed) {
        value = limit_field_value(value, field);
        /* Another digit could not stay below the maximum, so end the typed number. */
        if (value > descriptor_word(field, field_maximum) / decimal_base)
            st_put_word(st_digit_timeout_word, 0);
    } else if (step) {
        value = read_field_value(field, st_pointer(data));
    } else {
        return key_unhandled;
    }
    hide_mouse();
    draw_frame_and_check_dongle(frame_clear, frame_clear, 0, 0, 0, 0);
    change_page_value(value, step, field, tree, cursor, data);
    return value_edited;
}

/* 0x1021F4 field_page_key
   Returns a key_* result, 0, or edit mode + 1 when a navigation key moved nothing.
   A character typed into a text cell advances the focus one cell to the right. */
short field_page_key(short field_count, void *tree, void *fields, long page_data, long object_out,
                     long index_out, long x_out, long y_out, long width_out, long height_out, long offset_out)
{
    short index = output_word(index_out);
    unsigned char *field = field_at(fields, index);
    short item = descriptor_word(field, field_item);
    set_output(object_out, item);
    short key = st_word(st_key_code_word);
    short scan = st_word(st_scan_word);
    short options = st_word(st_page_key_word);
    bool shifted = (st_word(st_event_keys_word) & shift_keys) != 0;
    short mode = no_navigation;
    short step = 0;
    if (key == '\r') {
        if (!(options & page_keypad) || scan != keypad_enter)
            return shifted ? key_shift_accept : key_accept;
    } else if (key == '+' || key == '-') {
        step = shifted ? large_step : 1;
        if (key == '-')
            step = (short)-step;
    } else {
        mode = navigation_mode(scan);
        if ((mode == backspace_cell || mode == clear_cells) && (options & page_cancel))
            return key_unhandled;
    }

    bool advance = mode == no_navigation;
    if (advance) {
        struct page_cursor cursor = {
            item, index, output_word(x_out), output_word(y_out), output_word(width_out),
            output_word(height_out), output_word(offset_out)
        };
        short result = enter_value(key, step, field, tree, &cursor, (uint32_t)page_data + (uint32_t)cursor.offset);
        if (result != value_edited || field_type(field) != character_format)
            return result;
        st_put_word(st_event_keys_word, 0);
        mode = move_right;
    }
    short moved = edit_selected_page_field(field_count, mode, tree, fields, page_data, object_out,
                                           index_out, x_out, y_out, width_out, height_out, offset_out);
    return moved || advance ? 0 : (short)(mode + 1);
}
