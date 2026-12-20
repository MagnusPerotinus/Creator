/* Numeric and text entry shared by the main page and field dialogs. */
#include "field_edit.h"

enum {
    /* Format code ranges: 190-199 text fields, 200-255 on/off toggles */
    first_toggle = 200,
    last_toggle = 255,
    first_text = 190,
    long_text = 191,         /* text field edited in the longer input dialog */
    hex_format = 15,
    high_digit_width = 12,   /* pixels of the high hex digit: a click there steps by 16 */
    /* Port and channel fields: value = port * 32 + channel 0-16; a mouse step within the first 7 pixels
       steps a whole port */
    channel_width = 7,
    port_width = 32,
    last_port = 160,
    half_port = 16,
    reversed_edge = 39,
    /* Formats whose mouse step comes from a value table (st_steps_*_word) */
    delay_steps = 0x1e0,
    wide_steps = 0x1e1,
    medium_steps = 0x1e2,
    narrow_steps = 0x1e3,
    reversed_steps = 0x1e4,
    drum_steps = 0x1e5,
    pair_steps = 0x1e6,
    switch_format = 0x109,
    settings_base = 0x40e,   /* offset of the 16-byte rows from st_settings_row_long */
    settings_stride = 16,
    switch_mode = 0x80,      /* row flag: the field is a two-way choice, not a number */
    choice_inset = 3,
    choice_width = 31,
    choice_height = 24,
    /* Resource tree indices of the input dialogs */
    name_dialog = 4,
    number_dialog = 5,
    extended_dialog = 6,
    dialog_margin = 4,
    text_pointer_offset = 0x24, /* ob_spec of object 1 (24-byte OBJECTs): its TEDINFO */
    number_buffer = 30,
    number_skip = 2,
    double_click = 2
};

static void open_input(short dialog, void *text, short left, short baseline)
{
    unsigned char address[sizeof(uint32_t)];
    rsrc_gaddr(0, dialog, address);
    unsigned char *tree = st_read_pointer(address);
    unsigned char *info = st_read_pointer(tree + text_pointer_offset);
    st_write_pointer(info, text);
    show_dialog_at(dialog, 0, 1, (short)(left - dialog_margin), (short)(baseline - st_word(st_font_height_word)));
}

/* 0x104034 ask_number */
short ask_number(short value, short left, short baseline, void *descriptor)
{
    /* short_to_text writes a six-column field. The dialog edits the
       suffix starting at column two, within the same writable buffer. */
    char digits[number_buffer] = {0};
    short_to_text(value, number_skip, digits);
    char *text = digits + number_skip;
    if (!value)
        *text = 0;
    open_input(number_dialog, text, left, baseline);
    short entered = pc_atoi(text);
    short maximum = descriptor_word(descriptor, field_maximum);
    short minimum = descriptor_word(descriptor, field_minimum);
    if (entered > maximum)
        entered = maximum;
    return entered < minimum ? minimum : entered;
}

/* 0x103F58 ask_field_number */
long ask_field_number(long value, short left, void *descriptor, void *context, short baseline,
                      short other_x, short other_y)
{
    short format = (short)(descriptor_word(descriptor, field_format) & format_mask);
    if (format < locator_format || format > last_toggle) {
        value = ask_number((short)value, left, baseline, descriptor);
    } else if (format >= first_text && format <= first_toggle) {
        open_input(format == long_text ? extended_dialog : name_dialog, context, left, baseline);
    } else {
        return value;
    }
    if (other_x)
        draw_parameter_field(value, descriptor_word(descriptor, field_format), other_x, other_y, (long)st_address(context), 0);
    return value;
}

/* Mouse step for the table formats, picked by value_table_step from the click's distance into the field.
   Reversed formats (and drum steps outside drum mode) measure the distance from the other end. */
static long table_increment(short format, short step, long value, short distance)
{
    enum st_cell table = st_steps_wide_word;
    switch (format) {
    case delay_steps:
        if (st_word(st_delay_ms_word))
            return step;
        table = st_steps_wide_word;
        break;
    case wide_steps: table = st_steps_wide_word; break;
    case medium_steps: table = st_steps_medium_word; break;
    case narrow_steps: table = st_steps_narrow_word; break;
    case drum_steps:
    case reversed_steps:
        if (format == drum_steps && st_word(st_drum_mode_word))
            return step;
        distance = (short)(reversed_edge - distance);
        table = st_steps_medium_word;
        break;
    case pair_steps: table = st_steps_pair_word; break;
    default: return step;
    }
    return value_table_step(step, value, distance, atari_mem + table);
}

static long channel_increment(long value, short step, short left, short mouse_x)
{
    bool higher = step > 0 && value < last_port;
    bool down = step < 0 && value >= port_width;
    if ((higher || down) && mouse_edit() && mouse_x < (short)(left + channel_width)) {
        st_put_word(st_field_changed_word, 1);
        return higher ? port_width : -port_width;
    }
    int channel = value & (port_width - 1);
    if (higher && channel == half_port)
        return half_port;
    if (down && !channel)
        return -half_port;
    return step;
}

static long field_increment(long value, short step, short flags, short left)
{
    short format = (short)(flags & format_mask);
    short mouse_x = st_word(st_mouse_x_word);
    short distance = (short)(mouse_x - left);
    switch (format) {
    case minute_format: return pc_lmul(step, time_field_step(left, mouse_x));
    case tempo_digits: return pc_lmul(step, lookup_field_digit_step(left, mouse_x));
    case time_format: return pc_lmul(step, tempo_step_at_mouse(left, mouse_x));
    case bars_format: return position_step_at_mouse(left, mouse_x, value, format, step);
    case channel_format: return channel_increment(value, step, left, mouse_x);
    case hex_format:
        if (mouse_edit() && mouse_x < (short)(left + high_digit_width))
            return step * half_port;
        return step;
    case locator_format:
    case editor_format:
    case length_format:
    case arrange_start_format:
    case arrange_end_format:
    case short_position_format:
        if (st_word(st_display_frames_word) &&
            (format == locator_format || format == editor_format || flags == short_position_format)) {
            if (distance < first_time_separator)
                mouse_x = (short)(left + first_time_separator + 2);
            long interval = time_field_step(left, mouse_x);
            long ticks = scale_by_frame_rate(interval, decoded(st_frame_scale_ptr));
            return pc_lmul(ticks < 1 ? 1 : ticks, step);
        }
        if (st_word(st_display_ms_word))
            return pc_lmul(step, tempo_step_at_mouse(left, mouse_x));
        if (format == short_position_format)
            left = (short)(left - bars_width);
        return position_step_at_mouse(left, mouse_x, value, format, step);
    default:
        return mouse_edit() ? table_increment(format, step, value, distance) : step;
    }
}

static bool start_drag(short flags, short baseline)
{
    if (st_word(st_page_wait_word) && !st_word(st_page_mouse_word) && mouse_edit())
        return true;
    if (st_word(st_event_keys_word) & control_key)
        return true;
    if (!st_word(st_mouse_buttons_word))
        return false;
    short bottom = (short)(baseline + st_word(st_field_height_word) - st_word(st_baseline_word));
    return ((flags & drag_top_flag) && st_word(st_mouse_y_word) < bottom) ||
           (flags & drag_value_flag) || flags == slider_format;
}

static bool is_choice(short flags)
{
    if (flags != switch_format)
        return false;
    int row = st_word(st_page_index_word) & (settings_stride - 1);
    uint32_t address = (uint32_t)st_long(st_settings_row_long) + settings_base + row * settings_stride;
    return (*st_pointer(address) & switch_mode) != 0;
}

/* 0x1039A2 change_field_value */
/* Change a field described by a 14-byte field record by `step` (0 = just limit and redraw): toggles flip,
   a double click asks for a number, a held button drags, two-way choices flip, others step. */
long change_field_value(long value, short step, long descriptor, short left, short baseline, short other_x,
                        short other_y, long context, short index, long page)
{
    unsigned char *field = st_pointer((uint32_t)descriptor);
    short flags = descriptor_word(field, field_format);
    short format = (short)(flags & format_mask);
    if (!left) {
        unsigned char x_word[2], y_word[2];
        objc_offset((struct OBJECT *)main_tree(), descriptor_word(field, 0), x_word, y_word);
        left = (short)be_read16(x_word);
        baseline = (short)(st_word(st_baseline_word) + be_read16(y_word));
    }
    if (format >= first_toggle && format <= last_toggle) {
        if (step)
            value = !value;
        draw_parameter_field(value, format, left, baseline, context, index);
        store_modal_value(descriptor, page, value, context, index);
        return value;
    }
    if (st_word(st_mouse_x_word) < left)
        st_put_word(st_mouse_x_word, left - other_x + st_word(st_mouse_x_word));
    long increment = field_increment(value, step, flags, left);
    if (st_word(st_field_drag_word))
        enable_boxed_text();

    if (st_word(st_clicks_word) == double_click && !increment) {
        restore_mouse_shape(0);
        value = ask_field_number(value, left, field, st_pointer((uint32_t)context), baseline, other_x, other_y);
        store_modal_value(descriptor, page, value, context, index);
    } else if (!step) {
        value = limit_field_value(value, field);
        store_modal_value(descriptor, page, value, context, index);
        draw_parameter_field(value, flags, left, baseline, context, 0);
    } else if (format < first_text || format > last_toggle) {
        if (start_drag(flags, baseline)) {
            value = drag_field_value(value, increment, left, field, st_pointer((uint32_t)page), baseline,
                                     other_x, other_y, context, index);
            disable_boxed_text();
            store_modal_value(descriptor, page, value, context, index);
            return value;
        }
        if (is_choice(flags)) {
            value = !value;
            store_modal_value(descriptor, page, value, context, index);
            draw_padded_parameter_text((short)(left + choice_inset),
                                       (short)(baseline - st_word(st_baseline_word) + choice_inset),
                                       choice_width, atari_mem + st_field_choices_byte, choice_height, 2);
            wait_mouse_release();
            draw_parameter_field(value, flags, left, baseline, context, 0);
        } else {
            value = step_field_value(value, increment, field);
            store_modal_value(descriptor, page, value, context, index);
            draw_parameter_field(value, flags, left, baseline, context, 0);
            draw_other_field(value, flags, other_x, other_y, context);
            if (st_word(st_field_changed_word)) {
                st_put_word(st_field_changed_word, 0);
                wait_mouse_release();
            }
        }
    }
    disable_boxed_text();
    return value;
}
