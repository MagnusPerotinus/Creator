/* The Sync Reference dialog edits the first and last points of track
   five. Store positions without the song's bar-one bias on the page. */
#include "field_edit.h"
#include <string.h>

/* start_time .. position_item: field ids (first word of a field entry) passed to
   handle_sync_reference_action. load_item .. locate_item: object numbers returned
   by the dialog. save_label, load_label, locate_label: ST addresses of texts.
   sync_dialog: negative, so the tree comes from Creator's own table at
   st_dialog_trees_byte rather than the resource file. invalid_rate: loader
   status code for a bad frame format. existing: dialog flag set when track five
   already holds a sync reference. */
enum {
    sync_track = 5, frame_rate_item = 5, end_field = 7, position_field = 5,
    redraw_position = 0x100, format_mask_byte = 0xfe, normal_rate = 30, alternate_rate = 48,
    time_mask = 0x7fffffff, invalid_rate = 42, rate_scale = 25,
    start_time = 10, tempo_item_id = 17, start_tick = 19, end_tick = 22, format_item = 24,
    source_item = 32, rate_item = 35, accessory_item = 38, saved_item = 41, position_item = 44,
    source_change = 8, end_offset = 24, tick_offset = 12, amount_offset = 10, track_name = 22,
    sync_dialog = -7, sync_fields = 0x1f8, left_margin = 70, field_count = 14,
    load_item = 11, save_item = 12, select_item = 15, new_item = 20, from_track = 26,
    return_editor = 33, locate_item = 39, command_code = 62, existing = 0x1000,
    label_width = 8, save_label = 0x3424c, load_label = 0x34249, locate_label = 0x3424f,
    menu_status = 32000, reset_driver = 9, locate_command = 24, text_offset = 0xb8,
    digits_offset = 7, digit_count = 11, locate_driver = 10
};

/* 0x127CD0 redraw_sync_position_and_meters */
short redraw_sync_position_and_meters(void)
{
    if (decoded(st_sync_flags_ptr) & redraw_position)
        draw_position_fields();
    draw_track_meters(1);
    return 0;
}

/* 0x127F8A set_sync_reference_rate */
void set_sync_reference_rate(void)
{
    set_decoded(st_svc12_b2_ptr, (st_long(st_reference_format_long) & 1) ? alternate_rate : normal_rate);
}

static void set_reference(long value)
{
    st_put_long(st_reference_format_long, value);
    be_write32(st_cell_pointer(st_loader_d4_ptr), (uint32_t)value & format_mask_byte);
    set_sync_reference_rate();
}

/* 0x127CF0 refresh_sync_reference_field */
short refresh_sync_reference_field(short field_index)
{
    if (field_index == frame_rate_item) {
        set_reference((long)be_read32(st_cell_pointer(st_sync_position_ptr)));
        uint32_t time = (uint32_t)st_long(st_reference_format_long);
        write_field_value(st_long(st_page_table_long), st_long(st_page_data_long),
                          (short)(time >> word_bits_in_long), (short)time, 0, 0);
        draw_dialog_value_field(0);
    }
    return 0;
}

static unsigned char *reference_events(void)
{
    return st_pointer((uint32_t)svc_15(object_header, sync_track));
}

static void set_format(short format)
{
    set_decoded(st_frame_format_ptr, format);
    driver_command(3);
    svc_37();
}

/* 0x1283F8 apply_sync_reference_settings */
void apply_sync_reference_settings(void)
{
    if (object_has_data(sync_track)) {
        set_reference((long)(be_read32(reference_events() + record_size) & time_mask));
        short format = track_parameter_get(frame_rate_item, sync_track);
        if (format < 0 || format > 3) {
            set_decoded(st_loader_status_ptr, invalid_rate);
            format = 1;
        }
        if (format != decoded(st_frame_format_ptr)) {
            update_flag_by_index(0, 0, st_cell_pointer(st_run_ptr));
            set_format(format);
        }
    }
    set_decoded(st_svc12_da_ptr, tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr)) * rate_scale);
}

static void edit_reference(short item, long value, bool recorded)
{
    switch (item) {
    case start_time:
        set_reference(value);
        if (recorded) {
            unsigned char *event = reference_events();
            st_set_cursor(st_address(event));
            uint32_t time = be_read32(event + record_size) & time_mask;
            offset_sync_extension_events((long)(((uint32_t)value & (time_mask - 1)) - time));
        }
        break;
    case start_tick:
        st_put_long(st_reference_tick_long, value);
        if (recorded) {
            decode_at(st_address(reference_events()));
            svc_26(value + first_bar - position());
        }
        break;
    case format_item: {
        update_flag_by_index(0, 0, st_cell_pointer(st_run_ptr));
        if (!recorded)
            set_format((short)value);
        uint32_t data = (uint32_t)st_long(st_page_data_long);
        draw_field_page(st_long(st_page_tree_ptr), st_word(st_page_count_word), st_long(st_page_table_long),
                        (short)(data >> word_bits_in_long), (short)data, 0);
        break;
    }
    case accessory_item:
        alert_steady_eye_needed((short)value);
        set_decoded(st_svc12_d8_ptr, (short)value);
        break;
    case position_item:
        st_put_long(st_sync_reference_long, value);
        draw_position_fields();
        break;
    case rate_item:
    case source_item:
        set_decoded(item == rate_item ? st_svc12_d6_ptr : st_svc12_d0_ptr, (short)value);
        driver_command(source_change);
        break;
    case tempo_item_id:
        song_header_set(tempo_offset, value);
        retime_sync_reference_events(st_long(st_reference_tick_long) + first_bar, value, st_long(st_reference_format_long));
        break;
    case end_tick:
        st_put_long(st_sync_reference_tempo_long, value);
        break;
    case saved_item:
        be_write32(st_cell_pointer(st_saved_position_ptr), (uint32_t)value);
        break;
    default:
        break;
    }
}

/* 0x127D40 handle_sync_reference_action */
void handle_sync_reference_action(long value, short index, void *field, void *page, long context)
{
    (void)index;
    (void)page;
    (void)context;
    if (st_word(st_dragging_value_word))
        return;
    bool recorded = object_has_data(sync_track) != 0;
    edit_reference((short)be_read16(field), value, recorded);
    hide_mouse();
    if (recorded) {
        be_write32(st_cell_pointer(st_page_data_long) + end_offset, be_read32(st_cell_pointer(st_sync_cursor_offset_ptr)) & time_mask);
        draw_dialog_value_field(end_field);
        uint32_t tick = be_read32(st_cell_pointer(st_sync_cursor_offset_ptr) - record_size) & tick_mask;
        be_write32(st_cell_pointer(st_page_data_long) + tick_offset, tick - first_bar);
        draw_dialog_value_field(position_field);
    }
}

/* Show Save and Select only when track five holds a reference, and read its
   start time, start tick, tempo and last point back from the events. */
static void configure_page(bool recorded, void *tree)
{
    if (!recorded) {
        st_put_long(st_sync_reference_interval_long, st_long(st_reference_format_long));
        object_hide(save_item, tree);
        object_hide(select_item, tree);
        object_unhide(sync_track, tree);
        st_put_word(st_sync_dialog_command_word, command_code);
        st_put_word(st_sync_dialog_flags_word, st_word(st_sync_dialog_flags_word) & (existing - 1));
        return;
    }
    unsigned char *events = reference_events();
    decode_at(st_address(events));
    st_put_long(st_reference_format_long, (long)(be_read32(events + record_size) & time_mask));
    st_put_long(st_reference_tick_long, position() - first_bar);
    song_header_set(tempo_offset, decoded(st_velocity_ptr) + descriptor_word(events, amount_offset) * tempo_scale);
    seek_event_position(tick_mask, events);
    unsigned char *last = st_pointer(st_cursor_value() - record_size);
    st_write_pointer(atari_mem + st_sync_cursor_offset_ptr, last);
    st_put_long(st_sync_reference_interval_long, (long)(be_read32(last) & time_mask));
    st_put_long(st_sync_reference_tempo_long, (long)(be_read32(last - record_size) & tick_mask) - first_bar);
    st_set_cursor(st_address(events));
    object_unhide(save_item, tree);
    object_unhide(select_item, tree);
    object_hide(sync_track, tree);
    st_put_word(st_sync_dialog_command_word, command_code | existing);
    st_put_word(st_sync_dialog_flags_word, st_word(st_sync_dialog_flags_word) | existing);
}

/* Fill the dialog's data block (shared with the transform work area) from the
   loader and song settings. */
static void sync_fields_from_song(bool recorded)
{
    st_put_long(st_transform_work_long, st_long(st_reference_format_long));
    st_put_long(st_transform_range_start_long, st_long(st_reference_tick_long));
    be_write16(atari_mem + st_transform_range_end_long + 2, (uint16_t)decoded(st_frame_format_ptr));
    st_put_long(st_sync_dialog_tempo_long, st_long(st_sync_reference_tempo_long));
    st_put_long(st_sync_dialog_offset_long, (long)be_read32(st_cell_pointer(st_saved_position_ptr)));
    st_put_long(st_sync_dialog_header_long, song_header_get(tempo_offset));
    st_put_long(st_match_status_long, st_long(st_sync_reference_interval_long));
    st_put_long(st_sync_dialog_position_long, st_long(st_sync_reference_long));
    st_put_word(st_sync_dialog_rate_word, decoded(st_svc12_d6_ptr));
    atari_mem[st_sync_dialog_value_high_byte] = (unsigned char)decoded(st_sync_source_ptr);
    atari_mem[st_sync_dialog_value_low_byte] = (unsigned char)decoded(st_svc12_d8_ptr);
    atari_mem[st_sync_dialog_option_byte] = (unsigned char)decoded(st_svc12_d0_ptr);
    atari_mem[st_sync_dialog_track_byte] = (unsigned char)st_word(st_selected_track_word);
    atari_mem[st_sync_dialog_pattern_byte] = (unsigned char)st_word(st_selected_pattern_word);
    void *name = st_pointer((uint32_t)svc_15(track_name, sync_track));
    if (recorded)
        memcpy(atari_mem + st_sync_dialog_text_byte, name, label_width);
    else
        memset(atari_mem + st_sync_dialog_text_byte, ' ', label_width);
}

/* After confirmation, send the saved position (send_unitor_command code 24) and
   copy the time digits from the loader into the position display. */
static void locate_reference(void)
{
    if (alert_from_text(0, atari_mem + locate_label) != 2)
        return;
    wait_mouse_release();
    send_unitor_command(locate_command);
    draw_dialog_value_field(4);
    copy_bytes(digit_count, st_cell_pointer(st_loader_ptr) + text_offset,
               st_cell_pointer(st_digit_buffer_long) + digits_offset);
    driver_command(decoded(st_svc12_d8_ptr) ? locate_driver : 4);
    svc_37();
}

/* Run the button that closed the dialog. Returns true when the dialog should
   open again, false for exit buttons. */
static bool reference_action(short item, bool recorded)
{
    switch (item) {
    case new_item:
    case from_track: {
        show_busy_mouse();
        short object = object_number((int8_t)atari_mem[st_sync_dialog_track_byte], (int8_t)atari_mem[st_sync_dialog_pattern_byte]);
        long time = st_long(st_reference_format_long);
        long tempo = song_header_get(tempo_offset);
        create_sync_reference(st_long(st_reference_tick_long) + first_bar, st_long(st_sync_reference_tempo_long) + first_bar,
                              tempo, time, (short)(item == from_track), object);
        show_arrow_mouse();
        break;
    }
    case load_item:
    case save_item: {
        void *label = find_text(atari_mem + (item == load_item ? load_label : save_label));
        update_file_menu_texts(menu_status, (long)st_address(label));
        if (item == load_item)
            load_sync_reference(0);
        else
            save_sync_reference();
        driver_command(reset_driver);
        update_file_menu_texts(-1, 0);
        break;
    }
    case select_item:
        if (recorded)
            select_object_for_edit(sync_track);
        break;
    case locate_item:
        locate_reference();
        break;
    default:
        if (item == return_editor)
            st_put_word(st_reopen_word, 1);
        refresh_object_and_redraw();
        return false;
    }
    return true;
}

/* 0x127FD2 sync_reference_command */
void sync_reference_command(void)
{
    if (check_transport_mode_four())
        return;
    for (;;) {
        void *tree = st_cell_pointer(st_sync_tree_ptr);
        uint32_t cursor = st_cursor_value();
        bool recorded = object_has_data(sync_track) != 0;
        configure_page(recorded, tree);
        sync_fields_from_song(recorded);
        st_put_word(st_page_click_word, 1);
        st_put_word(st_page_change_word, 1);
        st_put_word(st_page_refresh_word, 1);
        st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)handle_sync_reference_action);
        st_write_pointer(atari_mem + st_page_update_hook, (const void *)(uintptr_t)redraw_sync_position_and_meters);
        st_write_pointer(atari_mem + st_page_click_hook, (const void *)(uintptr_t)refresh_sync_reference_field);
        short item = run_dialog_at(sync_dialog, 0, 0, atari_mem + st_map_fields_words + sync_fields,
                                   atari_mem + st_transform_work_long, left_margin, st_word(st_main_dialog_y_word), field_count);
        wait_mouse_release();
        decode_at(cursor);
        void *name = st_pointer((uint32_t)svc_15(track_name, sync_track));
        if (recorded)
            memcpy(name, atari_mem + st_sync_dialog_text_byte, label_width);
        if (!reference_action(item, recorded))
            return;
    }
}
