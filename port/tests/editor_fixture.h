/* Script the editor boundary in checks that link no Windows UI.
   The application and note_edit_check use the actual editor instead.

   c17_check and x64_song link editor_fixture.c and pass -Wl,--wrap=NAME for every
   wrapper declared in this header (tests/CMakeLists.txt reads the wrapper names from
   this file, so name new wrappers only in declarations). Calls to NAME then reach the
   fixture's wrapper; __real_NAME still reaches the program's own routine.

   Each stub either records what the program asked for in struct editor_fixture,
   returns a value the test scripted there beforehand, or aborts because the
   tests must never reach it. Several fields are shared by unrelated stubs. */
#ifndef CREATOR_EDITOR_FIXTURE_H
#define CREATOR_EDITOR_FIXTURE_H

#ifdef __cplusplus
extern "C" {
#endif

/* One scripted evnt_multi result: returned event flags, key, shift state and
   the first message word. */
struct page_event {
    short flags, key, modifiers, message;
};

/* Fixture state: a single static instance from editor_fixture_state(). Tests
   set the scripted inputs, call into the program and check the recorded output.
   The *_hash fields fold every argument of a drawing call in order (h = h * 31 + x). */
struct editor_fixture {
    /* evnt_multi returns events[event_next++]; it aborts after event_count. */
    struct page_event events[8];
    /* Input driver intervals begun and ended, and keys forwarded to the loader. */
    short event_count, event_next, interval_starts, interval_ends, forwarded;
    unsigned int clock_reads, clock_returns; /* enter_supervisor and leave_supervisor calls */
    /* Hashes and counts of parameter fields, text and filled rectangles drawn. */
    unsigned int field_hash, text_hash, field_count, text_count, fill_hash;
    /* drop_x: x answered by graf_dragbox for a moved note bar; resize_*: size
       answered by graf_rubberbox; drag_kind: 3 after a rubberbox, 4 after a move. */
    short drop_x, resize_width, resize_height, drag_kind;
    /* Format and position of the last field and text drawn; boxed_left is the left
       edge of the last one drawn while boxed text was on. */
    short last_format, field_left, field_top, text_left, text_top, boxed_left;
    long last_number, last_context;
    char last_text[32]; /* last text drawn, cut to 31 characters */
    /* from/to: values the range dialogs return; result: return value of most
       scripted dialogs and commands; choice: the button an alert returns. */
    short from, to, result, choice;
    /* polls counts Bconstat(2) calls, which return key_ready. While drag_samples
       is positive, each read_mouse moves the ST mouse to drag_x (if not 0), drag_y. */
    short polls, key_ready, drag_samples, drag_x, drag_y;
    int scroll; /* net text rows scrolled, up positive */
    /* baseline of the last blank line or list row drawn; blank lines drawn;
       wind_set slider positions set. */
    short baseline, blanks, sliders;
    short row_inverts, column_inverts; /* event rows inverted; XOR rectangles */
    /* VDI write mode, the last XOR rectangle, and the last box passed to
       objc_draw, graf_rubberbox or graf_dragbox. */
    short write_mode, rectangle[4], clip[4];
    /* screens: Setscreen and update_screen calls; hit/child_hit: objc_find
       results; drop_y: y answered for a dragged divider; last Kbrate values. */
    short screens, hit, child_hit, drop_y, key_delay, key_repeat;
    unsigned int frame_hash; /* draw_frame_and_check_dongle arguments */
    short move_item, layout_item;
    /* Counts of transport requests, Softlink commands, key and mouse dispatches,
       message tests and byte-code runs, and play-position follows. bars is not used. */
    short transport, bars, softlinks, keys, graphics, follows;
    short sync_changes, tempo_updates, menu_updates, signature_changes;
    /* beats/unit/signature_tick: the last signature change inserted;
       tempo_records: svc_39 calls; locate_commands: Unitor locates and Goto. */
    short beats, unit, tempo_records, locate_commands;
    long signature_tick;
    /* Hyper Edit velocity bars drawn and their hash; ruler labels; polyline hash. */
    unsigned int bar_count, bar_hash, labels, line_hash;
    /* last_bar: all six arguments of the last bar. lines/fills: polylines and
       non-XOR fills drawn. drag_button: mouse button held during a scripted drag. */
    short first_bar_bottom, last_bar[6], lines, fills, line_style, drag_button;
    short preview_status, preview_channel, preview_note, preview_velocity; /* last note preview */
    /* offset_item: last objc_offset item, reset to -1 by each field drawn;
       choice_draws: padded choice texts drawn. */
    short cursor_hides, cursor_shows, offset_item, choice_draws;
    long last_tick; /* last tick passed to svc_27 or follow_play_position */
    /* dialog: number of the last dialog run (several stubs store fixed 1..6 or count up). */
    short redraws, rows, alerts, busy, edits, dialog;
    unsigned int saved_cursor, saved_events; /* kept across the object edit phases */
    /* General-purpose recorders: each stub stores its main argument in one of these. */
    short object, mode, setting, operation;
    /* Dialog 15 returns target_pattern and target_channel; initial_channel is
       the channel it was opened with. */
    short target_pattern, target_channel, initial_channel;
    /* range_result: return of the range dialog; drawn: last objc_draw item;
       random_value: what Random returns. */
    short range_result, drawn, random_value;
    unsigned char hidden[41]; /* items 1..40: bit 0 of the last set_objects_hidden flags */
    short thumb, slider, slider_sizes, titles; /* wind_set slider size and position, title sets */
    /* entries: playback open requests acknowledged in objc_offset; signatures:
       editor signature object (item 4) drawn alone. */
    short entries, page_loads, driver_reads, signatures, free_draws;
    /* previous/next_object: tracks passed to finish_recording; undo_checks: undo
       copy dongle checks; locator_draws: locator fields drawn at item 0x43. */
    short previous_object, next_object, undo_checks, object_checks, locator_draws;
    /* divider: top, upper bound, bound height and width of a dragged divider. */
    short divider[4], update_mode, layout_calls;
    short drag_modifiers; /* shift state read_shift_state returns (4 = Control) */
    void *physical_page; /* last pages passed to Setscreen; page also holds dialog data */
    void *page;
    /* input_name is typed into the next input dialog (4..6); previous_name keeps
       the text it replaced, except in the number dialog. */
    char input_name[9], previous_name[9];
};

/* The wrapped routines, each with its original (__real_) and fixture version.
   Only test binaries redirect these drawing, input, dialog, file and device calls. */
void __real_new_song(void);
void __wrap_new_song(void);
void __real_handle_softlink_command(void);
void __wrap_handle_softlink_command(void);
short __real_quit_program(short confirm);
short __wrap_quit_program(short confirm);
void __real_store_song_settings(void);
void __wrap_store_song_settings(void);
short __real_apply_song_settings(void);
short __wrap_apply_song_settings(void);
void __real_update_bar_zoom_label(void);
void __wrap_update_bar_zoom_label(void);
short __real_run_dialog_default(short dialog, short mode, short flags, void *fields, void *data, short count);
short __wrap_run_dialog_default(short dialog, short mode, short flags, void *fields, void *data, short count);
void __real_show_dialog_at(short dialog, short mode, short field, short left, short top);
void __wrap_show_dialog_at(short dialog, short mode, short field, short left, short top);
short __real_save_page_screen(void);
short __wrap_save_page_screen(void);
short __real_run_dialog_at(short dialog, short mode, short flags, void *fields, void *data, short left, short top, short count);
short __wrap_run_dialog_at(short dialog, short mode, short flags, void *fields, void *data, short left, short top, short count);
void __real_draw_vertical_bar(short left, short bottom, short height, short filled_height, short width, short style);
void __wrap_draw_vertical_bar(short left, short bottom, short height, short filled_height, short width, short style);
void __real_update_flag_by_index(short enabled, short index, void *flags);
void __wrap_update_flag_by_index(short enabled, short index, void *flags);
short __real_edit_dialog_layout(short item, short mode);
short __wrap_edit_dialog_layout(short item, short mode);
void __real_fill_object_rectangle(short left, short top, short width, short height);
void __wrap_fill_object_rectangle(short left, short top, short width, short height);
short __real_move_dialog_object(short item);
short __wrap_move_dialog_object(short item);
void __real_object_rectangle(short item, void *tree, void *left, long top, long width, long height);
void __wrap_object_rectangle(short item, void *tree, void *left, long top, long width, long height);
void __real_run_fittime_calculator(void);
void __wrap_run_fittime_calculator(void);
void __real_edit_drum_map(void);
void __wrap_edit_drum_map(void);
void __real_edit_universal_map(void);
void __wrap_edit_universal_map(void);
void *__real_find_text(void *text_data);
void *__wrap_find_text(void *text_data);
void __real_parse_language_text(void);
void __wrap_parse_language_text(void);
short __real_alert_from_text(short button, void *key);
short __wrap_alert_from_text(short button, void *key);
void __real_test_all_messages(void);
void __wrap_test_all_messages(void);
short __real_read_mouse(void);
short __wrap_read_mouse(void);
short __real_read_shift_state(void);
short __wrap_read_shift_state(void);
short __real_hide_mouse(void);
short __wrap_hide_mouse(void);
short __real_restore_mouse_shape(short previous);
short __wrap_restore_mouse_shape(short previous);
short __real_show_busy_mouse(void);
short __wrap_show_busy_mouse(void);
void __real_wait_mouse_press(short delay);
void __wrap_wait_mouse_press(short delay);
short __real_poll_mouse_button_repeat(void);
short __wrap_poll_mouse_button_repeat(void);
void __real_dispatch_remote_button(void);
void __wrap_dispatch_remote_button(void);
void __real_dispatch_page_key(void);
void __wrap_dispatch_page_key(void);
void __real_send_key_message_and_wait(char key, void *message);
void __wrap_send_key_message_and_wait(char key, void *message);
void __real_menu_check_item(short item, void *tree);
void __wrap_menu_check_item(short item, void *tree);
void __real_toggle_byte_menu_option(short item, void *option);
void __wrap_toggle_byte_menu_option(short item, void *option);
short __real_dispatch_menu_shortcut(short menu_index);
short __wrap_dispatch_menu_shortcut(short menu_index);
void __real_open_vdi_workstation(void);
void __wrap_open_vdi_workstation(void);
void __real_set_colors_inverted(void);
void __wrap_set_colors_inverted(void);
void __real_set_colors_normal(void);
void __wrap_set_colors_normal(void);
void __real_set_font_small(void);
void __wrap_set_font_small(void);
short __real_set_font_normal(void);
short __wrap_set_font_normal(void);
void __real_set_font_medium(void);
void __wrap_set_font_medium(void);
void __real_draw_text_on_fill(short handle, short left, short baseline, void *text);
void __wrap_draw_text_on_fill(short handle, short left, short baseline, void *text);
void __real_scroll_text_rows_up(short height, void *left, void *right, long bottom);
void __wrap_scroll_text_rows_up(short height, void *left, void *right, long bottom);
void __real_scroll_text_rows_down(short height, void *left, void *right, long bottom);
void __wrap_scroll_text_rows_down(short height, void *left, void *right, long bottom);
short __real_set_clip_rect(short left, short top, short width, short height);
short __wrap_set_clip_rect(short left, short top, short width, short height);
short __real_redraw_work_area(void);
short __wrap_redraw_work_area(void);
void __real_redraw_open_windows(void);
void __wrap_redraw_open_windows(void);
void __real_run_dialog(short dialog, short mode, short field, void *tree, short left, short top);
void __wrap_run_dialog(short dialog, short mode, short field, void *tree, short left, short top);
void __real_refresh_screen_and_status_field(short status);
void __wrap_refresh_screen_and_status_field(short status);
short __real_cut_insert_time_range(short object, long start, long end, short operation);
short __wrap_cut_insert_time_range(short object, long start, long end, short operation);
short __real_check_edit_allowed(void);
short __wrap_check_edit_allowed(void);
void __real_edit_capture_parameters(void);
void __wrap_edit_capture_parameters(void);
void __real_edit_count_in(void);
void __wrap_edit_count_in(void);
void __real_edit_soft_link_settings(void);
void __wrap_edit_soft_link_settings(void);
void __real_edit_input_handling(void);
void __wrap_edit_input_handling(void);
void __real_unchanged_settings_hook(void);
void __wrap_unchanged_settings_hook(void);
void __real_unused_softlink_hook(void);
void __wrap_unused_softlink_hook(void);
void __real_compare_song_settings_block(void);
void __wrap_compare_song_settings_block(void);
void __real_enter_supervisor(void);
void __wrap_enter_supervisor(void);
void __real_leave_supervisor(void);
void __wrap_leave_supervisor(void);
void __real_set_memory_limits(long block_bytes);
void __wrap_set_memory_limits(long block_bytes);
void __real_run_notator_ftn(void);
void __wrap_run_notator_ftn(void);
void __real_start_par_tab(void);
void __wrap_start_par_tab(void);
void __real_notify_lynex(short closing);
void __wrap_notify_lynex(short closing);
void __real_dummy_callback_rts_1(void);
void __wrap_dummy_callback_rts_1(void);
void __real_dummy_callback_rts_2(void);
void __wrap_dummy_callback_rts_2(void);
short __real_finish_recording(short from, short target, short mode);
short __wrap_finish_recording(short from, short target, short mode);
void __real_insert_signature_change(long tick, short beats, short unit, short mode);
void __wrap_insert_signature_change(long tick, short beats, short unit, short mode);
short __real_configure_softlink_position_display(void);
short __wrap_configure_softlink_position_display(void);
void __real_follow_play_position(long tick);
void __wrap_follow_play_position(long tick);
void __real_refresh_transport_buttons(void);
void __wrap_refresh_transport_buttons(void);
void __real_update_transport_menu_text(void);
void __wrap_update_transport_menu_text(void);
void __real_main_page_mouse_click(void);
void __wrap_main_page_mouse_click(void);
void __real_set_hyper_display(short enabled);
void __wrap_set_hyper_display(short enabled);
void __real_toggle_play_algorithm(void);
void __wrap_toggle_play_algorithm(void);
void __real_goto_position_command(void);
void __wrap_goto_position_command(void);
void __real_format_signature_and_resolution(short signature, short resolution, void *destination);
void __wrap_format_signature_and_resolution(short signature, short resolution, void *destination);
long __real_get_play_start_position(short recording);
long __wrap_get_play_start_position(short recording);
short __real_draw_frame_and_check_dongle(short mode, short action, short left, short top, short width, short height);
short __wrap_draw_frame_and_check_dongle(short mode, short action, short left, short top, short width, short height);
short __real_dongle_song_offset(void);
short __wrap_dongle_song_offset(void);
void __real_check_cartridge_hardware(void);
void __wrap_check_cartridge_hardware(void);
short __real_check_transport_mode_four(void);
short __wrap_check_transport_mode_four(void);
void __real_apply_song_tempo(void);
void __wrap_apply_song_tempo(void);
void __real_send_unitor_position(void);
void __wrap_send_unitor_position(void);
short __real_send_unitor_command(short command);
short __wrap_send_unitor_command(short command);
void __real_edit_midi_thru(void);
void __wrap_edit_midi_thru(void);
void __real_open_midi_control_panel(void);
void __wrap_open_midi_control_panel(void);
long __real_sync_reference_to_position(long reference, short mode);
long __wrap_sync_reference_to_position(long reference, short mode);
void __real_apply_sync_reference_settings(void);
void __wrap_apply_sync_reference_settings(void);
void __real_sync_reference_command(void);
void __wrap_sync_reference_command(void);
void __real_edit_tempo_interpreter(void);
void __wrap_edit_tempo_interpreter(void);
void __real_update_screen(void);
void __wrap_update_screen(void);
void __real_redraw_main_page_callback(void);
void __wrap_redraw_main_page_callback(void);
void __real_key_command(void);
void __wrap_key_command(void);
void __real_main_button_command(short button);
void __wrap_main_button_command(short button);
void __real_interpret_byte_code(void);
void __wrap_interpret_byte_code(void);
short __real_draw_text_fast(short left, short baseline, void *text);
short __wrap_draw_text_fast(short left, short baseline, void *text);
short __real_draw_text_in_box(short left, short baseline, void *text);
short __wrap_draw_text_in_box(short left, short baseline, void *text);
void __real_draw_padded_parameter_text(short left, short top, short width, void *text, short height, short style);
void __wrap_draw_padded_parameter_text(short left, short top, short width, void *text, short height, short style);
short __wrap_draw_parameter_field(long value, short format, short left, short top, long context, short field_index);
short __real_draw_parameter_field(long value, short format, short left, short top, long context, short field_index);
void __real_load_settings_command(void);
void __wrap_load_settings_command(void);
void __real_format_disk_command(void);
void __wrap_format_disk_command(void);
short __real_convert_song_format(short object_argument);
short __wrap_convert_song_format(short object_argument);
void __real_load_arrange_command(short mode);
void __wrap_load_arrange_command(short mode);
void __real_load_arrange(void);
void __wrap_load_arrange(void);
void __real_load_sync_reference(short mode);
void __wrap_load_sync_reference(short mode);
void __real_save_sync_reference(void);
void __wrap_save_sync_reference(void);
void __real_load_pattern_command(void);
void __wrap_load_pattern_command(void);
void __real_save_pattern_command(void);
void __wrap_save_pattern_command(void);
void __real_sequence_file_command(short object);
void __wrap_sequence_file_command(short object);
void __real_load_sequence_command(short object, short mode);
void __wrap_load_sequence_command(short object, short mode);
void __real_save_song_command(void);
void __wrap_save_song_command(void);
void __real_load_song_command(short mode);
void __wrap_load_song_command(short mode);
void __real_load_autoload_song(void);
void __wrap_load_autoload_song(void);
void __real_delete_file_command(void);
void __wrap_delete_file_command(void);
short __real_update_file_menu_texts(short mode, long text);
short __wrap_update_file_menu_texts(short mode, long text);
void __real_begin_input_driver_interval(void);
void __wrap_begin_input_driver_interval(void);
short __real_end_input_driver_interval(void);
short __wrap_end_input_driver_interval(void);
void __real_init_export_names(void);
void __wrap_init_export_names(void);
void __real_post_key_message_to_loader(void *message);
void __wrap_post_key_message_to_loader(void *message);
void __real_forward_key_to_loader(void);
void __wrap_forward_key_to_loader(void);
void __real_call_loader_when_song_allocated(short service, short mode);
void __wrap_call_loader_when_song_allocated(short service, short mode);
short __real_set_drive_and_path(void *name);
short __wrap_set_drive_and_path(void *name);
void __real_load_midi_file(void);
void __wrap_load_midi_file(void);
void __real_load_midi_file_data(long mode);
void __wrap_load_midi_file_data(long mode);
short __real_read_file_bytes(long count, void *data);
short __wrap_read_file_bytes(long count, void *data);
short __real_skip_file_bytes(long count);
short __wrap_skip_file_bytes(long count);
void __real_save_midi_file(void);
void __wrap_save_midi_file(void);
void __real_load_par_tab(void);
void __wrap_load_par_tab(void);
short __real_driver_command(short command);
short __wrap_driver_command(short command);
void __real_save_work_area(void);
void __wrap_save_work_area(void);
short __real_load_second_resource(void *filename);
short __wrap_load_second_resource(void *filename);
void __real_copy_saved_screen_area(void);
void __wrap_copy_saved_screen_area(void);
void __real_write_variable_length(long value);
void __wrap_write_variable_length(long value);
void __real_copy_song_parameter_block(void *destination);
void __wrap_copy_song_parameter_block(void *destination);
void __real_set_objects_hidden(int flags, ...);
void __wrap_set_objects_hidden(int flags, ...);
void __real_draw_object_text_padded(short length, short item, void *text, void *tree);
void __wrap_draw_object_text_padded(short length, short item, void *text, void *tree);
void __real_prepare_record_track(short mode, short object);
void __wrap_prepare_record_track(short mode, short object);
void __real_segment_copy_command(short mode);
void __wrap_segment_copy_command(short mode);
void __real_double_half_command(short object, short twice);
void __wrap_double_half_command(short object, short twice);
short __real_update_signature_object(short action);
short __wrap_update_signature_object(short action);
void __real_tidy_recorded_track(short object);
void __wrap_tidy_recorded_track(short object);
short __real_object_edit_phase(short phase, short filter, short object);
short __wrap_object_edit_phase(short phase, short filter, short object);
short __real_finish_embedded_track_extraction(short object, short mode);
short __wrap_finish_embedded_track_extraction(short object, short mode);
void __real_apply_current_track_parameter(void);
void __wrap_apply_current_track_parameter(void);
short __real_compact_edited_track(void);
short __wrap_compact_edited_track(void);
void __real_encode_note_and_preview(void);
void __wrap_encode_note_and_preview(void);
short __real_refresh_object_and_redraw(void);
short __wrap_refresh_object_and_redraw(void);
void __real_set_object_two_offset(long address);
void __wrap_set_object_two_offset(long address);
void __real_dispatch_remote_note_command(void);
void __wrap_dispatch_remote_note_command(void);
void __real_locate_object_end_after_marker(short object, void *address);
void __wrap_locate_object_end_after_marker(short object, void *address);
long __real_repair_object_header(short object);
long __wrap_repair_object_header(short object);
void __real_edit_disable_transpose(void);
void __wrap_edit_disable_transpose(void);
void __real_renew_object_and_end_song_move(short result, short mode);
void __wrap_renew_object_and_end_song_move(short result, short mode);
void __real_draw_track_meters(short action);
void __wrap_draw_track_meters(short action);
void __real_capture_midi_panel_transform(void);
void __wrap_capture_midi_panel_transform(void);
short __real_update_panel_object_visibility(short action, short item, void *tree);
short __wrap_update_panel_object_visibility(short action, short item, void *tree);
void __real_set_up_object7_tables(void);
void __wrap_set_up_object7_tables(void);
void __real_transport_click_loop(void);
void __wrap_transport_click_loop(void);
void __real_double_resolution_command(void);
void __wrap_double_resolution_command(void);
void __real_upgrade_song_object_six(void);
void __wrap_upgrade_song_object_six(void);
long __real_init_object_seven_defaults(void);
long __wrap_init_object_seven_defaults(void);
void __real_copy_raster_block(short handle, short mode, long points, short high, short low, long destination);
void __wrap_copy_raster_block(short handle, short mode, long points, short high, short low, long destination);
short __real_drag_list_item(short left, short top, short width, void *mouse_x, void *mouse_y, short height);
short __wrap_drag_list_item(short left, short top, short width, void *mouse_x, void *mouse_y, short height);
void __real_refresh_default_event_pointer(void);
void __wrap_refresh_default_event_pointer(void);
void __real_shift_events_by(long delta);
void __wrap_shift_events_by(long delta);
void __real_insert_signature_event_pair(long address, long tick, short beats, short unit, short check_position);
void __wrap_insert_signature_event_pair(long address, long tick, short beats, short unit, short check_position);
short __real_main_event_loop(void);
short __wrap_main_event_loop(void);
void __real_object_list_hide(void *tree, void *items);
void __wrap_object_list_hide(void *tree, void *items);
void __real_object_list_change_state(short state, void *tree, void *items);
void __wrap_object_list_change_state(short state, void *tree, void *items);
short __real_check_event_reserve(void);
short __wrap_check_event_reserve(void);
void __real_locate_song_at_cursor(void);
void __wrap_locate_song_at_cursor(void);
void __real_scrub_from_editor_cursor(void);
void __wrap_scrub_from_editor_cursor(void);
short __real_invert_event_row(void);
short __wrap_invert_event_row(void);
void __real_edit_list_event_value(short step);
void __wrap_edit_list_event_value(short step);
void __real_draw_free_events(void);
void __wrap_draw_free_events(void);
void __real_request_midi_event_preview(short status, short channel, short note, char velocity);
void __wrap_request_midi_event_preview(short status, short channel, short note, char velocity);
void __real_renew_song_and_refresh_cursor(short action, short argument, short mode);
void __wrap_renew_song_and_refresh_cursor(short action, short argument, short mode);
short __real_check_dongle_in_editor(long base, short offset, void *data);
short __wrap_check_dongle_in_editor(long base, short offset, void *data);
void __real_share_event_variables(void);
void __wrap_share_event_variables(void);
short __real_show_arrow_mouse(void);
short __wrap_show_arrow_mouse(void);
void __real_insert_text_event(void);
void __wrap_insert_text_event(void);
void __real_notepad_dialog(void);
void __wrap_notepad_dialog(void);
void __real_offset_sync_extension_events(long delta);
void __wrap_offset_sync_extension_events(long delta);
void __real_retime_sync_reference_events(long tick, long tempo, long time);
void __wrap_retime_sync_reference_events(long tick, long tempo, long time);
long __real_find_tempo_event(long start);
long __wrap_find_tempo_event(long start);
void __real_write_tempo_events(long start, long end, long tempo, long time);
void __wrap_write_tempo_events(long start, long end, long tempo, long time);
void __real_cursor_to_list_start(void);
void __wrap_cursor_to_list_start(void);
/* The one fixture instance shared by all stubs and the test. */
struct editor_fixture *editor_fixture_state(void);

#ifdef __cplusplus
}
#endif
#endif
