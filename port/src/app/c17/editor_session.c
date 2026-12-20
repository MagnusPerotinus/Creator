/* Opening the editor switches the logical and visible ST screens in
   separate steps. The first draw and a return to a saved page differ. */
#include "editor_session.h"

enum {
    import_offset = 10,
    option_button = 25,             /* editor tree object of the play option */
    editor_button = 0x270c,         /* synthetic main button command (remember_note in main_buttons.h) */
    driver_read = 16,               /* driver_command: read (read_driver in midi_import.c) */
    reload_page = -999,             /* load_midi_file_data: reload the driver (reload_driver in midi_import.c) */
    open_request = 0xf0,            /* preview request 0xF0: the editor opens, no note is played */
    row_limit = 13,
    refresh_header = 10,
    mono_toolbar = 30,
    color_toolbar = 15,
    mono_stride = 80,               /* bytes per screen line */
    color_stride = 160,
    page_capacity = 0x2000,
    preserve_parameters = 0xf0      /* track display bits kept when the editor's settings are stored */
};

/* Take the track's display settings (Hyper Edit on, list definition) from its object header. */
static void configure_track(short object)
{
    short previous = st_word(st_hyper_enabled_word);
    st_put_long(st_cursor_tick_long, 0);
    st_put_word(st_step_count_word, 0);
    st_put_word(st_step_pending_word, 1);
    st_put_long(st_step_length_long, st_long(st_matrix_grid_long));
    int display = track_parameter_get(track_display, object);
    st_put_word(st_hyper_enabled_word, display & hyper_bit);
    if ((display & definition_mask) != st_word(st_definition_index_word)) {
        st_put_word(st_header_redraw_word, 1);
        st_put_word(st_definition_index_word, display & definition_mask);
    }
    if (previous != st_word(st_hyper_enabled_word)) {
        set_hyper_display(1);
        st_put_word(st_header_redraw_word, refresh_header);
        if (!st_word(st_score_active_word) && !st_word(st_hyper_enabled_word))
            st_put_word(st_saved_page_word, 0);
    }
    st_put_word(st_list_state_word, 0);
}

/* First opening: draw the editor page from scratch. Later: copy back the saved editor screen. */
static void restore_page(short object)
{
    bool reuse = st_word(st_saved_page_word) != 0;
    if (!reuse) {
        short rows = (short)be_read16(mode_rows());
        if (rows < 0)
            rows = 0;
        if (st_word(st_hyper_enabled_word) && rows > row_limit)
            rows = row_limit;
        st_put_word(st_entry_rows_word, rows);
    }
    prepare_event_editor_view(object);
    void *page = st_cell_pointer(st_page_screen_ptr);
    void *saved = st_cell_pointer(st_saved_screen_ptr);
    if (!reuse) {
        copy_screen_memory(page, saved);
        redraw_event_list_area(st_word(st_work_x_word), st_word(st_work_y_word),
                               st_word(st_work_width_word), st_word(st_work_height_word));
        update_list_slider(force_slider);
        load_midi_file_data(reload_page);
        return;
    }
    copy_screen_longwords(st_word(st_page_words_word), page, saved);
    update_list_slider(force_slider);
    redraw_editor();
    draw_signature_object(signature_item, editor_tree());
    short step = driver_command(driver_read);
    atari_mem[st_step_table_byte + (short)(st_word(st_step_index_word) * 2)] = (unsigned char)step;
}

/* 0x10DF9C enter_arrange_editor */
void enter_arrange_editor(void)
{
    enter_editor(arrange_object);
}

/* 0x10E0D0 enter_editor: switch from the main page to the event editor for `object`: swap the list
   state, show the editor's screen buffer and set the editor up for the track. */
void enter_editor(short object)
{
    st_put_word(st_saved_view_word, st_word(st_arrange_view_word));
    st_put_word(st_arrange_view_word, 0);
    st_put_word(st_visible_rows_word, arrange_rows);
    if (decoded(st_run_ptr))
        set_decoded(st_step_mode_ptr, 0);
    st_put_long(st_tick_offset_long, current_arrange_tick_offset());
    redraw_parameter_column();
    st_run_cursor(st_decode_callback);
    if (decoded(st_note_ptr) != st_word(st_selected_pattern_word))
        st_put_long(st_tick_offset_long, 0);
    publish_arrange_tick_offset();
    remember_or_find_event(1, 0);
    swap_arrange_and_editor_layout();
    hide_mouse();
    select_working_object(object);
    update_mapped_drum_mode();

    void *screen = st_cell_pointer(st_saved_screen_ptr);
    Setscreen(screen, st_pointer(UINT32_MAX), -1);
    st_write_pointer(atari_mem + st_screen_ptr, screen);
    Setscreen(st_pointer(UINT32_MAX), screen, -1);
    st_put_word(st_editor_open_word, 1);
    st_put_word(st_just_opened_word, 1);
    if (st_word(st_key_mode_word)) {
        song_header_set(key_setting, st_word(st_key_mode_word));
        apply_song_transport_settings();
    }
    configure_track(object);
    restore_page(object);
    st_put_word(st_object_state_word, 0);
    if (st_word(st_visible_rows_word) < single_pane_rows && !st_word(st_hyper_enabled_word))
        object_change_state_bits(1, undo_button, disabled_bit, editor_tree());
    else
        object_change_state_and_draw(1, undo_button, editor_tree());
    show_editor_option(decoded(st_option_ptr), option_button, -1);
    st_put_word(st_saved_page_word, 1);
    st_put_word(st_cached_word, 0);
    remember_events_end();
    set_decoded(st_step_mode_ptr, !decoded(st_run_ptr));
    if (st_word(st_step_insert_word))
        open_object_in_editor(-1);
    main_button_command(editor_button);
    st_put_long(st_previous_length_long, st_long(st_step_length_long));
    restore_mouse_shape(0);
}

/* Put the cursor where the track was left (or at the play position while playing), on a main event. */
static void resume_cursor(short object)
{
    uint32_t first = (uint32_t)st_long(st_object_events_ptr);
    st_set_cursor(first);
    st_put_word(st_visible_rows_word, st_word(st_entry_rows_word));
    st_put_word(st_cursor_row_word, 0);
    if (!decoded(st_step_mode_ptr) && decoded(st_run_ptr)) {
        st_put_long(st_resume_tick_long, song_position() - st_long(st_tick_offset_long));
        st_put_word(st_resume_object_word, object);
    }
    if (st_long(st_resume_tick_long) < 0)
        st_put_long(st_resume_tick_long, 0);
    if (object == st_word(st_resume_object_word) && st_long(st_resume_tick_long) < tick_mask - 1) {
        seek_event_position(st_long(st_resume_tick_long), st_pointer(first));
        if (st_cursor_value() != first)
            st_put_word(st_cursor_row_word, st_word(st_visible_rows_word) / 2);
    }
    normalize_editor_cursor();
    while ((int32_t)st_cursor_value() > (int32_t)first && decoded(st_flags_ptr))
        previous_filtered_event();
    set_decoded(st_flags_ptr, 0);
    st_run_cursor(st_encode_callback);
}

/* 0x10E384 prepare_event_editor_view */
void prepare_event_editor_view(short object)
{
    check_track_data(object, 1);
    resume_cursor(object);
    set_decoded(st_preview_request_ptr, open_request);
    list_coordinates(editor_tree(), list_item);
    st_put_word(st_arrange_x_word, st_word(st_arrange_x_word) - 1);
    st_put_word(st_arrange_y_word, st_word(st_arrange_y_word) + st_word(st_baseline_word));
    compute_editor_layout();
    /* The playback worker clears the open request without playing a note.
       Yield while the editor waits for its acknowledgement. */
    while (decoded(st_preview_request_ptr))
        st_count_down(1);
    notify_editors(editor_ready);

    bool mono = st_word(st_resolution_word) == high_resolution;
    int rows = st_word(st_arrange_y_word) - (mono ? mono_toolbar : color_toolbar);
    short bytes = (short)(rows * (mono ? mono_stride : color_stride));
    int count = bytes / 4;
    st_put_word(st_page_words_word, count < 0 || count > page_capacity ? page_capacity : count);
}

static void save_track_display(short object)
{
    be_write16(mode_rows(), (uint16_t)st_word(st_visible_rows_word));
    if (st_word(st_hyper_enabled_word))
        st_put_word(st_hyper_enabled_word, hyper_bit);
    int display = track_parameter_get(track_display, object) & preserve_parameters;
    display |= st_word(st_definition_index_word) | st_word(st_hyper_enabled_word);
    track_parameter_set(track_display, object, (short)display);
    st_put_word(st_resume_object_word, object);
    st_put_long(st_resume_tick_long, position());
}

/* 0x111108 leave_editor: store the track's display settings, compact it, show the main page's screen
   again and swap the Arrange list state back. */
void leave_editor(void)
{
    if (st_word(st_key_pending_word))
        return;
    short object = st_word(st_working_object_word);
    save_track_display(object);
    draw_note_bar_area(0);
    show_busy_mouse();
    if (!decoded(st_external_sync_ptr))
        compact_and_count(object);
    st_put_long(st_exit_object_long, svc_15(0, undo_object));
    char offset = (char)atari_mem[st_import_value_byte];
    subtract_list_value_offset(offset, st_pointer((uint32_t)svc_14(directory_offset) + import_offset));
    st_put_word(st_editor_open_word, 0);
    hide_mouse();
    show_arrow_mouse();

    void *page = st_cell_pointer(st_page_screen_ptr);
    Setscreen(page, page, -1);
    st_write_pointer(atari_mem + st_screen_ptr, page);
    copy_screen_longwords(st_word(st_page_words_word), st_cell_pointer(st_saved_screen_ptr), page);
    swap_arrange_and_editor_layout();
    st_put_word(st_arrange_view_word, st_word(st_saved_view_word));
    if (st_word(st_saved_view_word))
        st_put_word(st_visible_rows_word, 0);
    st_put_long(st_object_events_ptr, svc_15(object_header, arrange_object));
    if (remember_or_find_event(0, arrange_object))
        redraw_editor_and_clear_request();
    exit_editor_checks();
    st_put_word(st_box_visible_word, 0);
    restore_mouse_shape(graf_mouse(0, NULL));
}
