/* Playback display and the transport controls on the main page. */
#include "song_panel.h"

/* *_control: transport buttons in the main tree. toggle_*: menu items in the menu tree.
   catchup_*: how far (ticks) the followed event may lag the play position, playing / stopped.
   offset_prompt: offset of the "go to bar" prompt in st_midi_fields_words.
   position_bound: the end marker tick (0xFFFF0). */
enum {
    stop_control = 53, play_control = 59, record_control = 45, sync_control = 47,
    catchup_playing = 768, catchup_stopped = 50, menu_text = 32000,
    toggle_signature = 157, toggle_position = 156, toggle_hyper = 153,
    toggle_matrix = 154, toggle_algorithm = 133, refresh_mode = 0x101,
    offset_prompt = 72, position_bound = 0xffff0
};

/* 0x112E8E configure_softlink_position_display
   Turns on signature changes and, once after opening, offers to switch to global positions when
   the arrangement has a tick offset. Returns 0 when the user switched. */
short configure_softlink_position_display(void)
{
    if (!st_word(st_signature_changes_word)) {
        toggle_menu_check(toggle_signature, atari_mem + st_signature_changes_word);
        update_signature_object(1);
    }
    if (st_word(st_just_opened_word) && !st_word(st_global_position_word) && st_long(st_tick_offset_long)) {
        st_put_word(st_just_opened_word, 0);
        if (alert_from_text(2, atari_mem + st_signature_table_words) == 2) {
            toggle_menu_check(toggle_position, atari_mem + st_global_position_word);
            publish_arrange_tick_offset();
            return 0;
        }
    }
    return 1;
}

/* Moves the list cursor down to the next event while following playback. */
static void follow_event(long tick)
{
    st_put_word(st_screen_flags_word, 0);
    st_put_long(st_follow_long, tick);
    editor_cursor_down();
    st_put_long(st_follow_long, 0);
    st_put_long(st_follow_tick_long, cursor_position_checked());
    long head = (long)be_read32(st_pointer(st_cursor_value()));
    if (head >= 0) {
        st_put_long(st_button_state_long, head & tick_mask);
        if (!st_word(st_editor_open_word)) {
            long next = (long)(((uint32_t)head + record_size) & tick_mask);
            st_put_long(st_tick_offset_long, st_long(st_button_state_long) - (next - first_bar));
            st_run_cursor(st_decode_callback);
            if (arrange_pattern_coupled_while_stopped())
                change_pattern(decoded(st_note_ptr));
        }
    }
    int slack = decoded(st_run_ptr) ? catchup_playing : catchup_stopped;
    long follow = st_long(st_follow_tick_long);
    if ((long)((uint32_t)follow + (uint32_t)slack) < tick &&
        (st_word(st_editor_open_word) || follow != st_long(st_button_state_long)))
        st_put_long(st_follow_position_state_long, 0);
}

/* 0x115B9C follow_play_position
   Keeps the arrange view or the event list on the play position; the list is re-centred when
   playback jumped back or the object changed. */
void follow_play_position(long tick)
{
    if (st_word(st_arrange_view_word)) {
        if (!st_word(st_screen_request_word))
            scroll_view_to_position(tick);
        return;
    }
    long previous = st_long(st_button_state_long);
    long start = st_long(st_object_events_ptr);
    long head = (long)be_read32(st_pointer(st_cursor_value()));
    if ((tick < previous && start < (long)st_cursor_value())
        || (head >= 0 && previous != (head & tick_mask)) || start != st_long(st_follow_position_state_long)) {
        st_put_word(st_screen_flags_word, 0);
        refresh_object_and_redraw();
        st_put_long(st_follow_position_state_long, st_long(st_object_events_ptr));
        st_put_word(st_cursor_row_word, st_word(st_half_rows_word));
        if (!seek_event_after(tick))
            st_set_cursor((uint32_t)st_long(st_object_events_ptr));
        center_list_on_cursor(0);
        st_run_cursor(st_decode_callback);
        st_put_long(st_button_state_long, (long)(be_read32(st_pointer(st_cursor_value())) & tick_mask));
        st_put_long(st_follow_tick_long, cursor_position_checked());
    } else if (st_long(st_follow_tick_long) <= tick) {
        follow_event(tick);
    }
}

static bool changed_button(enum st_cell actual, enum st_cell displayed)
{
    if (decoded(actual) == st_word(displayed))
        return false;
    hide_mouse();
    st_put_word(st_transport_refresh_state_word, 1);
    st_put_word(displayed, decoded(actual));
    return true;
}

static void set_button(short item, short selected)
{
    if (selected)
        main_object_select(item);
    else
        main_object_deselect(item);
}

/* 0x116BFC refresh_transport_buttons */
void refresh_transport_buttons(void)
{
    if (st_word(st_transport_button_state_word)) {
        st_put_word(st_transport_button_state_word, 0);
        edit_song_field(time_item, 0);
    }
    if (changed_button(st_run_ptr, st_displayed_run_flags_word)) {
        if (st_word(st_displayed_run_flags_word)) {
            main_object_deselect(stop_control);
            main_object_select(play_control);
            draw_tempo_value();
        } else {
            main_object_select(stop_control);
            main_object_deselect(play_control);
            if ((decoded(st_external_sync_ptr) || decoded(st_recording_ptr))
                && ((st_word(st_thru_display_word) && song_header_get(sync_offset)) || decoded(st_external_sync_ptr) == 4))
                main_button_command(stop_control);
        }
        update_play_click_state();
    }
    if (changed_button(st_recording_ptr, st_displayed_recording_word))
        set_button(record_control, st_word(st_displayed_recording_word));
    if (changed_button(st_external_sync_ptr, st_displayed_play_mode_word))
        set_button(sync_control, st_word(st_displayed_play_mode_word));
    short refresh = st_word(st_transport_refresh_state_word);
    if (refresh) {
        st_put_word(st_transport_refresh_state_word, 0);
        restore_mouse_shape(refresh);
    }
}

/* 0x11CA66 update_transport_menu_text
   Picks one of nine menu labels (st_key_r1..r9) by display/cycle state (row) and sync mode
   (column: mode 2, mode 1, other); other modes without recording remove the label. */
void update_transport_menu_text(void)
{
    if (st_word(st_midi_panel_word))
        return;
    static const enum st_cell keys[][3] = {
        {st_key_r1_byte, st_key_r2_byte, st_key_r3_byte},
        {st_key_r4_byte, st_key_r5_byte, st_key_r6_byte},
        {st_key_r7_byte, st_key_r8_byte, st_key_r9_byte}
    };
    int row = st_word(st_transport_display_word) ? 0 : song_header_get(cycle_offset) ? 1 : 2;
    short mode = decoded(st_external_sync_ptr);
    int column = mode == 2 ? 0 : mode == 1 ? 1 : 2;
    if (column == 2 && !decoded(st_recording_ptr)) {
        update_file_menu_texts(-1, 0);
        return;
    }
    void *label = find_text(atari_mem + keys[row][column]);
    update_file_menu_texts(menu_text, (long)st_address(label));
}

/* 0x11CB40 main_page_mouse_click */
void main_page_mouse_click(void)
{
    begin_input_driver_interval();
    st_put_word(st_field_input_word, 1);
    if (!st_word(st_editor_open_word))
        transport_click_loop();
    else if (st_word(st_editor_open_word) == 1)
        event_editor_click();
    end_input_driver_interval();
}

/* 0x121BA2 set_hyper_display */
void set_hyper_display(short enabled)
{
    be_write16(mode_rows(), (uint16_t)st_word(st_visible_rows_word));
    if (enabled)
        st_put_word(st_hyper_enabled_word, !st_word(st_hyper_enabled_word));
    toggle_menu_check(toggle_hyper, atari_mem + st_hyper_enabled_word);
    if (st_word(st_hyper_enabled_word)) {
        st_put_word(st_matrix_enabled_word, 0);
        object_clear_crossed(toggle_matrix, st_cell_pointer(st_menu_tree_ptr));
    } else {
        st_put_word(st_list_state_word, 0);
    }
    if (st_word(st_editor_open_word) == 1) {
        set_event_list_rows((short)be_read16(mode_rows()), enabled ? refresh_mode : 1);
    } else {
        st_put_word(st_saved_page_word, 0);
        if (st_word(st_hyper_enabled_word))
            st_put_word(st_hyper_enabled_word, hyper_bit);
        short flags = track_parameter_get(track_display, current_object_number());
        track_parameter_set(track_display, current_object_number(),
                            (short)(st_word(st_hyper_enabled_word) | (flags & (UINT8_MAX ^ hyper_bit))));
    }
}

/* 0x121DAC toggle_play_algorithm */
void toggle_play_algorithm(void)
{
    if (decoded(st_svc12_06_ptr)) {
        set_decoded(st_svc12_06_ptr, 0);
        object_clear_crossed(toggle_algorithm, st_cell_pointer(st_menu_tree_ptr));
    } else {
        set_decoded(st_svc12_06_ptr, -1);
        menu_check_item(toggle_algorithm, st_cell_pointer(st_menu_tree_ptr));
    }
}

/* 0x122C0A goto_position_command
   Asks for a bar number and walks bar by bar (following signature changes) to set the song position. */
void goto_position_command(void)
{
    short bar = ask_number(0, st_word(st_position_left_word), st_word(st_position_top_word),
                           atari_mem + st_midi_fields_words + offset_prompt);
    for (long tick = first_bar; tick < position_bound; ) {
        position_to_bar(tick);
        if ((short)(bar - 1) == (short)(st_word(st_signature_offset_word) + st_word(st_current_bar_word))) {
            set_song_position(tick);
            return;
        }
        long step = st_long(st_bar_ticks_long);
        if (step <= 0)
            return;
        tick += step;
    }
}

/* 0x1234F8 format_signature_and_resolution */
void format_signature_and_resolution(short signature, short resolution, void *destination)
{
    enum { unit_start = 5, beat_end = 8, rate_start = 10, unit_end = 11, normal = 768, doubled = 1536 };
    unsigned char *text = destination;
    short_to_text(tick_interval(st_numerators_word, signature), 4, text + 2);
    text[beat_end] = ' ';
    short_to_text(tick_interval(st_denominators_word, resolution), 4, text + unit_start);
    text[unit_end] = ' ';
    short_to_text(decoded(st_double_rate_ptr) ? doubled : normal, 2, text + rate_start);
}

/* Play starts at pre-roll + left locator in cycle mode, at the arrange position in arrange mode,
   otherwise at first_bar. */
static long start_position(void)
{
    if (song_header_get(cycle_offset)) {
        long left = song_header_get(locator_setting);
        return (long)(be_read32(st_cell_pointer(st_pre_roll_ptr)) + (uint32_t)left);
    }
    if (song_header_get(arrange_setting)) {
        if (st_word(st_editor_open_word) == 1)
            return st_long(st_tick_offset_long) + first_bar;
        if (!check_arrange_event())
            return snap_tick(position(), 0, 0);
    }
    return first_bar;
}

/* 0x124002 get_play_start_position */
long get_play_start_position(short recording)
{
    be_write32(st_cell_pointer(st_loader_30_ptr), (uint32_t)(decoded(st_record_output_ptr) - 1));
    apply_channel_mask();
    long start = start_position();
    if (recording) {
        start -= song_header_get(bar_length_offset);
        if (start < 0)
            start = 0;
    }
    return start;
}
