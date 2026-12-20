/* Remote commands, MIDI panel transforms and repeated transport clicks. */
#include "midi_panel.h"

/* remote_count: remote keys, mapped to main page buttons by st_remote_buttons_word.
   controller: transform selector used for panel controllers. output_rows,
   limit_rows, input_rows, fixed_input: byte offsets of tables in object 7 (one
   row_stride row per panel page). first_output .. input_field: panel field
   numbers bound to those tables. last_click: transport click counter wraps after it. */
enum {
    remote_count = 11, controller = 7, output_rows = 0x1310, limit_rows = 0x1710,
    input_rows = 0x1b10, row_stride = 256, input_stride = 64, fixed_input = 0x1b20,
    limit_bias = 6, output_bias = 10, last_click = 10, first_output = 12, second_output = 18,
    first_input = 19, second_input = 22, lower_field = 15, lower_copy = 13, upper_field = 14,
    input_field = 21, lower_offset = 14, upper_offset = 15
};

/* 0x113550 dispatch_remote_note_command */
void dispatch_remote_note_command(void)
{
    short key = (short)(decoded(st_remote_note_ptr) - decoded(st_svc12_58_ptr));
    set_decoded(st_remote_note_ptr, 0);
    if (decoded(st_remote_key_ptr) && key >= 0 && key < remote_count && !st_word(st_editor_open_word))
        main_button_command((short)be_read16(atari_mem + st_remote_buttons_word + 2 * key));
}

/* 0x117D2A capture_midi_panel_transform
   With the right button held, the song range played while it is held becomes the
   range; after confirmation the panel's current setting is applied to it. */
void capture_midi_panel_transform(void)
{
    short item = st_word(st_selected_page_word);
    if (item != note_field && item != second_row)
        return;
    short selector = atari_mem[st_midi_panel_selector_byte];
    short value = atari_mem[st_panel_value_byte];
    if (item == second_row) {
        value = (short)(selector - limit_bias);
        selector = controller;
    } else if (selector >= transform_page) {
        value = (short)(selector - output_bias);
        selector = controller;
    }

    long first = -1, last = 0;
    if (st_word(st_mouse_buttons_word) == 2) {
        first = song_position();
        show_busy_mouse();
        while (st_word(st_mouse_buttons_word)) {
            redraw_midi_panel_controls();
            read_mouse();
        }
        last = song_position();
        show_arrow_mouse();
    }
    if (alert_from_text(2, atari_mem + st_capture_key_byte) == 2)
        transform_events_in_tick_range((short)(selector << 4), st_word(st_page_index_word), value, first, last);
}

/* Negative offsets in these field records refer to bytes in object 7. */
static void bind_panel_field(short field, int offset)
{
    be_write16(page_descriptor(field) + field_offset, (uint16_t)-offset);
}

/* 0x118468 set_up_object7_tables */
void set_up_object7_tables(void)
{
    int page = atari_mem[st_midi_panel_selector_byte] - transform_page;
    long data = svc_15(object_header, settings_object);
    st_put_long(st_selection_long, data);
    short row = (short)(page * row_stride);
    st_put_long(st_settings_row_long, data + output_rows + row);
    int base = st_word(st_selected_page_word) == second_row ? limit_rows : output_rows;
    int channel = st_word(st_page_index_word) & channel_mask;
    short output = (short)(base + row + channel * channel_count);
    st_put_word(st_panel_output_table_word, output);
    st_put_long(st_panel_output_data_long, data + output);
    int input = input_rows + page * input_stride;
    bind_panel_field(first_output, output);
    bind_panel_field(second_output, output + 1);
    bind_panel_field(first_input, input);
    bind_panel_field(second_input, input + row_stride);
    bind_panel_field(lower_field, output + lower_offset);
    bind_panel_field(lower_copy, output + lower_offset);
    bind_panel_field(upper_field, output + upper_offset);
    bind_panel_field(input_field, page < 0 ? fixed_input : input);
}

/* 0x11CB74 transport_click_loop
   Repeat the main page button under the mouse while a button is held. */
void transport_click_loop(void)
{
    for (;;) {
        short mouse_x = st_word(st_mouse_x_word), mouse_y = st_word(st_mouse_y_word);
        short item = objc_find((void *)st_cell_pointer(st_main_tree_ptr), 0, gem_depth, mouse_x, mouse_y);
        if (item == -1 || mouse_x > (short)(st_word(st_work_x_word) + st_word(st_work_width_word)) ||
            mouse_y > (short)(st_word(st_work_y_word) + st_word(st_work_height_word)))
            return;
        main_button_command(item);
        if (st_word(st_page_mouse_word) || st_word(st_editor_open_word))
            break;
        read_mouse();
        if (!st_word(st_mouse_buttons_word))
            break;
    }
    st_put_word(st_click_state_word, 0);
    short count = st_word(st_transport_click_word);
    st_put_word(st_transport_click_word, count == last_click ? 0 : count + 1);
    st_put_word(st_display_pending_word, st_word(st_display_pending_word) + 1);
}
