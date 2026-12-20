/* An undo copy may relocate the active track in the packed song. The
   cursor, visible records and cached release must follow the same delta. */
#include "editor_session.h"

/* check_* feed the dongle check (check_dongle_in_editor, song header word 900). */
enum {
    last_object = 0x64f,
    force_open = -2,
    edit_started = 1,
    edit_unavailable = 2,
    object_moved = 14,              /* notify_editors reason: the edited object moved in memory */
    keep_cursor = 0x40,
    keep_controls = 0x45,
    suppress_notification = 0x80,
    check_setting = 900,
    check_address = 0xa0000,
    check_base = 0x8000,
    check_offset = 0x300,
    mapped_channel = 11,            /* track parameter 11; its bit 7 clear = drum mode */
    drum_bit = 7,
    drum_menu = 0x9e,               /* menu item checked in drum mode */
    tracks_per_column = 16,
    first_data = 0x1d40,            /* offset in the song of the first object's data */
    default_base_setting = 0x3d8,   /* song header long: the default event pointer */
    size_format = 0x41,
    alert_stride = 16
};

/* 0x10E7FC notify_editors */
void notify_editors(short reason)
{
    if (st_word(st_hyper_enabled_word))
        dispatch_list_editor_update(reason);
    if (st_word(st_score_active_word))
        svc_2E(reason);
    if (st_word(st_matrix_enabled_word))
        matrix_editor_click(reason);
}

/* 0x1112C2 store_default_event_base */
void store_default_event_base(void)
{
    song_header_set(default_base_setting, st_long(st_default_base_long));
}

/* 0x111354 refresh_current_object_events */
short refresh_current_object_events(void)
{
    short object = st_word(st_editor_open_word) == 1 ? st_word(st_working_object_word) : arrange_object;
    long first = svc_15(object_header, object);
    if (first == st_long(st_object_events_ptr))
        return 0;
    st_put_long(st_object_events_ptr, first);
    decode_at((uint32_t)first);
    return 1;
}

/* 0x1131D8 update_mapped_drum_mode */
void update_mapped_drum_mode(void)
{
    short mask = track_parameter_get(mapped_channel, st_word(st_working_object_word));
    st_put_word(st_drum_mode_word, !test_channel_mask_bit(drum_bit, mask));
    toggle_menu_check(drum_menu, atari_mem + st_drum_mode_word);
}

/* 0x11E3F8 update_solo_track_slot: solo the play slot of the edited track (in Arrange mode within
   its column), keeping bit 15; then end all notes and let the play routine relocate. */
void update_solo_track_slot(void)
{
    int track = st_word(st_selected_track_word);
    if (st_word(st_editor_open_word))
        track = st_word(st_working_object_word) - first_pattern_object(st_word(st_selected_pattern_word));
    if (song_header_get(arrange_setting))
        track += st_word(st_arrange_column_word) * tracks_per_column;
    int slot = (decoded(st_solo_ptr) & solo_flag) | (track + 1) * object_slot_bytes;
    set_decoded(st_solo_ptr, slot);
    set_decoded(st_end_notes_ptr, solo_flag);
    set_decoded(st_relocate_ptr, relocation_mask);
}

static short make_undo_copy(short object)
{
    short result = check_dongle_in_editor(check_base, check_offset, st_cell_pointer(st_opened_object_ptr));
    st_put_long(st_opened_object_ptr, result);
    return copy_track_for_undo(object);
}

/* After the undo copy the edited object may start elsewhere: move all the editor's pointers by the
   same distance. */
static void relocate_editor(void)
{
    long first = svc_15(object_header, st_word(st_working_object_word));
    st_put_long(st_opened_object_ptr, first);
    long delta = first - st_long(st_object_events_ptr);
    st_put_long(st_editor_end_long, st_long(st_editor_end_long) + delta);
    st_put_long(st_object_events_ptr, first);
    for (int row = 0; row <= st_word(st_visible_rows_word); ++row) {
        uint32_t entry = row_address(row);
        if ((int32_t)entry > 0)
            set_row_address(row, entry + (uint32_t)delta);
    }
    st_put_long(st_cached_release_long, st_long(st_cached_release_long) + delta);
    st_set_cursor(st_cursor_value() + (uint32_t)delta);

    /* During notification Softlink sees the relative displacement. On
       return its saved base also moves and the position mode is restored. */
    unsigned char *link = st_cell_pointer(st_link_offset_ptr);
    unsigned char *mode = st_cell_pointer(st_link_state_ptr) + 2;
    uint32_t saved = be_read32(link);
    uint16_t flags = be_read16(mode);
    be_write32(link, (uint32_t)delta);
    notify_editors(object_moved);
    remember_events_end();
    be_write32(link, saved + (uint32_t)delta);
    be_write16(mode, flags);
    count_events();
}

/* 0x10E838 open_object_in_editor: before the first change, copy the edited track for Undo and enable
   the Undo button. Outside the editor `object` is copied unless its directory entry equals object
   0's. In the editor the working object is copied; force_open skips the copy. */
short open_object_in_editor(short object)
{
    song_header_set(check_setting, check_address);
    st_write_pointer(atari_mem + st_opened_object_ptr, atari_mem + st_shared_value_long);
    if (st_word(st_editor_open_word) != 1) {
        redraw_parameter_column();
        if (object < 0 || object > last_object)
            return 0;
        long start = song_header_get((short)(directory_offset + object * object_slot_bytes));
        return start == song_header_get(directory_offset) ? 1 : make_undo_copy(object);
    }

    set_decoded(st_step_mode_ptr, 1);
    short result = 0;
    if (object != force_open) {
        if (st_word(st_object_state_word))
            return 0;
        if ((int32_t)row_address(st_word(st_cursor_row_word)) < 1 || decoded(st_external_sync_ptr)) {
            st_put_word(st_object_state_word, edit_unavailable);
            return 0;
        }
        result = make_undo_copy(st_word(st_working_object_word));
    }
    st_put_word(st_object_state_word, result == -1 ? edit_unavailable : edit_started);
    if (result != -1) {
        if (!st_word(st_score_active_word) || st_word(st_visible_rows_word) >= single_pane_rows)
            object_change_state_and_draw(0, undo_button, editor_tree());
        else
            object_change_state_bits(0, undo_button, disabled_bit, editor_tree());
    }
    relocate_editor();
    return 0;
}

/* 0x10DFA6 refresh_working_object_in_editor */
void refresh_working_object_in_editor(short object, short mode)
{
    if (st_word(st_editor_open_word) != 1)
        return;
    select_working_object(object);
    if (decoded(st_solo_ptr) & INT16_MAX)
        update_solo_track_slot();
    long start = svc_15(object_header, object);
    st_put_long(st_object_events_ptr, start);
    st_set_cursor((uint32_t)start);
    count_events();
    if (!st_word(st_key_pending_word))
        draw_track_info_line(st_word(st_working_object_word), NULL);
    update_mapped_drum_mode();
    if (mode == keep_cursor)
        mode = 0;
    else
        normalize_editor_cursor();
    st_put_word(st_saved_page_word, 1);
    st_put_word(st_cached_word, 0);
    remember_events_end();
    st_put_word(st_list_dirty_word, 1);
    if (mode == keep_controls)
        return;
    st_put_word(st_object_state_word, mode & 1);
    object_change_state_and_draw((short)!(mode & 1), undo_button, editor_tree());
    if (st_word(st_step_insert_word))
        open_object_in_editor(-1);
    if (mode < suppress_notification)
        notify_editors(editor_ready);
}

static bool confirm_repair(short object, long expected, long found)
{
    st_put_word(st_bad_track_word, object);
    short left = st_word(st_arrange_x_word);
    short top = st_word(st_arrange_y_word);
    draw_parameter_field(expected, size_format, left, top, 0, 0);
    draw_parameter_field(found, size_format, left, (short)(top + alert_stride), 0, 0);
    return form_alert(2, (char *)atari_mem + st_data_problem_text) == 2;
}

/* 0x1136C0 check_track_data: compare the object's event count with its stored size (svc_3A). A bad
   start address points the object's directory entry at object 0's; spare bytes behind the end
   marker are deleted; a list longer than its stored size gets an end marker where the size ends. */
void check_track_data(short object, short prompt)
{
    long first = svc_15(object_header, object);
    st_put_long(st_object_events_ptr, first);
    st_put_word(st_bad_track_word, 0);
    unsigned char *song = st_read_pointer(st_cell_pointer(st_loader_ptr));
    if (first < (long)st_address(song + first_data) || first > (long)be_read32(st_cell_pointer(st_events_end_ptr))) {
        form_alert(1, (char *)atari_mem + st_data_error_text);
        unsigned char *directory = song + directory_offset;
        be_write32(directory + (short)(object * object_slot_bytes), be_read32(directory));
        return;
    }
    count_events();
    if (decoded(st_external_sync_ptr))
        return;
    long expected = svc_3A(object) - object_header - record_size;
    long found = st_long(st_editor_end_long) - first;
    if (found == expected)
        return;
    st_set_cursor((uint32_t)first);
    if (found == expected - record_size)
        prompt = 0;
    if (prompt && !confirm_repair(object, expected, found))
        return;
    if (found < expected) {
        uint32_t after = (uint32_t)(st_long(st_editor_end_long) + record_size);
        svc_20(st_pointer(after), st_pointer(after + (uint32_t)(expected - found)));
        if (prompt)
            form_alert(1, (char *)atari_mem + st_removed_data_text);
    } else {
        be_write32(st_pointer((uint32_t)(first + expected)), INT32_MAX);
        form_alert(1, (char *)atari_mem + st_end_added_text);
    }
}
