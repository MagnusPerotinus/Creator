/* Two-pass MIDI learn, channel presets, and the control panel hooks. */
#include "midi_panel.h"
#include <string.h>

/* midi_device is the BIOS MIDI device; input_driver the XBIOS extension call also used by unitor.c.
   *_item are panel tree objects. confirm_all is the atari_mem offset of a language key. key_low ...
   help_key are the scan codes of F3-F10, Shift+F3-F10 and Help passed on to the main page.
   panel_prompt makes update_file_menu_texts show a text. */
enum {
    midi_device = 3, input_driver = 0x6c81, system_message = 0xf1, learn_size = 14,
    learn_item = 8, cycle_mode = 9, copy_item = 12, preset_item = 20, capture_item = 25,
    all_groups = 18, confirm_all = 0x32cbb, preset_pitch = 26, key_low = 0x3d00,
    key_high = 0x4400, shifted_low = 0x5600, shifted_high = 0x5d00, help_key = 0x6200,
    panel_prompt = 32000, redraw_digits = 31, save_screen = 64, thru_dialog = 8,
    thru_fields = 0x290, thru_size = 16, click_bytes = 6, remote_limit = 10,
    remote_mode = 12, display_mode = 14, thru_count = 10
};

/* 0x1157CE edit_midi_thru */
void edit_midi_thru(void)
{
    unsigned char data[thru_size];
    short channel = (short)song_header_get(mode_offset);
    be_write16(data, channel != 0);
    be_write16(data + 2, channel > channel_count || channel < 0 ? 0 : (uint16_t)channel);
    memcpy(data + 4, st_cell_pointer(st_click_port_ptr), click_bytes);
    be_write16(data + remote_limit, (uint16_t)decoded(st_svc12_58_ptr));
    be_write16(data + remote_mode, (uint16_t)decoded(st_remote_mode_ptr));
    be_write16(data + display_mode, (uint16_t)st_word(st_thru_display_word));
    st_put_word(st_page_change_word, 1);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)apply_thru_dialog_settings);
    run_dialog_default(thru_dialog, 0, 0, atari_mem + st_length_fields_words + thru_fields, data, thru_count);
}

static bool next_input(short *value)
{
    *value = st_word(st_midi_read_state_word);
    if (*value) {
        st_put_word(st_midi_read_state_word, 0);
        return true;
    }
    if (!Bconstat(midi_device))
        return false;
    *value = (short)(Bconin(midi_device) & UINT8_MAX);
    return true;
}

/* 0x11804A read_midi_panel_input
   MIDI learn: records up to count incoming bytes from the first status byte on, data bytes stored as
   value + 2. With compare set a second message is read and every data byte that differs becomes 1.
   A second status byte ends the message unless the learn was started with the right button; a mouse
   click ends the input. */
void read_midi_panel_input(short count, short compare, short field, void *target)
{
    show_busy_mouse();
    short saved = (short)xbios(input_driver, 2, 0);
    xbios(input_driver, 1, 0, 1, saved);
    if (!compare) {
        while (Bconstat(midi_device))
            Bconin(midi_device);
        st_put_word(st_midi_read_state_word, 0);
        st_put_word(st_midi_read_buttons_word, st_word(st_mouse_buttons_word));
        wait_mouse_release();
    }
    st_put_word(st_mouse_buttons_word, 0);
    unsigned char *bytes = target;
    short used = 0;
    bool started = false;
    while (!st_word(st_mouse_buttons_word) && used < count) {
        read_mouse();
        short value = 0;
        if (!next_input(&value))
            continue;
        if (value < system_message) {
            short encoded = (short)(value + 2);
            if (value >= mute_bit) {
                if (!started) {
                    started = true;
                    encoded = value;
                } else if (st_word(st_midi_read_buttons_word) != 2) {
                    st_put_word(st_midi_read_state_word, value);
                    break;
                }
            }
            if (started) {
                if (!compare) {
                    bytes[used] = (unsigned char)encoded;
                } else if (encoded != bytes[used]) {
                    if (value >= mute_bit)
                        break;
                    bytes[used] = 1;
                }
                ++used;
            }
        }
        redraw_page_preserving_field(field);
    }
    if (used && !compare && used < count)
        memset(bytes + used, 0, (size_t)(count - used));
    redraw_page_preserving_field(field);
    show_arrow_mouse();
    xbios(input_driver, 1, 0, saved);
}

/* Copy: the selected channel's value goes to all channels (right button: only the selected ones). For
   transforms with all groups selected it copies the table to all 16 groups after a confirmation. */
static void copy_controls(void)
{
    if (transforms() && st_word(st_selected_page_word) == all_groups) {
        if (alert_from_text(2, atari_mem + confirm_all) == 2) {
            unsigned char *rows = st_cell_pointer(st_settings_row_long);
            for (int group = 0; group < channel_count; ++group)
                memmove(rows + group * channel_count, panel_table(), channel_count);
        }
        return;
    }
    for (short channel = 0; channel < channel_count; ++channel) {
        if (st_word(st_mouse_buttons_word) == 2 && !test_field_selection_bit(channel))
            continue;
        unsigned char *data = panel_data();
        data[channel] = data[st_word(st_page_index_word)];
        apply_midi_panel_field((int8_t)data[channel], st_cell_pointer(st_page_table_long), data + channel);
    }
}

/* 0x117DD4 handle_midi_panel_click */
short handle_midi_panel_click(short item)
{
    /* A click outside the panel goes to the main page, with the panel's modal state lifted meanwhile. */
    if (item < 0) {
        short previous = st_word(st_panel_output_word);
        st_put_word(st_page_change_word, 0);
        st_put_word(st_modal_input_word, 0);
        st_put_word(st_panel_output_word, 0);
        short edge = (short)(st_word(st_arrange_y_word) - 2 * st_word(st_font_height_word));
        if (st_word(st_editor_open_word) != 1 || st_word(st_mouse_y_word) < edge)
            main_page_mouse_click();
        st_put_word(st_modal_input_word, 1);
        st_put_word(st_page_change_word, 1);
        st_put_word(st_panel_output_word, previous);
        return 0;
    }
    switch (item) {
    case capture_item:
        capture_midi_panel_transform();
        break;
    case cycle_mode:
        if (transforms()) {
            short next = (short)(st_word(st_click_mode_word) + 1);
            st_put_word(st_click_mode_word, next < 3 ? next : 0);
            return refresh_panel;
        }
        break;
    case copy_item:
        copy_controls();
        return refresh_panel;
    case preset_item: {
        /* One of the preset buttons, preset_pitch pixels apart: the right button stores, else recalls. */
        short distance = (short)(st_word(st_mouse_x_word) + 4 - st_word(st_selection_bars_x_word));
        edit_selected_midi_fields((short)(st_word(st_mouse_buttons_word) == 2), (short)(distance / preset_pitch));
        return refresh_panel;
    }
    case learn_item:
        if (transforms()) {
            read_midi_panel_input(learn_size, 0, page_limits, panel_table());
            read_midi_panel_input(learn_size, 1, page_limits, panel_table());
        }
        break;
    default:
        break;
    }
    return 0;
}

/* 0x11819C dispatch_midi_panel_key */
short dispatch_midi_panel_key(void)
{
    short scan = st_word(st_scan_word);
    short key = st_word(st_key_code_word);
    if (key == '\r' || key == ' ' || key == '*' || key == '.' || key == '/' || key == '0' || key == 'r'
        || (scan >= key_low && scan <= key_high) || (scan >= shifted_low && scan <= shifted_high)
        || scan == help_key)
        key_command();
    return 0;
}

static short panel_frame(int count, int challenge)
{
    (void)count;
    (void)challenge;
    draw_midi_panel_output();
    return 0;
}

/* 0x118306 open_midi_control_panel */
void open_midi_control_panel(void)
{
    short saved = decoded(st_transport_mode_ptr);
    set_decoded(st_transport_mode_ptr, UINT8_MAX);
    short port = (short)(track_parameter_get(thru_parameter, thru_track) & port_mask);
    atari_mem[st_midi_panel_port_index_byte] = (unsigned char)(port >> port_shift);
    st_put_word(st_midi_panel_port_offset_word, port >> 1);
    track_parameter_set(thru_parameter, thru_track, port);
    set_decoded(st_preview_object_ptr, 1);
    st_put_word(st_page_change_word, 1);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)handle_midi_panel_value);
    st_put_word(st_page_refresh_word, 1);
    st_write_pointer(atari_mem + st_page_update_hook, (const void *)(uintptr_t)redraw_midi_panel_controls);
    st_put_word(st_page_click_word, 1);
    st_write_pointer(atari_mem + st_page_click_hook, (const void *)(uintptr_t)handle_midi_panel_click);
    st_put_word(st_page_key_word, 2);
    st_write_pointer(atari_mem + st_page_key_hook, (const void *)(uintptr_t)dispatch_midi_panel_key);
    st_put_word(st_page_text_word, 1);
    st_write_pointer(atari_mem + st_frame_hook, (const void *)(uintptr_t)panel_frame);
    st_put_word(st_page_wait_hook_word, 1);
    st_write_pointer(atari_mem + st_page_wait_hook, (const void *)(uintptr_t)redraw_midi_panel_controls);
    st_put_word(st_panel_redraw_pending_word, redraw_digits);
    st_put_word(st_midi_panel_word, 2);
    st_put_word(st_redraw_tracks_word, 0);
    st_put_word(st_panel_input_word, 0);
    save_field_and_enter_editor();
    update_file_menu_texts(panel_prompt, (long)st_address(find_text(atari_mem + st_key_bw_byte)));
    unsigned char *fields = atari_mem + st_selection_table_words;
    st_write_pointer(atari_mem + st_page_table_long, fields);
    set_up_object7_tables();
    st_put_word(st_screen_flags_word, save_screen);
    run_dialog_at(-1, 0, page_type, fields, atari_mem + st_panel_data_byte,
                  st_word(st_main_dialog_x_word), st_word(st_main_dialog_y_word),
                  transforms() ? transform_fields : normal_fields);
    update_file_menu_texts(-1, 0);
    st_put_word(st_midi_panel_word, 0);
    set_decoded(st_transport_mode_ptr, saved);
    copy_object_header(0, 1);
}
