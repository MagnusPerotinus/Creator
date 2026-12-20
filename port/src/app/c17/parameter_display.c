/* Parameter display at 0x1046FA. The two sparse switches use the
   original format numbers. */
#include "parameter.h"
#include <string.h>

/* Formats up to st_format_limit_word go to primary() (0x50..0x9f are label tables), formats up
   to 0x1ff to extended(); higher formats carry the flag bits handled by decorated(). */
enum {
    range_bar = 0x28,
    level_bar = 0x2a,
    unused_position_a = 0x44,
    unused_position_b = 0x45,
    clock_format = 0x3f,
    binary_value = 0x4b,
    channel_mask_field = 0x4e,
    text_pointer = 0xbe,
    name_pointer = 0xbf,
    /* 200..204: set a GEM object's state from the value and redraw it. */
    selection_state = 0xc8,
    disabled_state = 0xc9,
    checked_state = 0xca,
    redraw_state = 0xcb,
    enabled_state = 0xcc,
    padded_name = 0xd2,     /* entry of a name table, padded with spaces to field.baseline characters */
    row_index = 0x100,
    page_number = 0x101,
    small_index = 0x102,
    optional_channel = 0x103,
    status_channel = 0x104,
    user_status = 0x105,
    five_unit_value = 0x106,
    decimal_point = 0x107,
    variable_value = 0x108,
    row_setting = 0x109,
    note_prefix = 0x15e,
    all_or_number = 0x15f,
    original_or_number = 0x160,
    system_status_label = 0x165,
    letter_suffix = 0x169,
    power_of_two = 0x16a,
    all_or_status = 0x16b,
    extended_delay = 0x1e0,
    extended_number = 0x1e2,
    alternate_number = 0x1e3,
    extended_note = 0x1e4,
    mapped_note = 0x1e5,
    extended_grid = 0x1e6,
    combined_grid = 0x1e7,
    first_choice = 0x50,
    rule_digits = 19,
    first_rule_byte = 21,
    corner_bytes = 8,
    bottom_offset = 6,
    decimal_column = 5,
    binary_column = 50,
    mask_bytes = 34,
    negative_transform_result = 0x116c,
    transform_names = 6,
    index_left = 20,
    row_choice = 0x80,      /* flag in a settings row: the value is a two-way choice, not a number */
    row_column = 5,
    row_bottom = 10,
    hundreds = 100,
    thousands = 1000,
    digit_end = 7,
    last_note = 126,
    page_mask = 0x3ff,
    small_index_left = 19,
    status_spacing = 40,
    unit_multiplier = 5,
    prefix_offset = 48,
    first_system_status = 7,
    bit_mask = 31,
    status_data_format = 9,
    note_format_code = 6,
    small_font_raise = 6,
    after_choices = 0xa0,
    last_extended = 0x1ff,
    /* Format flag bits above 0x1ff. */
    bar_overlay = 0x200,        /* draw the value, then a vertical level bar */
    special_value = 0x800,      /* negative values name a transform (or a length key) */
    small_font = 0x4000,        /* draw the low 12 bits' format in the small font */
    small_character = 0x401a,  /* small_font | character_format */
    negative_length = 0x846,    /* special_value | length_format */
    transform_position = 0x848, /* special_value | short_position_format */
    transform_name = 0xa2,
    value_mask = 0xfff,
    signal_start = 0xf0,        /* status bytes from 0xF0 (system messages) have no channel */
    /* Per-row flags at 0x40E in the settings row block, 16 bytes per row. */
    row_flags = 0x40e,
    row_bytes = 16,
    centered_width = 24,
    choice_width = 31,
    /* Resource text keys for find_text at ST 0x1317FE and 0x131801. */
    key_invalid_note = 0x317fe,
    key_low_status = 0x31801,
    drum_note_names = 0xc58,    /* offset of the drum note names in the settings object (svc_15) */
    label_padding = 0x3160e,    /* text whose second byte is st_format_pad_byte (0x3160F) */
    maximum_name = 28,
    bar_maximum = 127,          /* horizontal bar length limit in pixels */
    bar_start_limit = 124,
    bar_style = -32768,
    frame_shift = 7,            /* level bars scale a 0..127 value: inset * value >> 7 */
    inactive_result = 0x1370,
    tempo_factor = 10000
};

/* A zero in the rule stream inverts the expected digit. The final
   index is repeated as a delimiter and again to terminate the table.
   The comparison flag before the final test controls that digit. */
static void apply_text_rules(void)
{
    if (!st_long(st_format_rules_ptr))
        return;
    number_to_text(st_word(st_format_limit_word), 1, binary, text_byte(rule_digits));
    unsigned char *rule = st_cell_pointer(st_format_rules_ptr);
    unsigned char *buffer = parameter_buffer();
    short end = -1;
    bool previous = false;
    do {
        unsigned char expected = '0';
        bool mismatch = false;
        do {
            short index = (short)be_read16(rule);
            rule += 2;
            if (!index) {
                expected = expected == '0' ? '1' : '0';
            } else if (index >= first_rule_byte) {
                previous = mismatch;
                end = index;
                if (buffer[index] != expected)
                    mismatch = true;
            }
        } while ((short)be_read16(rule) != end);
        if (!previous)
            buffer[end] = '0';
        rule += 2;
    } while ((short)be_read16(rule) != end);
    memcpy(atari_mem + st_rule_copy_byte, atari_mem + st_rule_source_byte, label_width);
}

static short draw_object_state(struct parameter field)
{
    void *tree = st_pointer((uint32_t)field.context);
    short item = field.item;
    bool active = field.value != 0;
    switch (field.format) {
    case selection_state:
        if (active)
            object_select(item, tree);
        else
            object_deselect(item, tree);
        break;
    case enabled_state:
        active = !active;
        /* fall through */
    case disabled_state:
        if (active)
            object_set_disabled(item, tree);
        else
            object_clear_disabled(item, tree);
        break;
    case checked_state:
        if (active)
            menu_check_item(item, tree);
        else
            object_clear_crossed(item, tree);
        break;
    default:
        break;
    }
    return objc_draw(tree, item, 1, st_word(st_clip_left_word), st_word(st_clip_top_word),
                     st_word(st_clip_width_word), st_word(st_clip_height_word));
}

/* Draws a name at the GEM object field.item. A non-negative field.left selects an entry of the
   pointer table in value, falling back to earlier entries while the name is empty. */
static short object_name(struct parameter field)
{
    const unsigned char *name = st_pointer((uint32_t)field.value);
    if (field.left >= 0) {
        const unsigned char *table = name;
        short choice = field.left;
        do {
            name = st_read_pointer(table + choice * 4);
        } while (!*name && --choice > 0);
    }
    unsigned char *buffer = parameter_buffer();
    int length = 0;
    while (*name && length < maximum_name)
        buffer[length++] = *name++;
    while (length < field.baseline && length < maximum_name)
        buffer[length++] = ' ';
    buffer[length] = 0;
    unsigned char left[2], top[2];
    objc_offset((struct OBJECT *)st_pointer((uint32_t)field.context), field.item, left, top);
    return draw_field_text((short)(be_read16(left) + 1), (short)(be_read16(top) + st_word(st_baseline_word)), buffer);
}

static void rectangle(short left, short top, short right, short bottom)
{
    unsigned char points[corner_bytes];
    be_write16(points, (uint16_t)left);
    be_write16(points + 2, (uint16_t)top);
    be_write16(points + 4, (uint16_t)right);
    be_write16(points + bottom_offset, (uint16_t)bottom);
    vr_recfl(st_word(st_vdi_word), points);
}

/* Draws a bar from value to value + context, in ticks divided by 8 (16 at double rate). */
static short horizontal_bar(struct parameter field)
{
    int shift = decoded(st_double_rate_ptr) ? 4 : 3;
    long start = field.value >> shift;
    if (start > bar_start_limit)
        start = bar_start_limit;
    short end = (short)((short)start + ((uint16_t)field.context >> shift));
    if (end > bar_maximum || end < 0)
        end = bar_maximum;
    rectangle((short)(field.left + start), (short)(field.baseline - st_word(st_baseline_word) + 2),
              (short)(field.left + end), field.baseline);
    return 0;
}

/* Draws a level bar above the minimum in st_draw_format_word; a nonzero value is at least 1 pixel. */
static short vertical_bar(struct parameter field)
{
    short height = st_word(st_field_height_word);
    short width = st_word(st_draw_width_word);
    short left = (short)(field.left + st_word(st_field_center_word));
    short bottom = (short)(field.baseline + height - st_word(st_font_height_word) + 2);
    short minimum = st_word(st_draw_format_word);
    long delta = (long)((uint32_t)field.value - (uint32_t)minimum);
    short amount = (short)((short)(st_word(st_draw_inset_word) * (short)delta) >> frame_shift);
    if (!amount && minimum < delta)
        amount = 1;
    if (!st_word(st_clipping_word)) {
        draw_vertical_bar(left, bottom, (short)(height - 1), amount, width, width <= label_width ? 0 : bar_style);
        return 0;
    }
    ++left;
    short right = (short)(left + width - 3);
    if (amount) {
        rectangle(left, (short)(bottom - amount + 1), right, bottom);
        return 0;
    }
    if (height <= 0)
        return right;
    if (st_word(st_dialog_active_word))
        return st_word(st_dialog_active_word);
    vsf_color(st_word(st_vdi_word), 0);
    rectangle(left, (short)(bottom - height + 1), right, bottom);
    return vsf_color(st_word(st_vdi_word), 1);
}

/* Draws a signed fixed-point value: value / 10000, a point, then digits of the remainder. */
static short tempo_value(struct parameter field)
{
    long value = field.value < 0 ? (long)(0u - (uint32_t)field.value) : field.value;
    short_to_text((short)(value / tempo_factor), 3, parameter_buffer());
    if (field.value < 0)
        *text_byte(2) = '-';
    *text_byte(decimal_column) = '.';
    number_to_text((short)(value % tempo_factor), three_digits, decimal, text_byte(1));
    return field_text(field, text_byte(2));
}

static short primary(struct parameter field)
{
    apply_text_rules();
    switch (field.format) {
    case range_bar: return horizontal_bar(field);
    case level_bar: return vertical_bar(field);
    case slider_format: case unused_position_a: case unused_position_b:
        /* All three table entries jump straight to the return. */
        return inactive_result;
    case plain_delay: case glyph_delay: case delay_format: case minute_format:
    case locator_format: case millisecond_format: case bars_format: case clock_format:
    case time_format: case seconds_format: case editor_format: case timecode_format:
    case length_format: case bar_number_format: case short_position_format: case fraction_format:
    case arrange_start_format: case arrange_end_format: case short_transform:
        return draw_time_parameter(field);
    case binary_value:
        number_to_text((short)field.value, 1, binary, parameter_buffer() + binary_column);
        return field_text(field, parameter_buffer() + binary_column);
    case channel_mask_field:
        collapse_matching_channel_bits((short)field.value, mask_bytes, 0, text_byte(3),
                                       st_pointer((uint32_t)field.context));
        return field_text(field, text_byte(3));
    case text_pointer: case name_pointer:
        return field_text(field, st_pointer((uint32_t)field.context));
    case selection_state: case disabled_state: case checked_state: case redraw_state: case enabled_state:
        return draw_object_state(field);
    case padded_name: return object_name(field);
    case transform_name:
        if (field.value < 0)
            return negative_transform_result;
        if (field.value >= transform_names)
            return transform_names - 1;
        return draw_field_text_at(4, field.left, field.baseline,
                                  st_cell_pointer(st_transform_names_ptr) + field.value * 4);
    case tempo_digits: return tempo_value(field);
    default: return draw_label_parameter(field);
    }
}

/* Draws the 1-based row number (page index + 1) to the left of the field, boxed when value is set. */
static short indexed_value(struct parameter field)
{
    short saved = st_word(st_boxed_text_word);
    st_put_word(st_boxed_text_word, (short)field.value);
    select_screen_font(0);
    field.baseline += 3;
    field_number(field, -index_left, (short)(st_word(st_page_index_word) + 1), 3);
    short result = select_screen_font(1);
    st_put_word(st_boxed_text_word, saved);
    return result;
}

static short row_value(struct parameter field)
{
    int row = st_word(st_page_index_word) & channel_bits;
    unsigned char *settings = st_cell_pointer(st_settings_row_long);
    field.baseline = (short)(field.baseline - st_word(st_baseline_word));
    if (settings[row_flags + row * row_bytes] & row_choice) {
        unsigned char *text = atari_mem + (field.value ? st_field_choices_byte : st_field_space_text + 1);
        draw_padded_parameter_text((short)(field.left + 3), (short)(field.baseline + 3),
                                   choice_width, text, centered_width, (short)(field.value != 0));
        return 0;
    }
    number_to_text((short)field.value, two_digits, decimal, parameter_buffer());
    remap_digit_glyphs(text_columns, text_byte(row_column));
    field.left += 4;
    field.baseline = (short)(field.baseline + st_word(st_font_height_word));
    draw_vertical_bar(field.left, (short)(field.baseline + row_bottom), label_width, 0, centered_width, 0);
    ++field.baseline;
    return field_text(field, text_byte(row_column));
}

static short variable_digits(struct parameter field)
{
    short value = (short)field.value;
    short_to_text(value, 2, parameter_buffer());
    int width = 3;
    if (value < 0) {
        width = 4;
        *text_byte(3) = '-';
    } else if (value == 0) {
        *text_byte(4) = '0';
    } else if (value >= thousands) {
        width = digit_end - 1;
    } else if (value >= hundreds) {
        width = digit_end - 2;
    } else if (value >= decimal) {
        width = 4;
    }
    return field_text(field, text_byte(digit_end) - width);
}

static short note_map(struct parameter field)
{
    if (field.value < 1 || field.value > last_note)
        return draw_text_from_resource(field.left, field.baseline, atari_mem + key_invalid_note);
    unsigned char *names = st_cell_pointer(st_note_names_ptr);
    if (st_word(st_drum_mode_word))
        names = st_pointer((uint32_t)svc_15(object_header, settings_object) + drum_note_names);
    return draw_note_label(field, names);
}

static short extended(struct parameter field)
{
    short value = (short)field.value;
    switch (field.format) {
    case row_index: return indexed_value(field);
    case page_number: {
        unsigned char *page = st_cell_pointer(st_page_data_long);
        short_to_text((short)(be_read16(page + 2 + st_word(st_data_offset_word)) & page_mask), 3, parameter_buffer());
        return field.value ? draw_text_in_box(field.left, field.baseline, text_byte(2))
                           : draw_text_fast(field.left, field.baseline, text_byte(2));
    }
    case small_index:
        set_font_medium();
        field_digits(field, -small_index_left, value, 2);
        return set_font_normal();
    case optional_channel:
        /* 0 = blank, 1 = "VAL", 2.. = channel labels from 0. */
        if (!value)
            return field_text(field, atari_mem + st_field_space_text + 1);
        if (value == 1)
            return field_text(field, atari_mem + st_val_text);
        field.value -= 2;
        return draw_channel_label(field);
    case status_channel:
        /* A MIDI status byte: channel number on the right, message type label from the high nibble. */
        field_number(field, status_spacing, field.value < signal_start ? (short)((value & channel_bits) + 1) : 0, 3);
        field.value >>= 4;
        return draw_status_label(field);
    case user_status:
        if (field.value == channel_bits)
            return field_text(field, atari_mem + st_puser_text);
        return draw_status_label(field);
    case five_unit_value:
        field.value = pc_lmul(field.value, unit_multiplier);
        return draw_decimal_label(field, 3);
    case decimal_point:
        number_to_text(value, two_digits, decimal, parameter_buffer());
        *text_byte(4) = *text_byte(decimal_column);
        *text_byte(decimal_column) = '.';
        return field_text(field, text_byte(4));
    case variable_value: return variable_digits(field);
    case row_setting: return row_value(field);
    case note_prefix:
        return draw_field_text_at(2, field.left, field.baseline,
                                  st_cell_pointer(st_note_names_ptr) + (short)(value * 4) + prefix_offset);
    case all_or_number: case original_or_number:
        if (!field.value)
            return field_text(field, atari_mem + (field.format == all_or_number ? st_all_text : st_org_text));
        return draw_decimal_label(field, 3);
    case unit_format:
        return field_number(field, -4 * label_width, tick_interval(st_numerators_word, field.value), 4);
    case system_status_label:
        if (field.value < first_system_status)
            return draw_text_from_resource(field.left, field.baseline, atari_mem + key_low_status);
        return draw_status_label(field);
    case letter_suffix:
        /* 1 = 'a', 2 = 'b', ...; 0 is a blank. */
        atari_mem[st_format_pad_byte] = field.value ? (unsigned char)(value + '`') : ' ';
        return field_text(field, atari_mem + label_padding);
    case power_of_two:
        field_text(field, atari_mem + display_division);
        field.left += 2 * label_width;
        field.value = (short)(1u << (value & bit_mask));
        return draw_decimal_label(field, 4);
    case all_or_status:
        if (!field.value)
            return field_text(field, atari_mem + st_spaced_all_text);
        field.format = status_data_format;
        break;
    case extended_delay: field.format = delay_format; break;
    case grid_delay: return draw_time_parameter(field);
    case extended_number: case alternate_number: field.format = 2; break;
    case extended_note: field.format = note_format_code; break;
    case mapped_note: return note_map(field);
    case extended_grid: field.format = 4; break;
    case combined_grid: return draw_grid_label(field, true);
    default: return field_text(field, atari_mem + st_undefined_text);
    }
    return primary(field);
}

static short decorated(struct parameter field)
{
    short format = field.format;
    if (format & bar_overlay) {
        draw_parameter_field(field.value, (short)(format - bar_overlay), (short)(field.left + 3),
                             (short)(field.baseline + st_word(st_field_height_word)), field.context, field.item);
        return vertical_bar(field);
    }
    if (format & small_font) {
        if (format == small_character)
            return draw_character_label(field, true);
        set_font_small();
        draw_parameter_field(field.value, (short)(format & value_mask), (short)(field.left + 1),
                             (short)(field.baseline - small_font_raise), field.context, field.item);
        return set_font_normal();
    }
    if (format & special_value) {
        if (format == transform_position)
            format = short_transform;
        if (field.value < 0) {
            if (format == negative_length)
                return draw_text_from_resource(field.left, field.baseline, atari_mem + st_length_key_byte);
            format = transform_name;
            field.value = -1 - field.value;
        }
    }
    return draw_parameter_field(field.value, (short)(format & st_word(st_format_limit_word)),
                                field.left, field.baseline, field.context, field.item);
}

/* 0x1046FA draw_parameter_field */
short draw_parameter_field(long value, short format, short left, short top, long context, short field_index)
{
    struct parameter field = {value, context, format, left, top, field_index};
    if (format <= st_word(st_format_limit_word)) {
        if (format >= first_choice && format < after_choices)
            return draw_label_parameter(field);
        return primary(field);
    }
    return format > last_extended ? decorated(field) : extended(field);
}
