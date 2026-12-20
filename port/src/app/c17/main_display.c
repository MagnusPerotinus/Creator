/* Main timer refresh. One pass follows playback, paints changed
   indicators, then handles one phase of the original 50-step schedule. */
#include "main_buttons.h"
#include <string.h>

/* The *_phase values are steps of the 50-step schedule (st_update_state_word). window_top is wind_get's
   WF_TOP. last_song_tick is the position where a running song is stopped. menu_edge is the y below
   which the mouse is in the menu bar, score_edge the top of the score area in the editor. frame_check
   is the expected low byte of draw_frame_and_check_dongle. tick_format/left/top place the value the
   loader posts in st_desk_target_ptr. extension_offset selects "SON" in the song mask " @\200\\*.SON".
   sync_button_code ... undo_request are loader status codes (st_loader_status_ptr) handled by
   handle_status; the ignored_* codes only update the warning text without a redraw. */
enum {
    window_top = 10, update_period = 50, status_phase = 10, preview_phase = 20,
    track_phase = 25, quantize_phase = 30, end_phase = 40, after_track_phase = 35,
    display_interval = 13, running_interval = 6, editor_update = 10, score_edge = 397,
    menu_edge = 31, event_marker = 0xfffff, last_song_tick = 0xff400,
    shift_amount = 8, event_size_pair = 12, event_type = 0x2c, sync_threshold = 0xf0,
    internal_clock = 0xff, incoming_clock = 0xfd, data_size = 88,
    tempo_setting = 0x3f0, filename_limit = 8, extension_offset = 6,
    timer_slot = 13, display_limit = 63, frame_check = 0x81, frame_width = 17,
    mode_wait = 50000, warning_value = 10, warning_end = 16, tick_format = 0x41,
    tick_left = 30, tick_top = 286, sync_button_code = 0x58, stop_code = 0x2c,
    first_error = 0x21, second_error = 0x23, undo_request = 0x0e,
    ignored_1 = 0x25, ignored_2 = 0x1e, ignored_3 = 0x11, ignored_4 = 0x0d
};

static long loader_long(enum st_cell cell)
{
    return (long)be_read32(st_cell_pointer(cell));
}

/* Scrolls the arrange list or the open list editor (and the matrix) along with the play position. */
static void follow_playback(void)
{
    if (decoded(st_step_mode_ptr) || panel_active())
        return;
    if (!st_word(st_editor_open_word) && (song_header_get(arrange_setting) == 1 || st_word(st_arrange_view_word))
        && !st_word(st_button_option_word))
        follow_play_position(song_position());
    if (st_word(st_editor_open_word) == 1) {
        long tick = song_position() - st_long(st_tick_offset_long);
        follow_play_position(tick);
        if (st_word(st_matrix_enabled_word) && !st_word(st_score_active_word))
            update_matrix_editor(tick);
    }
}

/* Redraws the position fields when the song or sync position changed. A pending position request is
   applied only once the mouse buttons are released. */
static void refresh_position(void)
{
    if (st_word(st_screen_request_word)) {
        if (!buttons()) {
            st_put_word(st_screen_request_word, 0);
            set_song_position(st_long(st_requested_position_long));
        }
    } else if (st_long(st_displayed_song_long) != song_position()) {
        st_put_long(st_displayed_song_long, song_position());
        draw_position_fields();
    } else if (st_long(st_displayed_sync_long) != loader_long(st_sync_position_ptr)) {
        st_put_long(st_displayed_sync_long, loader_long(st_sync_position_ptr));
        draw_position_fields();
    }

    if (!st_word(st_editor_open_word)) {
        if (!panel_active()) {
            draw_track_meters(0);
            short request = st_word(st_redraw_tracks_word);   /* 2: parameter column only */
            if (request == 2) {
                st_put_word(st_redraw_tracks_word, 0);
                redraw_parameter_column();
            } else if (request) {
                redraw_tracks_and_column();
            }
        }
        refresh_transport_buttons();
    }
}

/* Takes the event the loader posted in st_sync_event_ptr and switches to internal sync (0xff) or to
   the song's sync mode 1 (0xfd) as its fifth byte says. */
static void sync_event(void)
{
    unsigned char *slot = st_cell_pointer(st_sync_event_ptr);
    unsigned char *event = st_read_pointer(slot);
    if (!event)
        return;
    be_write32(slot, 0);
    if (event[0] == event_type && event[1] >= sync_threshold) {
        if (event[4] == internal_clock)
            select_internal_sync();
        if (event[4] == incoming_clock)
            set_song_sync_mode(1);
    }
}

/* Runs only when the free song memory changed, i.e. events were added or removed: redraws the free
   space and the event count, and while recording with the list editor open moves its cursor along. */
static void refresh_free_space(void)
{
    unsigned char *limit = st_cell_pointer(st_limit_ptr);
    long free_bytes = (long)(be_read32(limit) - be_read32(st_cell_pointer(st_events_end_ptr)));
    if (free_bytes == st_long(st_free_bytes_long))
        return;
    st_put_long(st_free_bytes_long, free_bytes);
    sync_event();
    step_input_poll();
    draw_free_events();
    if (st_word(st_editor_open_word) == 1 && st_long(st_edited_count_long) != st_long(st_displayed_count_long)) {
        st_put_long(st_displayed_count_long, st_long(st_edited_count_long));
        draw_track_info_line(st_word(st_working_object_word), NULL);
    }
    if ((long)be_read32(limit + 4) != st_word(st_previous_display_word))
        be_write32(limit + 4, (uint32_t)svc_15(data_size, arrange_object));

    if (st_word(st_editor_open_word) != 1 || !decoded(st_external_sync_ptr))
        return;
    /* This test addresses words, even though row entries store longs. */
    if (!be_read16(atari_mem + st_row_entries_ptr + 2 * st_word(st_cursor_row_word)))
        st_set_cursor((uint32_t)st_long(st_object_events_ptr));
    st_put_word(st_cursor_row_word, st_word(st_visible_rows_word));
    set_decoded(st_step_mode_ptr, 1);
    st_run_cursor(st_decode_callback);
    if (position() < event_marker || decoded(st_flags_ptr)) {
        while (!check_panic_key()) {
            /* The original key poll also services the editor. */
        }
        redraw_editor();
    }
}

/* Redraws a changed tempo and follows the punch-in state with inverted colours. */
static void refresh_indicators(void)
{
    if (st_long(st_displayed_tempo_long) != decoded(st_tempo_ptr)) {
        /* With sync setting -1 (slave) the received tempo is also stored in the song header. */
        if (song_header_get(sync_offset) == -1)
            song_header_set(tempo_setting, decoded(st_tempo_ptr) * tempo_scale);
        if (active_item() == tempo_item)
            enable_boxed_text();
        draw_tempo_value();
        st_put_long(st_displayed_tempo_long, decoded(st_tempo_ptr));
        disable_boxed_text();
    }
    if (decoded(st_recording_ptr) && st_long(st_displayed_punch_long) != decoded(st_punched_in_ptr)) {
        publish_current_track_object();
        st_put_long(st_displayed_punch_long, decoded(st_punched_in_ptr));
        if (st_long(st_displayed_punch_long))
            set_colors_inverted();
        else
            set_colors_normal();
    }
}

static void refresh_editor(void)
{
    short ticks = st_word(st_update_ticks_word);
    st_put_word(st_update_ticks_word, ticks + 1);
    if (ticks > display_interval) {
        st_put_word(st_update_ticks_word, 0);
        notify_editors(editor_update);
    }
    if (st_word(st_update_ticks_word) == running_interval && decoded(st_run_ptr))
        notify_editors(editor_update);
    if (st_word(st_mouse_y_word) > score_edge && st_word(st_score_active_word))
        event_editor_click();
    if (!st_word(st_score_active_word) && st_word(st_matrix_enabled_word))
        draw_note_bar_area(1);
}

/* A song load requested by an event during playback (st_song_request_ptr): the event text after it
   names the file; ".SON" is appended to at most eight name characters and the song is loaded. */
static void load_requested_song(void)
{
    unsigned char *slot = st_cell_pointer(st_song_request_ptr);
    unsigned char *event = st_read_pointer(slot);
    if (!event || buttons())
        return;
    be_write32(slot, 0);
    if (!(event[record_size] & continuation) || !(event[event_size_pair] & continuation) || !decoded(st_run_ptr))
        return;

    uint32_t previous = st_cursor_value();
    st_set_cursor(st_address(event + event_size_pair));
    short length = read_event_text();
    st_set_cursor(previous);
    st_run_cursor(st_decode_callback);
    char *text = (char *)atari_mem + st_transform_work_long;
    int stem = 0;
    while (stem < length && stem < filename_limit && text[stem] != '.')
        ++stem;
    make_dos_file_name(text, atari_mem + st_song_extension_text + extension_offset);
    memcpy(text + stem, ".SON", sizeof ".SON");
    pc_strcpy((char *)atari_mem + st_song_name_byte, text);
    load_song_command(1);
    apply_song_transport_settings();
    apply_song_settings();
    draw_track_info_line(-1, atari_mem + st_song_name_byte);
    redraw_main_page_callback();
    update_file_menu_texts(-1, (uint16_t)length);
}

/* Main page work while no editor is open: channel flags, a pattern change requested by the play
   routine, the display after a recording, and a requested song load. */
static void refresh_arrange(void)
{
    if (decoded(st_channel_request_ptr)) {
        if (!decoded(st_step_mode_ptr) || (modifiers() & shift_keys))
            update_channel_flags();
        else
            set_decoded(st_channel_request_ptr, 0);
    }
    short pattern = decoded(st_requested_pattern_ptr);
    if (pattern) {
        set_decoded(st_requested_pattern_ptr, 0);
        if (arrange_pattern_coupled_while_stopped())
            change_pattern(pattern);
    }
    if (st_word(st_record_finish_word)) {
        redraw_editor_in_play_mode();
        if (!st_word(st_screen_flags_word))
            draw_pending_arrange_logo();
        redraw_locators_and_apply_transport();
    }
    load_requested_song();
}

/* Every other pass: remote note and button commands, the digit entry timeout, and the record channel
   shown in the track flags during a cycle recording. */
static void remote_commands(void)
{
    if (decoded(st_run_ptr) && st_word(st_copy_status_word))
        be_write32(st_cell_pointer(st_song_position_ptr), (uint32_t)(song_position() + st_word(st_copy_status_word)));
    if (decoded(st_remote_note_ptr))
        dispatch_remote_note_command();
    if (decoded(st_remote_button_ptr))
        dispatch_remote_button();
    short timeout = st_word(st_digit_timeout_word);
    if (timeout) {
        timeout = (short)(timeout - 3);
        st_put_word(st_digit_timeout_word, timeout < 0 ? 0 : timeout);
    }
    if (st_word(st_refresh_pending_word)) {
        st_put_word(st_refresh_pending_word, 0);
        set_decoded(st_relocate_ptr, relocation_mask);
    }
    if (decoded(st_stop_request_ptr))
        set_decoded(st_stop_request_ptr, 0);
    if (decoded(st_record_select_ptr) && (!decoded(st_recording_ptr) || decoded(st_punched_in_ptr))
        && !st_word(st_editor_open_word) && !panel_active()) {
        set_font_for_32_tracks();
        draw_parameter_field(decoded(st_record_channel_ptr) + 1, 0, (short)(st_word(st_track_flags_x_word) + 4),
                             track_top(track_index()), 0, 0);
        restore_parameter_font();
    }
    if (st_word(st_mouse_y_word) <= menu_edge && !panel_active())
        update_file_menu_texts(-1, 0);
}

/* Reacts to a status code from the loader (st_loader_status_ptr); unknown codes are written into the
   screen warning text. */
static void handle_status(short status)
{
    set_decoded(st_loader_status_ptr, 0);
    switch (status) {
    case sync_button_code:
        if (st_word(st_load_pending_word))
            st_put_word(st_load_pending_word, alert_from_text(2, atari_mem + st_load_prompt_byte) - 1);
        break;
    case stop_code:
        st_put_word(st_screen_countdown_word, 3);
        main_button_command(stop_button);
        set_decoded(st_loader_status_ptr, 0);
        alert_from_text(1, atari_mem + st_error_stop_byte);
        break;
    case first_error:
    case second_error:
        alert_from_text(1, atari_mem + (status == first_error ? st_error_first_byte : st_error_second_byte));
        st_put_word(st_screen_countdown_word, 3);
        break;
    case undo_request:
        if (st_word(st_shift_update_word)) {
            form_alert(0, (const char *)atari_mem + st_make_undo_text);
            read_shift_state();
            st_put_word(st_shift_update_word, modifiers() & shift_keys);
        }
        break;
    default: {
        unsigned char *warning = atari_mem + st_screen_warning_text;
        short_to_text(status, 4, warning + warning_value);
        warning[warning_end] = ')';
        warning[warning_end + 1] = '|';
        if (status != ignored_1 && status != ignored_2 && status != ignored_3 && status != ignored_4)
            refresh_screen_and_status_field(status);
        break;
    }
    }
}

/* Counts a word down; true when it just reached zero. */
static bool decrement(enum st_cell cell)
{
    short value = st_word(cell);
    st_put_word(cell, value - 1);
    return value == 1;
}

/* Phase 10 of the schedule: countdowns, the periodic dongle check while stopped, a requested
   play/stop cycle (st_screen_mode_word) and the loader status. */
static void status_update(void)
{
    if (st_word(st_key_repeat_word))
        decrement(st_key_repeat_word);
    if (st_word(st_bar_mode_word) && decrement(st_bar_mode_word)) {
        short result = update_signature_object(1);
        if (result && st_word(st_editor_open_word) == 1)
            redraw_editor();
        else
            restore_mouse_shape(result);
    }
    short clicks = st_word(st_click_state_word);
    st_put_word(st_click_state_word, clicks + 1);
    if (clicks > display_limit && !st_word(st_page_text_word) && !decoded(st_run_ptr)) {
        st_put_word(st_display_pending_word, 0);
        st_put_word(st_click_state_word, 0);
        short phase = st_word(st_update_state_word);
        short result = draw_frame_and_check_dongle((short)-phase, (short)-phase,
                                                  (short)(phase * 4 + frame_width), (short)(phase * 2 + 4), 0, 0);
        if ((uint8_t)result != frame_check)
            st_put_word(st_global_position_word, st_word(st_update_state_word));
    }
    if (st_word(st_panel_input_word) && !st_word(st_editor_open_word) && decrement(st_panel_input_word))
        redraw_tracks_and_parameters();
    if (st_word(st_motion_word)) {
        st_put_word(st_motion_word, 0);
        refresh_editor_list_slider();
    }
    if (st_word(st_screen_mode_word)) {
        set_decoded(st_column_off_ptr, 1);
        main_button_command(play_button);
        main_button_command(stop_button);
        st_count_down(mode_wait);
        main_button_command(stop_button);
        set_decoded(st_column_off_ptr, 0);
        st_put_word(st_screen_mode_word, 0);
    }
    short status = decoded(st_loader_status_ptr);
    if (status) {
        handle_status(status);
    } else if (loader_long(st_desk_target_ptr)) {
        draw_parameter_field(loader_long(st_desk_target_ptr), tick_format, tick_left, tick_top, 0, 0);
        be_write32(st_cell_pointer(st_desk_target_ptr), 0);
    }
}

static void read_top_window(void)
{
    unsigned char spare[2] = {0};
    wind_get(st_word(st_main_window_word), window_top, atari_mem + st_top_window_word, spare, spare, spare);
}

/* The work done at single steps of the 50-step schedule. */
static void scheduled_update(void)
{
    switch ((uint16_t)st_word(st_update_state_word)) {
    case status_phase: status_update(); break;
    case preview_phase:
        read_top_window();
        update_default_event_preview();
        break;
    case track_phase:
        if (st_word(st_timer_slots_word) != timer_slot) {
            st_put_word(st_update_state_word, after_track_phase);
            set_decoded(st_preview_track_ptr, decoded(st_active_track_ptr));
        }
        break;
    case quantize_phase: {
        if (st_word(st_editor_open_word) == 1 && st_word(st_key_mode_word))
            sync_locators_to_editor_cursor();
        short adjustment = (short)(decoded(st_strength_ptr) - shift_amount);
        if (adjustment)
            be_write32(st_cell_pointer(st_note_table_ptr), (uint32_t)(loader_long(st_note_table_ptr) - adjustment));
        update_playback_quantize();
        break;
    }
    case end_phase:
        if (decoded(st_run_ptr) && song_position() > last_song_tick)
            main_button_command(stop_button);
        break;
    default: break;
    }
}

/* 0x1161B2 update_screen */
void update_screen(void)
{
    follow_playback();
    if (st_word(st_key_pending_word))
        return;
    refresh_position();
    refresh_free_space();
    refresh_indicators();
    st_put_word(st_update_state_word, st_word(st_update_state_word) + 1);
    if (st_word(st_update_state_word) == update_period) {
        st_put_word(st_update_state_word, 0);
        if (!st_word(st_menus_enabled_word))
            compare_song_settings_block();
        st_put_word(st_menus_enabled_word, 1);
        read_top_window();
    }
    if (st_word(st_update_state_word) & 1)
        remote_commands();
    else if (!panel_active()) {
        if (st_word(st_editor_open_word) == 1)
            refresh_editor();
        else if (!st_word(st_editor_open_word))
            refresh_arrange();
    }
    scheduled_update();
}

/* 0x12878A update_screen_and_meters */
short update_screen_and_meters(void)
{
    update_screen();
    st_put_word(st_redraw_tracks_word, 0);
    if (!st_word(st_editor_open_word))
        draw_track_meters(0);
    return 0;
}
