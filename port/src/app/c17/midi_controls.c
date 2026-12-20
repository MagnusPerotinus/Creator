/* Map field edits to MIDI events. Program changes can be previewed
   while the user is dragging. Only selected sliders move as a group. */
#include "midi_panel.h"

/* saved_controls is the offset of the 16 preset rows in the selection block. Statuses 0xf0-0x120 in
   steps of 16 (from the panel's type field) become pseudo events (0x70) whose number is the type less
   first_bias (upper row) or second_bias (lower row). The *_item values are panel tree objects. */
enum {
    saved_controls = 0x1d10, parameter_item = 7, program = 0xc0, pressure = 0xd0,
    bend = 0xe0, special_first = 0xf0, special_last = 0x120, special_step = 16,
    special_status = 0x70, first_bias = 10, second_bias = 6, limit_item = 24,
    output_item = 19, route_item = 21, preview_item = 8, label_width = 50, label_item = 10,
    second_width = 11, second_item = 22
};

static void change_page(short normal)
{
    void *tree = st_cell_pointer(st_page_tree_ptr);
    st_put_word(st_midi_parameter_word, normal);
    draw_dialog_value_field(page_type);
    if (normal)
        draw_dialog_value_field(page_note);
    update_panel_object_visibility(normal, preview_item, tree);
    if (update_panel_object_visibility(normal, limit_item, tree) && normal) {
        update_panel_object_visibility(both_buttons, output_item, tree);
        draw_page_output_name();
    }
    update_panel_object_visibility(normal, route_item, tree);
    draw_midi_panel_labels();
    set_up_object7_tables();
    st_put_word(st_page_count_word, normal ? normal_fields : transform_fields);
    if (normal) {
        draw_object_text_padded(label_width, label_item, atari_mem + st_extension_padding_text, tree);
        draw_object_text_padded(second_width, second_item, atari_mem + st_extension_padding_text, tree);
    }
    st_put_word(st_dialog_active_word, st_word(st_dialog_active_word) + 1);
    redraw_page_preserving_field(preview_item);
    st_put_word(st_dialog_active_word, st_word(st_dialog_active_word) - 1);
}

/* 0x1178A0 apply_midi_panel_field
   A changed panel value: the type field switches between the normal and the transform page, the port
   field moves the panel to another port, and a channel slider sends its event at the song position
   (program changes are only previewed while being dragged). */
void apply_midi_panel_field(long value, void *field, void *address)
{
    if (be_read16(field) == parameter_item) {
        draw_page_field(page_limits, -1);
        return;
    }
    if (descriptor_word(field, field_offset) < 0)
        return;

    unsigned char *data = panel_data();
    short offset = (short)(st_address(address) - st_address(data));
    if (offset == type_field) {
        change_page((short)(value < transform_page));
        return;
    }
    if (offset == port_field) {
        int port = (int8_t)data[port_field];
        st_put_word(st_midi_panel_port_offset_word, port * channel_count);
        track_parameter_set(thru_parameter, thru_track, (short)(port * port_stride));
        draw_page_output_name();
        return;
    }
    bool lower = offset >= second_row;
    if (offset >= second_row + channel_count || (!lower && offset >= channel_count))
        return;
    short channel = lower ? (short)(offset - second_row) : offset;
    int type = (int8_t)data[type_field];
    short status = (short)(type * decoded(st_strength_ptr) * 2);
    short note = (int8_t)data[note_field];
    if (status == program && st_word(st_dragging_value_word) && st_word(st_mouse_buttons_word)) {
        request_midi_event_preview(status, channel, (short)value, 0);
        return;
    }
    if (status == program || status == pressure) {
        note = (short)value;
    } else if (status == bend) {
        note = 0;
    } else if (status >= special_first && status <= special_last && !(status % special_step)) {
        status = special_status;
        note = (short)(type - (lower ? second_bias : first_bias));
    }
    insert_event_at_song_position((short)(status + channel), note, (short)value);
}

/* 0x117AA0 handle_midi_panel_value */
void handle_midi_panel_value(long value, short index, void *field, void *address, long context)
{
    (void)index;
    (void)context;
    apply_midi_panel_field(value, field, address);
    short changed = (short)(st_address(address) - (uint32_t)st_long(st_page_data_long));
    if (descriptor_word(field, field_offset) < 0 || changed < 0 || changed >= channel_count
        || st_word(st_mouse_buttons_word) != 1 || !st_word(st_dragging_value_word)
        || !test_field_selection_bit(changed))
        return;

    short delta = (short)((short)value - st_word(st_panel_field_origin_word));
    for (short channel = 0; channel < channel_count; ++channel) {
        if (channel == changed || !test_field_selection_bit(channel))
            continue;
        unsigned char *cell = panel_data() + channel;
        short adjusted = (short)(delta + (int8_t)*cell);
        *cell = (unsigned char)(adjusted < 0 ? 0 : adjusted > maximum_velocity ? maximum_velocity : adjusted);
        apply_midi_panel_field(*cell, field, cell);
        draw_page_parameter_value(page_channels, channel);
    }
}

/* 0x11763C edit_selected_midi_fields
   Preset row `group`: save stores the channel values (unselected ones as mute_bit when a modifier is
   held); recall applies the stored ones, or with Shift selects the channels that have a value. */
void edit_selected_midi_fields(short save, short group)
{
    unsigned char *row = st_cell_pointer(st_selection_long) + saved_controls + (group & channel_mask) * channel_count;
    show_busy_mouse();
    for (short channel = 0; channel < channel_count; ++channel) {
        if (save) {
            bool selected = !st_word(st_event_keys_word) || test_field_selection_bit(channel);
            row[channel] = selected ? panel_data()[channel] : mute_bit;
        } else if (st_word(st_event_keys_word) & shift_keys) {
            set_field_selection_bit(channel, (short)(row[channel] < mute_bit));
        } else if (row[channel] < mute_bit) {
            unsigned char *cell = panel_data() + channel;
            *cell = row[channel];
            apply_midi_panel_field(*cell, st_cell_pointer(st_page_table_long), cell);
        }
    }
    if (save) {
        hide_mouse();
        draw_field_selection_bars();
        restore_mouse_shape(0);
    }
    show_arrow_mouse();
}
