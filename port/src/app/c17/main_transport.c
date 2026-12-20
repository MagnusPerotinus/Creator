/* Main transport buttons. Each action preserves the order of writes to
   the sequencer, which can read the shared loader cells between calls. */
#include "main_buttons.h"

/* key_delay and the repeats are Kbrate arguments: keyboard repeat delay and rate while running.
   stop_request is the svc_0C key that toggles the loader's run flag (pause). loop_field 0x14 is in fact
   the header's ghost link field (see track_loop.c and linked_tracks.c). The 0x335xx values are atari_mem
   offsets of two-character language keys for alert_from_text and find_text (src/mem/application.c):
   a7 record warning, a9 external, aa internal, ab master, ac slave, ad overwrite. status_message makes
   update_file_menu_texts show the given text in its status box. unitor_shift (22) and unitor_locate (5)
   are Unitor commands: toggle the position messages, and locate. */
enum {
    key_delay = 11, play_repeat = 6, stop_repeat = 8, all_outputs = 255,
    stop_request = 0x2e, alternate_source = 0x100, cycle_field = 0x1d,
    timer_offset = 8, reset_source = -99, loop_field = 0x14,   /* -99: init_object's "pattern is an object" */
    record_warning = 0x335cc, external_label = 0x335cf, internal_label = 0x335d2,
    master_label = 0x335d5, slave_label = 0x335d8, overwrite_warning = 0x335db,
    status_message = 32000, unitor_shift = 0x16, poll_rounds = 286,
    sync_object = 5, unitor_locate = 5   /* object 5 holds the sync (tempo) reference */
};

/* Common end of Stop: renew the record buffer and restore the output mode, tempo and menu bar. */
static void finish_stop(void)
{
    short editor = st_word(st_editor_open_word);
    short panel = editor ? 0 : st_word(st_midi_panel_word);
    if (!editor && !panel) {
        enable_boxed_text();
        redraw_track_row();
        disable_boxed_text();
        st_put_word(st_redraw_depth_word, 0);
    }
    renew_song_and_refresh_cursor(editor, panel, 0);
    if (panel_active()) {
        clear_track_channel(1);
        set_decoded(st_transport_mode_ptr, all_outputs);
    } else {
        set_decoded(st_transport_mode_ptr, (short)song_header_get(mode_offset));
    }
    set_decoded(st_record_select_ptr, 0);
    set_decoded(st_move_depth_ptr, 0);
    apply_song_tempo();
    if (!panel_active())
        update_file_menu_texts(-1, 0);
    update_play_click_state();
}

/* Stops playback and ends a recording (finish_recording). Stop while not running returns to the first
   bar. With the right button neither happens and svc_18 (stop playing) is not called either. */
static void stop_playback(void)
{
    st_put_word(st_record_state_word, 0);
    Kbrate(key_delay, stop_repeat);
    short base = st_word(st_record_base_word);
    st_put_word(st_timer_slots_word, dongle_low_byte((short)(base + timer_offset), (short)(base + 1), 0));
    set_decoded(st_stop_slot_ptr, 0);
    short object = current_object_number();
    set_decoded(st_punched_in_ptr, 0);
    if (!decoded(st_run_ptr) && !decoded(st_external_sync_ptr) && buttons() != 2) {
        set_song_position(first_bar);
        set_tempo_from_header();
        set_decoded(st_transpose_ptr, 4);
        if (!panel_active() && !st_word(st_editor_open_word) && song_header_get(arrange_setting)) {
            st_set_cursor((uint32_t)st_long(st_object_events_ptr));
            st_put_word(st_area_y_word, 0);
            center_list_on_cursor(1);
        }
    }
    set_colors_normal();
    if (buttons() != 2)
        svc_18();
    st_put_word(st_default_pending_word, 0);
    finish_recording(object, object, 0);
    restore_sync_mode();
    finish_stop();
}

/* After the 'C' key (main_keys.c) st_file_mode_word holds the track to copy: Stop then copies it to
   the current track and ends the copy prompt. Otherwise it stops the Unitor (command 0) and playback. */
static void stop_click(short object)
{
    short source = st_word(st_file_mode_word);
    if (!source) {
        send_unitor_command(0);
        stop_playback();
        return;
    }
    if (object != source)
        copy_track_command(source, object);
    redraw_tracks_and_column();
    update_file_menu_texts(-1, 0);
}

/* Record Ready: the track's header goes to the record buffer. An empty track sets external sync state 1
   with inverted colours; a track with events is published to the play routine with the recording flag
   set. A click while the recording flag is set but the sequencer is not running clears it again. */
static void ready_click(short object)
{
    if (!st_word(st_selected_pattern_word) || decoded(st_external_sync_ptr))
        return;
    if (panel_active())
        clear_track_channel((short)-object);
    copy_object_header(object, 1);
    copy_object_header(1, 0);
    short recording = decoded(st_recording_ptr);
    short running = recording ? decoded(st_run_ptr) : 0;
    if (recording && !running) {
        set_decoded(st_recording_ptr, 0);
        update_file_menu_texts(-1, 0);
        return;
    }
    st_put_word(st_record_state_word, 2);
    renew_song_and_refresh_cursor(recording, running, 0);
    set_decoded(st_click_on_ptr, 1);
    long track = track_directory_entry();
    if (song_header_get(directory_offset) == track) {
        set_colors_inverted();
        set_decoded(st_external_sync_ptr, 1);
    } else {
        publish_current_track_object();
        set_decoded(st_recording_ptr, 1);
        set_decoded(st_punched_in_ptr, 0);
        set_decoded(st_transport_mode_ptr, all_outputs);
    }
    update_transport_display_state();
}

static void display_sync(int key)
{
    void *label = find_text(atari_mem + key);
    update_file_menu_texts(status_message, (long)st_address(label));
}

/* Shift + Record: records the sync reference into object 5 (external sync state 4). Depending on the
   song's sync setting (sync_offset: 1 master, -1 slave, 2 reference) it starts from the first bar or
   from the reference position, and names the mode in the status box. */
static void record_sync_track(void)
{
    select_object_for_edit(sync_object);
    init_object(reset_source, 1, 1);
    copy_object_header(1, 0);
    if (song_header_get(cycle_offset))
        edit_song_field(cycle_field, 1);
    set_decoded(st_external_sync_ptr, 4);
    set_decoded(st_move_depth_ptr, 1);
    apply_song_tempo();
    if (song_header_get(sync_offset) != 2) {
        set_song_position(first_bar);
        if (song_header_get(sync_offset) == 1)
            display_sync(master_label);
        if (song_header_get(sync_offset) == -1)
            display_sync(slave_label);
        return;
    }
    bool alternate = (decoded(st_sync_flags_ptr) & alternate_source) != 0;
    set_song_position(st_long(st_reference_tick_long) + first_bar - alternate);
    set_tempo_from_header();
    /* Yield to the play routine while it completes the relocation. */
    while (decoded(st_relocate_ptr))
        st_count_down(poll_rounds);
    if (alternate) {
        set_decoded(st_run_ptr, decoded(st_run_ptr) | alternate_source);
        set_decoded(st_transpose_ptr, 3);
        display_sync(external_label);
    } else {
        be_write32(st_cell_pointer(st_reference_format_ptr), (uint32_t)st_long(st_reference_format_long));
        be_write32(st_cell_pointer(st_sync_position_ptr), 0);
        display_sync(internal_label);
    }
    set_decoded(st_click_on_ptr, 1);
}

/* Starts a recording in external sync state 1, after save_track_for_undo moved the track's events to
   Undo, or, with the right button on a track with events, in state 2, which keeps the events. A ghost
   track asks first (button 1 cancels) and loses its link. */
static void record_track(short button, short object, short previous_sync)
{
    st_put_word(st_record_state_word, 1);
    short mode = 1;
    if (buttons() == 2 && object_has_data(object)) {
        if (track_parameter_get(loop_field, object) && alert_from_text(1, atari_mem + overwrite_warning) == 1) {
            set_colors_normal();
            return;
        }
        track_parameter_set(loop_field, object, 0);
        mode = 2;
        prepare_track_header_copy();
        st_put_word(st_redraw_tracks_word, 1);
    } else {
        save_track_for_undo();
    }
    set_decoded(st_record_channel_ptr, 0);
    set_decoded(st_click_on_ptr, 1);
    if (button == record_button && (!song_header_get(sync_offset) || previous_sync)) {
        select_internal_sync();
        if (buttons())
            set_decoded(st_transpose_ptr, 3);
        svc_27(get_play_start_position(1));
    }
    /* A dongle (cartridge port) reply, kept for a later check. */
    short token = dongle_low_byte(decoded(st_active_track_ptr), (short)(decoded(st_active_pattern_ptr) * 2), 0);
    st_put_word(st_button_parameter_word, token);
    set_decoded(st_external_sync_ptr, mode);
    update_transport_display_state();
    if (panel_active()) {
        set_decoded(st_transport_mode_ptr, all_outputs);
        clear_track_channel(object);
    }
}

/* Records into the current track (never in pattern 0). With the MIDI panel open a track with events asks
   first: button 1 cancels, button 3 records as with the right button. Shift records the sync track. */
static void start_recording(short button, short object)
{
    short pattern = st_word(st_selected_pattern_word);
    if (!pattern)
        return;
    short argument = 0;
    if (panel_active()) {
        if (buttons() != 2 && object_has_data(object)) {
            short choice = alert_from_text(3, atari_mem + record_warning);
            if (choice == 1)
                return;
            if (choice == 3)
                st_put_word(st_mouse_buttons_word, 2);
        }
        pattern = (short)clear_track_channel((short)-object);
        argument = (short)(object < 0 ? -object : object);
    }
    short previous_sync = decoded(st_external_sync_ptr);
    renew_song_and_wait_for_header(pattern, argument);
    Kbrate(key_delay, play_repeat);
    set_colors_inverted();
    set_decoded(st_recording_ptr, 0);
    set_decoded(st_punched_in_ptr, 0);
    if (modifiers() & shift_keys)
        record_sync_track();
    else
        record_track(button, object, previous_sync);
}

/* Punch: while recording it toggles punched-in; otherwise it stops a pending record state or starts a
   recording as with the right button (keeping the track's events). */
static void punch_click(short object)
{
    if (decoded(st_recording_ptr)) {
        if (decoded(st_punched_in_ptr)) {
            set_decoded(st_punched_in_ptr, 0);
        } else {
            set_decoded(st_punched_in_ptr, 1);
            publish_current_track_object();
        }
        return;
    }
    st_put_word(st_mouse_buttons_word, 2);
    if (decoded(st_external_sync_ptr))
        stop_playback();
    else
        start_recording(punch_button, object);
}

/* Record. record_alternate (a synthetic command) acts as a right click. With a Unitor the button sends
   Unitor commands instead: Shift toggles the position messages, the right button sends 1 (play), a
   cycle while stopped locates to the song's locator (5), otherwise 2, or 3 when 2 was sent last. */
static void record_click(short button, short object)
{
    if (button == record_alternate)
        st_put_word(st_mouse_buttons_word, 2);
    if (!st_word(st_unitor_word)) {
        start_recording(button, object);
    } else if (modifiers() & shift_keys) {
        send_unitor_command(unitor_shift);
    } else if (buttons() == 2) {
        st_put_word(st_unitor_cycle_word, 1);
        send_unitor_command(1);
    } else if (!decoded(st_run_ptr) && (decoded(st_cycle_flags_ptr) & 1)) {
        st_put_long(st_requested_position_long, song_header_get(locator_setting));
        send_unitor_command(unitor_locate);
    } else {
        send_unitor_command(st_word(st_cycle_sent_word) ? 3 : 2);
    }
}

/* Play. With a Unitor only the Unitor is told to play. A running recording or a pending record state is
   stopped first; then the sequencer runs from the start position (svc_27). */
static void play_click(void)
{
    if (send_unitor_command(1))
        return;
    if (decoded(st_run_ptr) && decoded(st_recording_ptr))
        main_button_command(stop_button);
    if (decoded(st_external_sync_ptr))
        main_button_command(stop_button);
    renew_song_and_refresh_cursor(Kbrate(key_delay, play_repeat), 0, 0);
    update_play_click_state();
    if (song_header_get(play_click_offset))
        set_decoded(st_click_on_ptr, 1);
    select_internal_sync();
    svc_27(get_play_start_position(decoded(st_recording_ptr)));
    update_transport_display_state();
    if (panel_active()) {
        set_decoded(st_transport_mode_ptr, all_outputs);
        clear_track_channel(1);
    }
}

void main_transport_click(short button, short object)
{
    switch (button) {
    case stop_button:
        stop_click(object);
        break;
    case record_ready:
        ready_click(object);
        break;
    case punch_button:
        punch_click(object);
        break;
    case record_button:
    case record_alternate:
        record_click(button, object);
        break;
    case play_button:
        play_click();
        break;
    case pause_button:
        /* svc_0C 0x2e toggles bit 0 of the loader's run flags and returns the new flags. */
        if (!decoded(st_run_ptr) && song_header_get(sync_offset) && !(decoded(st_sync_flags_ptr) & alternate_source))
            select_internal_sync();
        Kbrate(key_delay, play_repeat);
        if ((svc_0C(stop_request) & 1) && !st_word(st_editor_open_word))
            set_decoded(st_step_mode_ptr, 0);
        break;
    default:
        break;
    }
}
