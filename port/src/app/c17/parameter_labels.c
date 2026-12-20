/* Label formats use both fixed-width slices and tables of mapped
   pointers. Keep the two layouts separate when indexing the ST image. */
#include "parameter.h"

/* draw_parameter_field format numbers handled here, then layout constants. */
enum {
    ratio_label = 0x5,
    note_name = 0x6,
    remember_status = 0x7,
    status_name = 0x8,
    status_value = 0x9,
    remember_width = 0xa,
    status_number = 0xb,
    signed_number = 0xc,
    grid_denominator = 0xe,
    bank_and_channel = 0xf,
    letter_or_star = 0x10,
    default_name = 0x11,
    key_name = 0x12,
    transposed_note = 0x13,
    sync_name = 0x14,
    one_based_pair = 0x15,
    one_based_quad = 0x19,
    character_value = 0x1a,
    user_grid = 0x1b,
    hex_value = 0x1c,
    channel_value = 0x1d,
    letter_value = 0x1e,
    panel_data = 0x20,
    shifted_note = 0x34,
    centered_number = 0x38,
    octave_name = 0xa5,
    extended_status = 0x165,
    /* Choice formats: 0x50..0x77 two names, 0x78..0x95 four names, 0x96..0x99 one boxed name. */
    binary_choices = 0x50,
    choice_end = 0xa0,
    even_byte_mask = 0xfe,
    digit_scratch = 40,
    number_column = 9,
    grid_scratch = 22,
    grid_column = 24,
    groove_scratch = 30,
    note_on_status = 8,
    center_value = 50,
    port_bits = 0xe0,       /* channel_format: output port (A, B, ...) in bits 5-7, channel in bits 0-4 */
    port_shift = 5,
    channel_count = 16,
    key_width = 5,
    note_offset = 32,
    octave_size = 12,
    four_choices = 0x78,
    single_names = 0x96,
    image_choice = 0x7c,    /* four-way choice whose value 4 shows "IMG" */
    store_prefix = 0x79,    /* four-way choice that also stores its value in st_prefix_byte */
    /* Grid values: -18..-1 preset grids, 0..16 user grids (draw_grid_label). */
    preset_count = 18,
    user_count = 16,
    ordinary_grids = 10,    /* lower grids are drawn as denominators; higher ones name user grids or grooves */
    groove_name = 50,       /* offset of the name in a groove table */
    status_limit = 19,      /* last entry of the status name table */
    /* Status label numbers are status byte >> 4: 8..10 (note off, note on, poly pressure)
       show a note name, 11 (control change) a controller name. */
    controller_status = 11,
    controller_left = 40,
    sync_left = 43,
    sync_raise = 7,
    port_mask = 0x1f,
    hex_shift = 4,
    note_width = 4,
    uppercase_offset = 'A',
    zero_label = 0x3180e    /* atari_mem offset of the text format 1 shows for 0 (ST 0x13180E) */
};

static unsigned char *table_string(enum st_cell table, long index)
{
    return st_read_pointer(atari_mem + table + (short)((uint32_t)index * 4));
}

/* Draws name number selected of a choice. The difference of consecutive offset bytes is the name
   length; the choice's count names start at count * offset in the string block. */
static short choice(struct parameter field, enum st_cell offsets, enum st_cell strings,
                    int index, int count, int selected)
{
    const unsigned char *start = atari_mem + offsets + index;
    short length = (short)(start[1] - start[0]);
    unsigned char *text = st_cell_pointer(strings) + count * start[0] + selected * length;
    return draw_field_text_at(length, field.left, field.baseline, text);
}

static short named_choice(struct parameter field)
{
    short format = field.format;
    if (format == store_prefix)
        atari_mem[st_prefix_byte] = (unsigned char)field.value;
    if (format < four_choices)
        return choice(field, st_binary_offsets_byte, st_binary_names_ptr,
                      format - binary_choices, 2, field.value != 0);
    if (format < single_names) {
        if (format == image_choice && field.value == 4)
            return field_text(field, atari_mem + st_img_text);
        /* The first four-way offset is one byte before the exported
           parameter_field_positions symbol. */
        return choice(field, st_four_offsets_byte, st_four_names_ptr,
                      format - four_choices - 1, 4, (int)(field.value & 3));
    }
    int index = format - single_names;
    if (index > 3)
        return field_number(field, 0, format, 1);
    void *name = table_string(st_single_names_ptr, index);
    return field.value ? draw_text_in_box(field.left, field.baseline, name)
                       : draw_text_fast(field.left, field.baseline, name);
}

short draw_decimal_label(struct parameter field, short skip)
{
    number_to_text((short)((field.value & even_byte_mask) + 1), 1, binary, parameter_buffer() + digit_scratch);
    short_to_text((short)field.value, skip, text_byte(number_column));
    return field_text(field, text_byte(number_column) + skip);
}

short draw_note_label(struct parameter field, unsigned char *names)
{
    short offset = (short)((uint32_t)field.value * note_width);
    return draw_field_text_at(note_width, field.left, field.baseline, names + offset);
}

short draw_status_label(struct parameter field)
{
    if (field.format != remember_status && field.format != status_name && field.format != extended_status)
        st_put_word(st_parameter_width_word, (short)field.value);
    long status = field.value > status_limit ? status_limit : field.value;
    if (field.format == remember_status || field.format == status_name)
        st_put_word(st_parameter_format_word, (short)status);
    return draw_field_text_at(label_width, field.left, field.baseline,
                              st_cell_pointer(st_status_names_ptr) + label_width * status);
}

static short status_data(struct parameter field)
{
    short status = st_word(field.format == status_value ? st_parameter_format_word : st_parameter_width_word);
    if (field.format == panel_data && st_word(st_midi_parameter_word)) {
        short left = (short)(field.left + controller_left);
        if (status == controller_status)
            draw_controller_name((short)field.value, 1, left, field.baseline);
        else
            draw_text_fast(left, field.baseline, atari_mem + st_blank_control_text);
    }
    if (status >= note_on_status && status < controller_status)
        return draw_note_label(field, st_cell_pointer(st_note_names_ptr));
    return field_digits(field, -2 * label_width, (short)field.value, 2);
}

/* Sync source: 0 and 1 from the name table, 2 SMPTE with LTC (and TCM), 3 SCAN and 4 LOCK with VITC. */
static short sync_label(struct parameter field)
{
    if (field.value < 2)
        return draw_field_text_at(label_width, field.left, field.baseline,
                                  st_cell_pointer(st_sync_names_ptr) + (field.value + 1) * label_width);
    switch ((short)field.value) {
    case 2: field_text(field, atari_mem + st_smpte_text); break;
    case 3: field_text(field, atari_mem + st_scan_text); break;
    case 4: field_text(field, atari_mem + st_lock_text); break;
    }
    set_font_small();
    if (field.value == 2) {
        field.left += sync_left;
        field_text(field, atari_mem + st_ltc_text);
        if (st_word(st_command_option_word)) {
            field.baseline -= sync_raise;
            field_text(field, atari_mem + st_tcm_text);
        }
    } else {
        field_text(field, atari_mem + st_vitc_text);
    }
    return set_font_normal();
}

short draw_denominator(struct parameter field)
{
    return field_number(field, -4 * label_width, tick_interval(st_denominators_word, field.value), 4);
}

static short grid_digits(struct parameter field, short grid)
{
    short_to_text(tick_interval(st_denominators_word, grid), 2, parameter_buffer() + grid_scratch);
    return field_text(field, parameter_buffer() + grid_column);
}

short draw_grid_label(struct parameter field, bool extended)
{
    short grid = (short)field.value;
    if (!extended) {
        prepare_three_digit_glyphs((long)st_address(parameter_buffer()));
        if (grid < -preset_count || grid > user_count)
            return 0;
    } else if (grid > ordinary_grids) {
        grid -= ordinary_grids;
    } else if (grid == ordinary_grids) {
        return field_text(field, atari_mem + st_field_space_text);
    } else if (grid >= 0) {
        return grid_digits(field, grid);
    }
    unsigned char *names = st_cell_pointer(grid < 0 ? st_preset_grids_ptr : st_user_grids_ptr);
    int index = grid < 0 ? -1 - grid : grid;
    /* These slices use boxed text and temporarily terminate the name. */
    return draw_field_text_at(4, field.left, field.baseline, names + (short)(index * 4));
}

short draw_hex_label(struct parameter field, bool prefix)
{
    unsigned char *digits = atari_mem + st_hex_digits_text;
    *text_byte(2) = digits[field.value & channel_bits];
    *text_byte(1) = digits[(field.value >> hex_shift) & channel_bits];
    *text_byte(0) = '$';
    *parameter_buffer() = ' ';
    *text_byte(3) = 0;
    return field_text(field, parameter_buffer() + (prefix ? 1 : 0));
}

short draw_channel_label(struct parameter field)
{
    if (field.value == -1)
        return field_text(field, atari_mem + st_field_space_text + 1);
    switch (st_word(st_click_mode_word)) {
    case 1:
        return draw_hex_label(field, true);
    case 2:
        atari_mem[st_quoted_char_text + 1] = (unsigned char)field.value;
        return field_text(field, atari_mem + st_quoted_char_text);
    default:
        return field_digits(field, -3 * label_width, (short)field.value, 3);
    }
}

short draw_character_label(struct parameter field, bool small)
{
    unsigned char *text = atari_mem + st_format_arg_byte;
    *text = (unsigned char)field.value;
    if (!*text)
        *text = '_';
    if (!small)
        return field_text(field, text);
    select_screen_font(0);
    draw_text_fast(field.left, (short)(field.baseline + 1), text);
    return select_screen_font(1);
}

/* value % tempo_scale is a grid: a denominator, or above 10 the name of a groove table. */
static short groove_label(struct parameter field)
{
    short value = (short)field.value;
    short grid = (short)(value % tempo_scale);
    number_to_text((short)(value / tempo_scale), 1, binary, parameter_buffer() + groove_scratch);
    if (grid <= ordinary_grids)
        return grid_digits(field, grid);
    unsigned char *page = groove_table_address((short)(grid - ordinary_grids - 1));
    return draw_field_text_at(4, field.left, field.baseline, page + groove_name);
}

short draw_label_parameter(struct parameter field)
{
    long value = field.value;
    switch (field.format) {
    case 1:
        if (!value)
            return field_text(field, atari_mem + zero_label);
        /* fall through */
    case 0:
        return field_number(field, -4 * label_width, (short)value, 4);
    case 2: return draw_decimal_label(field, 2);
    case 3: return field_digits(field, -2 * label_width, (short)value, 2);
    case 4: return groove_label(field);
    case ratio_label:
        if (st_word(st_dialog_active_word))
            st_put_long(st_format_rules_ptr, st_long(st_text_rules_ptr));
        return field_text(field, table_string(st_ratios_ptr, value > 4 ? 4 : value));
    case note_name:
        st_put_long(st_format_rules_ptr, 0);
        return draw_note_label(field, st_cell_pointer(st_note_names_ptr));
    case remember_status: case status_name: case remember_width:
        return draw_status_label(field);
    case status_value: case status_number: case panel_data:
        return status_data(field);
    case centered_number:
        field.value -= center_value;
        /* fall through */
    case signed_number: return draw_decimal_label(field, 3);
    case channel_format:
        short_to_text((short)(value & port_mask), 2, parameter_buffer());
        *text_byte(2) = ' ';
        *text_byte(1) = (unsigned char)('A' + ((value & port_bits) >> port_shift));
        return field_text(field, text_byte(1));
    case grid_denominator:
        if (value > ordinary_grids)
            field.value = ordinary_grids;
        return draw_denominator(field);
    case bank_and_channel:
        if (!value)
            return field_number(field, -2 * label_width, 0, 2);
        field_number(field, -2 * label_width, (short)((value & channel_bits) + 1), 2);
        set_font_small();
        field_number(field, -4 * label_width, (short)(value / channel_count - 1), 4);
        return set_font_normal();
    case letter_or_star:
        *text_byte(0) = value ? (unsigned char)(value + '`') : '*';
        *parameter_buffer() = *text_byte(1) = *text_byte(2) = ' ';
        *text_byte(3) = 0;
        return field_text(field, parameter_buffer());
    case default_name:
        if (value < 0 || value > channel_count)
            return channel_count;
        return field_text(field, table_string(st_default_names_ptr, value));
    case key_name:
        if (value < 0 || value > channel_bits)
            return channel_bits;
        return draw_field_text_at(key_width, field.left, field.baseline,
                                  st_cell_pointer(st_key_names_ptr) + value * key_width);
    case transposed_note: case shifted_note:
        field.value += note_offset;
        return draw_note_label(field, st_cell_pointer(st_note_names_ptr));
    case sync_name: return sync_label(field);
    case one_based_pair: return field_digits(field, -2 * label_width, (short)(value + 1), 2);
    case one_based_quad: return field_digits(field, -4 * label_width, (short)(value + 1), 4);
    case user_grid: return draw_grid_label(field, false);
    case hex_value: return draw_hex_label(field, false);
    case channel_value: return draw_channel_label(field);
    case letter_value:
        field.value += uppercase_offset;
        /* fall through */
    case character_value: return draw_character_label(field, false);
    case octave_name:
        field.value = pc_lmul(value, octave_size);
        return draw_note_label(field, st_cell_pointer(st_note_names_ptr));
    default:
        if (field.format >= binary_choices && field.format < choice_end)
            return named_choice(field);
        field_text(field, atari_mem + st_unknown_text);
        return field_number(field, 3 * label_width, field.format, 1);
    }
}
