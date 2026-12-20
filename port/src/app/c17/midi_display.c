/* MIDI panel labels, channel values and transform limits. */
#include "midi_panel.h"

/* *_item are objects of the panel tree; note_type ... program_type are values of the panel's type
   field. control_table: svc_32 holds the volume table followed by transform tables (table_stride bytes
   each), svc_31 the program table. */
enum {
    label_item = 3, label_inset = 9, left_label = 172, center_label = 254, right_label = 326,
    note_type = 10, controller_type = 11, program_type = 12, blank_offset = 14, empty_offset = 9,
    first_limit = 12, last_limit = 15, limit_field = 11, name_item = 16,
    channel_item = 17, group_item = 20, bank_mask = 0x70, low_limit = 14, high_limit = 15,
    controller_volume = 7, table_stride = 96, tables = 4, minimum_track = 32,
    preview_mask = 0x7ff0, check_offset = 20, digit_count = 8
};

/* 0x11779A locate_midi_panel_labels */
void locate_midi_panel_labels(void)
{
    objc_offset((struct OBJECT *)st_cell_pointer(st_page_tree_ptr), label_item,
                atari_mem + st_midi_labels_x_word, atari_mem + st_midi_labels_y_word);
    st_put_word(st_midi_labels_y_word, st_word(st_midi_labels_y_word) + label_inset);
}

static void label(int inset, void *text)
{
    draw_text_fast((short)(st_word(st_midi_labels_x_word) + inset), st_word(st_midi_labels_y_word), text);
}

/* 0x1177C0 draw_midi_panel_labels */
void draw_midi_panel_labels(void)
{
    locate_midi_panel_labels();
    short type = read_page_field_word(page_type);
    void *left = NULL;
    void *center = atari_mem + st_song_extension_text + empty_offset;
    void *right = center;
    if (type >= transform_page) {
        left = atari_mem + st_minimum_text;
        center = atari_mem + st_maximum_text;
        right = find_text(atari_mem + st_key_bs_byte);
    } else if (type == note_type) {
        left = atari_mem + st_note_label_text;
    } else if (type == controller_type) {
        left = find_text(atari_mem + st_key_bt_byte);
    } else {
        left = atari_mem + st_converting_text + blank_offset;
    }
    set_font_small();
    label(left_label, left);
    label(center_label, center);
    label(right_label, right);
    set_font_normal();
}

/* 0x11786C refresh_midi_page_field */
void refresh_midi_page_field(void)
{
    for (short field = first_limit; field <= last_limit; ++field)
        draw_dialog_value_field(field);
    draw_page_field(limit_field, -1);
    update_page_field_size(page_channels);
}

/* 0x118208 draw_midi_panel_output */
void draw_midi_panel_output(void)
{
    st_put_word(st_panel_output_word, 0);
    object_screen_offset(-1, name_item, name_item, st_cell_pointer(st_panel_tree_ptr));
    short item = st_word(st_selected_page_word);
    if (item != channel_item && item != group_item) {
        draw_text_fast(st_word(st_panel_label_x_word), st_word(st_panel_label_y_word), atari_mem + st_panel_blank_text);
        return;
    }
    int channel = st_word(st_page_index_word) + st_word(st_midi_panel_port_offset_word);
    set_up_object7_tables();
    if (!transforms()) {
        short index = (short)((channel & bank_mask) * 2 + (channel & channel_mask) + 1);
        void *name = output_name_address(index);
        draw_field_text_at(name_width, st_word(st_panel_output_x_word), st_word(st_panel_output_y_word), name);
        return;
    }
    refresh_midi_page_field();
    unsigned char *data = st_cell_pointer(st_panel_output_data_long);
    if ((int8_t)data[high_limit] < (data[low_limit] & maximum_velocity)) {
        data[low_limit] &= mute_bit;
        data[high_limit] = 0;
    }
    if ((int8_t)data[high_limit] < 1)
        data[high_limit] = maximum_velocity;
    st_put_word(st_panel_output_word, 1);
    st_put_long(st_panel_min_long, data[low_limit] & maximum_velocity);
    st_put_long(st_panel_max_long, data[high_limit]);
}

/* Redraws the labels and output names. It also compares a bit mask built from eight digit characters
   with a word of the loader block; on a mismatch the directory entry of the last track with data (or
   of object 7 for odd numbers) is pointed at the empty object. This looks like a tamper check of the
   original and is kept as it is. */
static bool refresh_labels(void)
{
    draw_midi_panel_labels();
    draw_page_output_name();
    const unsigned char *digits = st_cell_pointer(st_digit_buffer_long) + st_word(st_panel_redraw_pending_word);
    st_put_word(st_panel_redraw_pending_word, 0);
    int mask = 0;
    for (int bit = 0; bit < digit_count; ++bit)
        mask = mask * 2 + (digits[bit] != '0');
    if (mask != descriptor_word(st_cell_pointer(st_relocate_ptr), check_offset)) {
        short last = (short)(decoded(st_preview_object_ptr) & preview_mask);
        for (short object = last; object >= minimum_track; --object) {
            if (object_has_data(object)) {
                unsigned char *directory = st_read_pointer(st_cell_pointer(st_loader_ptr)) + directory_offset;
                int index = object & 1 ? settings_object : object;
                be_write32(directory + (short)(index * object_slot_bytes), be_read32(directory));
                return false;
            }
        }
    }
    draw_field_selection_bars();
    return true;
}

static unsigned char *control_table(void)
{
    short type = (int8_t)panel_data()[type_field];
    if (type == controller_type && panel_data()[note_field] == controller_volume)
        return st_cell_pointer(st_svc32_ptr);
    if (type == program_type)
        return st_cell_pointer(st_svc31_ptr);
    if (type >= transform_page && type < transform_page + tables)
        return st_cell_pointer(st_svc32_ptr) + (type - transform_page + 1) * table_stride;
    return NULL;
}

static bool refresh_row(const unsigned char *table, bool lower, bool changed)
{
    for (short index = 0; index < channel_count; ++index) {
        short channel = lower ? index : (short)(channel_mask - index);
        unsigned char *cell = panel_data() + (lower ? second_row : 0) + channel;
        unsigned char value = table[channel] & maximum_velocity;
        if (*cell == value)
            continue;
        *cell = value;
        if (!changed) {
            if (!lower)
                update_page_field_size(page_channels);
            hide_mouse();
            changed = true;
        }
        draw_page_parameter_value(lower ? page_limits : page_channels, channel);
    }
    return changed;
}

/* 0x117B5A redraw_midi_panel_controls
   Copies the loader's current volume, program or transform values into the panel and redraws the
   changed sliders; when nothing changed the main screen update runs instead. */
short redraw_midi_panel_controls(void)
{
    if (st_word(st_panel_redraw_pending_word) && !refresh_labels())
        return 0;
    unsigned char *table = control_table();
    bool changed = false;
    if (table) {
        table += st_word(st_midi_panel_port_offset_word);
        changed = refresh_row(table, false, false);
        if ((int8_t)panel_data()[type_field] >= transform_page)
            changed = refresh_row(table + tables * table_stride, true, changed);
    }
    short mode = st_word(st_midi_panel_refresh_mode_word);
    if (!changed) {
        update_screen();
    } else if (!mode) {
        st_put_word(st_midi_panel_refresh_mode_word, 2);
    } else {
        st_put_word(st_midi_panel_refresh_mode_word, mode - 1);
        restore_mouse_shape(mode);
    }
    return 0;
}
