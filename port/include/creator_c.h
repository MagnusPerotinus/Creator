/* Creator routines with a C17 implementation. The generated prototypes in
   functions.h must agree with this interface in every C++ translation unit. */
#ifndef CREATOR_C_H
#define CREATOR_C_H

#include <limits.h>

#if CHAR_BIT != 8 || SHRT_MAX != 32767 || INT_MAX != 2147483647 || LONG_MAX != 2147483647L
#error "Creator requires 8-bit bytes, 16-bit shorts and 32-bit ints and longs"
#endif

/* Each argument is a four-byte ST address. The C entry point does
   not inspect the host's argument or environment vectors. */
#ifdef __cplusplus
template <typename T> struct be;
typedef be<char *> creator_argument;
extern "C" {
#else
typedef void creator_argument;
#endif

/* Pure C library */
char *pc_strcpy(char *destination, const char *source);
char *pc_strcat(char *destination, const char *source);
short pc_atoi(const char *text);
short pc_isdigit(short character);
short pc_islower(short character);
short pc_isupper(short character);
short pc_char_translate(short character);
short pc_abs(short value);
long pc_lmul(long first, long second);
long pc_ldiv(long dividend, long divisor);
long pc_lmod(long dividend, long divisor);
unsigned long pc_ulmul(unsigned long first, unsigned long second);
unsigned long pc_uldiv(unsigned long dividend, unsigned long divisor);
void pc_free_all_blocks(void);
long pc_fpu_init(void);
void pc_fpu_probe(void);

/* Groove sources, grid scoring and track edits */
void set_up_quantize_grid(short grid);
void advance_quantize_grid(long tick);
void advance_groove_reference(long tick);
void *quantize_notes_to_grid(short mode, long limit_tick, short grid, void *event);
void *quantize_range(short apply, long limit, short grid, void *event, long first_tick, short capture);
void apply_groove_to_track(short object, short grid, short capture, short strength,
                           short range, long start, long end, short velocity_mix);
void apply_track_quantize(short object_and_range_flag, short quantize_setting, long start_tick, long end_tick);
void set_track_quantize(short object, short previous, short setting);
void *groove_table_address(short slot);
void init_quantize_tables(void);
void redraw_groove_grid_page(long slot, short step, void *descriptor, void *field, long value);
void edit_groove_parameters(void);

/* Copy, merge, undo and loop commands */
short copy_track_command(short source, short destination);
short copy_track_for_undo(short object);
void segment_copy(short source, short destination, long start, long end, long target, short copies, short replace);
void for_events_in_range(long start, long end);
short merge_tracks(short source, short destination, short options);
void merge_tracks_command(short confirm);
short set_track_name_tag(short object, void *tag);
void refresh_record_header(void);
void renew_song_and_wait_for_header(short action, short argument);
void save_restore_filter_flags(short save, short value);
short set_loop_length(short length);
void apply_loop_length_to_object(short object_index, short length);
void reapply_track_loop_length(short object);
void recompute_track_loop_parameter(short object);
void transpose_track_selection(short use_range, long first_tick, long last_tick, void *event, short transpose_amount);
void process_track_data(short object, void *settings);
void normalize_track(short object, short other);

/* Channel splits, embedded tracks and line extraction */
short current_track_number(void);
short current_pattern_number(void);
short first_object_in_track_bank(short pattern_index);
short test_channel_mask_bit(short channel_index, short mask);
short channel_mask_get(short channel);
void channel_mask_set(short channel, short enabled);
long clear_track_channel(short object);
void delete_events_of_channel(short object, short channel_or_status, short compact);
void split_channel_to_track(short source, short destination, short channel);
void split_channel_command(void);
void split_channels_to_tracks_command(void);
short keep_recording(short destination);
short seek_event_by_status_and_note(short event_status, short note_number);
short extract_embedded_track(short source, short destination);
short next_free_object(short first);
long count_events(void);
long compact_and_count(short object);
void compact_object_marked(short object);
short extract_lines(short source, short mode, short output_channel);
void extract_lines_command(short source);

/* Editor input, controls and screen layout */
short mouse_button_held(short shape);
void wait_mouse_release(void);
short drag_editor_button(short item_index, void *object_tree);
short mouse_value_step(void);
short mouse_row_from_baseline(short baseline);
short arrange_row_at_mouse(void);
short mouse_in_matrix_area(void);
short mouse_in_list_area(void);
short list_row_at_mouse(void);
short list_column_at_mouse(short row);
void event_editor_click(void);
void handle_editor_row_action(short item, short step);
short handle_editor_filter_click(short item_index);
void set_editor_filter_button(short filter_index, short new_state);
void toggle_editor_option(short button_index, short menu_index, void *option_word);
void show_editor_option(short enabled, short button_index, short menu_index);
void object_change_state_and_draw(short enabled, short item, void *tree);
void object_change_state_bits(short enabled, short item_index, short mask, void *object_tree);
void compute_editor_row_bounds(void);
void set_event_list_rows(short rows, short options);
void compute_editor_layout(void);
long screen_address_of(short left, short top);
void locate_list_definition_and_rows(void);
void compute_list_layout(void);

/* Editor entry, track changes, redraws and return to Arrange. */
void enter_arrange_editor(void);
void enter_editor(short object);
void prepare_event_editor_view(short object);
void leave_editor(void);
void notify_editors(short reason);
void store_default_event_base(void);
short refresh_current_object_events(void);
void update_mapped_drum_mode(void);
void update_solo_track_slot(void);
short open_object_in_editor(short object);
void refresh_working_object_in_editor(short object, short mode);
void check_track_data(short object, short prompt);
void swap_arrange_and_editor_layout(void);
short remember_or_find_event(short remember, short object);
long current_arrange_tick_offset(void);
void publish_arrange_tick_offset(void);
void position_editor_list(void);
void set_window_slider(short position_value, short size, short force);
void update_list_slider(short force);
short save_page_below_menu(void);
void redraw_editor_and_clear_request(void);
void redraw_editor_if_open(void);
void redraw_editor_in_play_mode(void);
void redraw_event_list_area(short left, short top, short width, short height);
void select_object_for_edit(short object);
void save_field_and_enter_editor(void);
void restore_field_after_editor(void);
void open_event_editor(short object);
void reopen_editor_if_requested(void);
void exit_editor_checks(void);
void object_set_disabled(short item, void *tree);
void object_clear_disabled(short item, void *tree);
void object_list_set_disabled(void *tree, void *items);
void object_list_clear_disabled(void *tree, void *items);

/* Event rows, value labels and horizontal note bars. */
void enable_boxed_text(void);
void disable_boxed_text(void);
void draw_value_name_text(short left, short baseline);
void draw_manufacturer_table_entry(short index, short left, short baseline, void *table);
void draw_manufacturer_name(short maker, short left, short baseline);
void draw_controller_name(short control, short value, short left, short baseline);
short draw_event_value_name(short left, short baseline);
short draw_pseudo_event_value(short left, short baseline);
short draw_cursor_event_value(short selected);
void cursor_position_to_bar(void);
void draw_pattern_name(short boxed, short pattern, short left, short baseline);
void draw_event_column_divider(short left, short baseline);
short draw_event_line(short origin, short baseline);
void draw_empty_editor_row(short left, short baseline);
short draw_editor_row_with_background(short left, short baseline);
void toggle_graphic_display(void);
void draw_graphic_parameter(long tick, long duration, short left, short baseline);
void refresh_event_graphic(void);
void drag_note_bar(void);
short decode_text_codes(short length, void *buffer);
short read_event_text(void);

/* Matrix pitch columns, note bars and event ruler. */
short note_bar_column_at_mouse(void);
void snap_matrix_cursor_position(void);
short matrix_note_at_mouse(void);
short editor_display_mode_index(void);
void toggle_menu_check(short item, void *option);
void toggle_matrix_display(void);
void draw_note_bar_area(short action);
void matrix_editor_click(short action);
void draw_beat_lines(short left, void *points);
void draw_event_graphic_background(short left, short baseline);
void draw_matrix_ruler(void);
short draw_note_bar_view(long events, long tick, short first, short columns, short scale, short left, short top,
                         short reserved, short bottom, short show_bars);
void draw_matrix_note_bar(short first_scanline, short left, short top, short columns, short height,
                          short lines, short groups, short grid, short accent, short background);
void save_matrix_ruler_pixels(short left, short top);
void tile_saved_graphic_background(short left, short top);
void compute_matrix_time_range(long tick);
short ensure_matrix_position_visible(long tick_position);
void update_matrix_cursor_line(short action, short high, short low, short delta);
void redraw_matrix_note_column(short column);
void redraw_matrix_note_view(void);
void scroll_matrix_note_view(short direction);
void update_matrix_editor(long tick);

/* Hyper Edit definitions, rendering and input. */
void init_list_definitions(void);
short read_mouse_scaled(short horizontal, short vertical);
void draw_list_column_lines(void);
void draw_list_row_settings(short bottom, void *row);
void draw_list_ruler(void);
short draw_vertical_grid_lines(short left, short right, short bottom, short grid_x, short spacing,
                               short height, short style);
short draw_list_row_bar(short bottom, short paint, short beat_x, void *row, short grid_x, short spacing);
void draw_list_row_events(short bottom, void *event, void *row);
void *list_row_definition(short index);
void redraw_list_row_events(short row_index);
void redraw_list_row(short bottom, void *row);
void draw_list_scrollbar(void);
void draw_vertical_scrollbar(short left, short bottom, short width, short height, short thumb_offset, short thumb_height);
void draw_list_settings(void);
void clear_list_area(void *points);
void draw_list_header_titles(void);
void draw_list_header_text(void);
short redraw_list_editor(void);
short scroll_list_to_position(long tick);
void toggle_list_marker(short action);
void redraw_list_after_scroll(void);
void drag_list_scrollbar(void);
void list_ruler_click(short column);
void preview_list_event_if_enabled(void *event_data);
void list_grid_click(short column, short row_index, short bottom, void *row);
void redraw_list_after_width_change(void);
void toggle_list_width(void);
void drag_list_column_divider(void);
void notify_active_score_task(void);
long edit_list_setting(short step, short left, short top, void *field, void *data, short allow_drag);
void open_list_definition_dialog(void *row, short mouse_step);
void list_row_header_click(short bottom, void *row);
void list_editor_click(short column, short row_index, short mouse_step);
void list_page_scroll(short scan);
void dispatch_list_editor_update(short action);
void enforce_linked_row_exclusion(void *row, short mouse_step);
void edit_list_definition(void *row, short mouse_step);

void *rebase_list_row_after_layout(void *row);
void compute_list_end_position(void);
void select_editor_screen(short active);
short preview_and_invert_event_column(void);
short invert_event_column(void);
void draw_cursor_event_line(void);
void select_event_column(short new_column);
void update_preview_request(void);
long typed_number_digit(short digit);
void handle_editor_key_and_remember_end(void);
void event_editor_key_command(void);
short cursor_at_end(void);
long cursor_position_checked(void);
long step_input_grid_ticks(long length);
void step_input_poll(void);

/* Inserting, removing and changing events */
void set_cursor_event_value(short status, short note, short velocity);
void change_note_and_matching_off(short note);
short insert_step_note(long tick, short status, short note, short velocity);
short insert_event_from_editor_button(short item_index);
void delete_default_track_events(void);
void remove_cursor_event(short compact);
void event_type_defaults(short save);
void insert_event_after(short status);
short insert_event(short status, short options);
void insert_default_track_events(void);
void write_object_end_marker(long base);
short delete_event_block(long block_start, short event_count);
long save_track_for_undo(void);
short insert_event_at_song_position(short status, short note, short value);
void set_list_event_value(short value, void *event);
void subtract_list_value_offset(char offset, void *address);
void mark_list_event_and_note_off_deleted(void *event);
void *insert_list_grid_event(short status, short note, long tick, void *first, long duration);
short list_row_half_grid(void *row);
void set_status_default_value(short status, short value);
short status_default_value(short status);
void offset_list_row_values(short offset, void *row);
void drag_list_row(short top, void *row);
short clear_linked_list_rows_at_tick(short top, long tick, short radius, void *row);
short clear_list_row_near_tick(short top, long tick, short radius, void *row);
void clear_list_row_events(void *row);
short rewrite_list_event_status(short status, short channel, short note, void *event, short copy);
void remap_list_row_events(short copy, void *old_row, void *new_row);
void remap_all_list_rows(void *old_rows, void *new_rows);
void shift_list_row_events(long delta, void *row);
void edit_event_field(short step);
void edit_event_position(short step, long tick);
void update_default_event_preview(void);

/* Event navigation and editor rows */
void seek_matching_decoded_event(short object);
short seek_event_after(long tick);
short seek_channel_event(short channel);
short check_panic_key(void);
void normalize_editor_cursor(void);
short back_up_editor_event_cursor(void);
short cursor_to_event_head(void);
short cursor_back_one(void);
short is_continuation_event(void);
long advance_to_last_extension(void);
void *backtrack_to_list_position(long tick, void *event);
void *find_event_at_or_after(long target_tick, void *first_event);
void *find_event_at_position(long tick, void *first);
void *next_event_for_list_row(long limit, void *event, void *row);
long event_field_as_long(long field);
short find_list_row_for_event(short first, short limit, void *event);
void *nearest_event_in_list_row(long limit, long target_tick, void *event, void *row);
short next_listed_event(void);
void assign_event_to_list_row(short row);
short snap_position_to_grid(long address, short nearest, short mode, long offset);
void set_list_start_position(long tick);
void update_event_list_bounds(void);
void arrange_cursor_step(short direction);
void notify_editor_cursor_move(void);
void editor_cursor_down(void);
void editor_cursor_up(void);
void drag_editor_cursor(void);
void arrange_cursor_forward(void);
void arrange_cursor_backward(void);
void refresh_editor_cursor_selection(void);
void editor_cursor_up_callback(void);
void editor_cursor_down_callback(void);
void page_editor_cursor(short direction);
short goto_event_position(long address, short action);
short select_event_row(short column, short row);
short scroll_event_list(short direction);
void invert_editor_selection(void);
void center_list_on_cursor(short action);
short scroll_to_cursor_event(void);
short arrange_position_to_y(long tick_position);
void refresh_editor_list_slider(void);
void adjust_editor_event_counts(long count_change);
void draw_list_rows_below(void);
short draw_editor_view(short action);
short redraw_editor(void);

/* Grid, groove and note-length commands */
void quantize_events(short object, short mode, short ticks, short operation);
void quantize_segment(long cost, long start, long end, void *event, short previous);
void *find_quantize_path(long start, long end, void *event, void *path);
void quantize_in_slots(short object, short display, short slot);
short apply_slot_quantize_settings(void);
void edit_slot_quantize(short object);
void set_quantize_command(void);
void delete_short_notes(void);
void delete_short_notes_in_track(short object, short merge_channels, long minimum);
void delete_double_notes_command(void);
short seek_event_position(long tick, void *event);
void delete_double_events(short object);
void fix_quantize_track(short object);
void humanize_length_command(short operation, short menu_item);
void edit_note_length(short field_id, long length_ticks);
short edit_note_length_dialog(void *title);
void correct_note_lengths(short object_index, short mode);
void apply_list_track_quantize(short quantize_setting, void *row);
void quantize_selected_event(short use_header);
void init_slot_quantize_layout(void);
void scroll_quantize_list_to_tick(void *event);
void redraw_quantize_list_row(void);
void update_playback_quantize(void);
void quantize_current_track(short use_groove);
void select_quantize_mode(short mode, short menu_index);
void refresh_matching_note_off(long address);
void compute_note_graphic_length(void);
void snap_early_events_to_bar_one(short object);
void duplicate_cursor_event(void);

/* Transform commands, selection and time signatures */
long edit_output_filter(void);
void position_to_bar(long tick);
void open_delete_keep_transform(short object);
void scan_matching_event_column(short modifiers);
void transform_from_cursor(short all_matches);
void transform_events_in_tick_range(short event_status, short channel, short note, long first_tick, long last_tick);
void transform_matching_cursor_events(short exclude_note);
short find_signature_event_at_tick(long target_tick);
void signature_at_position(long tick);
void for_each_track_in_range(short reference, void *settings, short mode);
short initialize_transform_dialog(short item_index);
void refresh_transform_dialog(long value, short field, void *descriptor, void *data, long context);
void update_field_pair_visibility(short field_index, short first_item);
void show_objects_when_field_is_one(short field_index, short first_item);
void update_transform_field_visibility(void);
void transform_track(short object, void *settings, short mode);
void run_transform_dialog(short object, short delete_mode);
void transform_events(short object_index, short edit_mode, void *settings);
void init_transform_from_event(short transform_mode, void *settings);
short previous_filtered_event(void);
long read_hundredths_extension(void);

/* Linked tracks and pattern copies */
short new_track(short object);
short new_ghost_track(short object, short create);
void prepare_track_header_copy(void);
short current_object_number(void);
short first_pattern_object(short pattern_index);
void swap_pattern_entries(short first, short second);
void *pattern_name_address(short pattern_index);
void apply_parameter_to_tracks(short scope, short previous, short value, short field, short first, short count);
void copy_track_to_command(short action, short argument);

/* Application text fields and byte strings */
void short_to_text(short value, short sign_column, void *text);
void number_to_text(short value, short sign_column, short radix, void *text);
void remap_digit_glyphs(short max_length, void *text);
short pad_text_to_width(short width, char padding, char stop, void *text);
short compare_text(short count, char *text, char *other);
short compare_text_loop(short count, char *text, char *other);
void append_text(void *destination, void *source);
short text_length_word(void *text);
short message_length_to_f7(void *message);
void copy_bytes(short count, void *destination, void *source);
void copy_bytes_forward(short count, void *destination, void *source);
long copy_counted_bytes_entry(short count, void *source, void *destination);
long copy_counted_bytes(short count, void *source, void *destination);

/* Input, masks and time calculations */
short apply_mouse_dead_zone(short radius, short delta);
short ensure_positive_list_setting(void *setting);
long clear_bit_range(long value, short first, short last);
long invert_bit_range(long value, short first, short last);
long divide_four_decimals(long dividend, long divisor, long unused);
long scale_fraction(long amount, long numerator, long denominator);
unsigned position_table_entry(unsigned frame_count);
short min_short(short first, short second);
short max_short(short first, short second);

/* Text, settings and scaling */
short toggle_boolean_word(short previous);
void make_dos_file_name(void *name, void *extension);
short set_file_extension(void *name, void *extension);
short pad_and_terminate_text(short width, char padding, void *text);
long scale_by_ten_thousandths(long amount, long factor);

/* Note editing. The cursor and decoded values belong to the loader. */
void scale_velocity(short amount);
void end_note_before(long limit);
void delete_note_and_off(void);
void mark_event_and_paired_off_deleted(void);
void write_marked_event_pair(long address);
void shift_note_by_offset(void);
long move_event_keep_length(long target);
void move_event_with_note_off(long target);
long cursor_note_length(void);
short transpose_notes_range(short apply, long first, long limit, void *events, short semitones);
void quantize_note_and_matching_off(long target, void *event);
void smooth_quantize_offset(short delta);
void set_note_channel(short channel);

/* Cursor movement, note length and timing grids */
short next_event(void);
short seek_first_event_and_test_empty(short object_index);
void append_event_extensions(void);
void set_note_length(void);
void quantize_cursor_note_length(long grid_ticks, long rounding_offset);
long quantize_cursor_position(long grid_ticks, long rounding_offset, short shift_first);
void quantize_cursor_to_header_grid(void);
void quantize_cursor_to_single_tick(void);
void unquantize_note(void *event);
void shift_all_notes(void *event);
void *quantize_notes_to_grid_values(short apply, long limit, short grid, void *event,
                                    long first_tick, short capture);
void compute_bar_length(void);

/* Song and object headers, track processing */
long song_header_get(short offset);
short song_header_set(short offset, long value);
short object_has_data(short object_index);
long object_field_address(short offset, short track_index, short pattern_index);
short object_header_get(short offset, short track_index, short pattern_index);
void object_header_set(short offset, short track_index, short pattern_index, short value);
short track_parameter_get(short offset, short object_index);
void track_parameter_set(short offset, short object_index, short value);
void set_object_byte(short offset, short object_index, char value);
void init_object_header_bytes(short object_index);
void clear_temporary_track_parameters(void);
long object_first_position(short object_index);
short copy_object_header(short source, short destination);
void read_track_parameters(short object_index, void *settings);
void apply_track_parameters_to_event(void *settings);

typedef void arrange_row_hook(short left, short top, short width, void *entry,
                              short bottom, short offset, short tail);

/* arrange_view.c */
void init_arrange_area(void);
void change_arrange_zoom(short direction);
void redraw_arrange_rect(short left, short top, short width, short height);
short redraw_arrange_window(void);
void redraw_arrange_column(short column);
void redraw_arrange_view(void);
void redraw_arrange_row(void *entry);
void for_each_arrange_row(short repaint, arrange_row_hook *row_callback);
short arrange_row_callback(void *entry);

/* arrange_draw.c */
void draw_arrange_bar_ruler(void);
void draw_arrange_row(short left, short top, short width, void *entry, short bottom, short offset, short tail);
void draw_arrange_entry_label(short left, short baseline, short show_number, void *entry);

/* arrange_mouse.c */
void arrange_row_hit_test(short left, short top, short width, void *entry, short bottom, short offset, short tail);
short arrange_column_at_mouse(void);
long arrange_tick_at_mouse(void);
void arrange_view_click(void);
void arrange_ruler_click(void);

/* arrange_drag.c */
void auto_scroll_arrange_drag(void);
void drag_arrange_entry(void);
void resize_arrange_entry(long original_tick);
void update_arrange_drag_frame(short action);
void xor_arrange_drag_frame(short left, short top, short width, short height);

/* arrange_follow.c */
void scroll_arrange_view(short action, long tick);
void follow_arrange_column_position(void);
void navigate_arrange_entries(short forward);
void simulate_arrange_view_click(short step);
void scroll_view_to_position(long tick);

/* screen_frames.c */
void draw_field_frame_xor(short left, short top, short width, short height);
void draw_field_frame(short left, short top, short width, short height);
void draw_frame_points(short left, short baseline, short width, void *points, short height);
void fill_rectangle(short left, short top, short width, short height);
void clear_rectangle(short left, short top, short width, short height);
void fill_frame_pattern(short left, short top, short width, short height);

/* song_fields.c */
short find_parameter_index(short item);
void main_page_field_click(short item, short step);
void edit_field_by_index(short field, short step);
void edit_song_field(short field, short step);

/* song_transport.c */
void apply_song_transport_settings(void);
void set_tempo_value(long value);
short set_tempo_from_header(void);
void set_song_position(long tick);
void update_transport_display_state(void);
long update_play_click_state(void);
void set_song_sync_mode(short mode);
void select_internal_sync(void);
void restore_sync_mode(void);
void start_sync_learning(short mode);

/* song_display.c */
void draw_tempo_value(void);
void draw_position_fields(void);
void store_time_signature(void);
void draw_time_format_label(void);
void draw_header_parameter_row(void);
void draw_header_rows(void);

/* song_defaults.c */
void init_song_names(void);
void init_song_header(void);
void new_song(void);

/* song_parameters.c */
short init_song_parameters(void);

/* softlink.c */
void handle_softlink_command(void);

/* main_memory.c */
short init_memory(void);

/* main_start.c */
void init_sequencer(void);
void open_main_window(void);
short creator_main(short argc, creator_argument *argv, creator_argument *envp);

/* main_quit.c */
void init_serial_port(void);
void restore_before_quit(void);
short quit_program(short confirm);

/* song_settings.c */
void store_song_settings(void);
void header_value_to_word(short offset, void *destination);
void set_remote_note_limit(void);
short apply_song_settings(void);

/* song_resolution.c */
void set_menu_check(short checked, short item);
void update_bar_zoom_label(void);
void restore_resolution_and_preroll(void);

/* dialog_buffers.c */
short restore_page_below_menu(void);
short save_page_screen(void);
short reserve_screen_buffer(short unused, short mode, long bytes);

/* dialog_frame.c */
void copy_screen_rectangle(long source, long target, short left, short top, short width, short height);
short dialog_frame(short left, short top, short flags, void *tree, short item);

/* dialog.c */
short run_dialog_on_screen(short dialog, short item, short initial, void *fields, void *data,
                           short left, short top, short animate, short count);
short run_dialog_default(short dialog, short item, short initial, void *fields, void *data, short count);
short run_dialog_at(short dialog, short item, short initial, void *fields, void *data,
                    short left, short top, short count);
void show_dialog_at(short dialog, short item, short initial, short left, short top);

/* vertical_bar.c */
short draw_vertical_bar_scanlines(short filled_rows, short pixel_mask, short remaining_rows,
                                  void *screen, short style, long row_stride);
short draw_vertical_bar_stack_entry(short remaining, short address_high, short address_low,
                                    short filled, short mask, unsigned int caller_pc);
void draw_vertical_bar(short left, short bottom, short height, short filled_height, short width, short style);

/* selection_bars.c */
void draw_field_selection_bars(void);
short test_field_selection_bit(short field_offset);
void set_field_selection_bit(short field_offset, short selected);
void update_flag_by_index(short enabled, short index, void *flags);

/* dialog_geometry.c */
void object_screen_offset(short resource, short label, short output, void *tree);
void object_rectangle(short item, void *tree, void *left, long top, long width, long height);
void fill_object_rectangle(short left, short baseline, short width, short height);
short next_dialog_object(short item, void *tree);

/* dialog_layout.c */
short move_dialog_object(short item);
short edit_dialog_layout(short item, short mode);

/* fit_time.c */
void recalculate_fittime_fields(long value, short index, void *field, void *page, long context);
void run_fittime_calculator(void);

/* universal_map.c */
short modify_universal_map_values(short item);
void draw_universal_map_fields(long value);
void refresh_universal_map_page(long value, short index, void *field, void *page, long context);
void edit_universal_map(void);

/* drum_map.c */
void redraw_drum_map_page(long value, short index, void *field, void *page, long context);
void edit_drum_map(void);

/* language.c */
void *find_text(void *text_data);
void parse_language_text(void);
short alert_from_text(short button, void *key);
void test_all_messages(void);

/* screen_input.c */
short read_mouse(void);
short read_shift_state(void);
short hide_mouse(void);
short restore_mouse_shape(short previous);
short show_busy_mouse(void);
void wait_mouse_press(short delay);
short poll_mouse_button_repeat(void);
void poll_return_key(void);
void dispatch_remote_button(void);
void dispatch_page_key(void);
void send_key_message_and_wait(char key, void *message);
void menu_check_item(short item, void *tree);
void toggle_byte_menu_option(short item, void *option);
short dispatch_menu_shortcut(short menu_index);

/* screen_vdi.c */
void open_vdi_workstation(void);
void set_colors_inverted(void);
void set_colors_normal(void);
void set_font_small(void);
short set_font_normal(void);
void set_font_medium(void);
void draw_text_on_fill(short handle, short left, short baseline, void *text);
void probe_address_c343f4(void);
void buserr_probe_handler(void);
void scroll_text_rows_up(short height, void *left, void *right, long bottom);
void scroll_text_rows_down(short height, void *left, void *right, long bottom);

/* screen_windows.c */
short set_clip_rect(short left, short top, short width, short height);
short redraw_work_area(void);
void redraw_after_resize(void);
void draw_work_area(short left, short top, short width, short height);
void redraw_window_rectangles(short left, short top, short width, short height);
void redraw_open_windows(void);
void *get_tree_address(short resource);
void run_dialog(short dialog, short mode, short field, void *tree, short left, short top);

/* level_meters.c */
void draw_level_bar(short left, short top, short width, short height, short level);
void fill_level_meter_rectangle(short level, short limit, short left, short bottom);
void draw_level_meter(short active, short alternate, short level, void *peak, short left, short bottom, short limit);
void draw_page_output_name(void);
void draw_progress_circle(short radius);
void refresh_screen_and_status_field(short status);

/* screen_commands.c */
short cut_insert_time_range(short object, long start, long end, short operation);
short check_edit_allowed(void);
void scroll_to_slider(short slider);
short begin_song_move(short mode);
void renew_and_end_song_move(short mode, short redraw);
short check_song_memory_limit(long required_end);
void write_delta_time(void);

/* screen_settings.c */
void edit_capture_parameters(void);
void apply_thru_dialog_settings(long value, short index, void *field, void *page, long context);
void edit_count_in(void);
void edit_soft_link_settings(void);
void edit_input_handling(void);
void alert_steady_eye_needed(short show);
void frame_check_compatibility_hook(short value);
void unchanged_settings_hook(void);
void changed_settings_hook(void);
void unused_softlink_hook(void);
void compare_song_settings_block(void);

/* screen_legacy.c */
void enter_supervisor(void);
void leave_supervisor(void);
void set_memory_limits(long block_bytes);
void run_notator_ftn(void);
void start_par_tab(void);
void notify_lynex(short closing);
long disk_free_bytes(void *path);
short format_floppy(short drive, short sides, void *buffer);
short check_song_key(long key);
void send_two_messages(void *first, void *second);
void send_messages_with_pause(void *first, void *second, long prefix);
void dummy_callback_rts_1(void);
void dummy_callback_rts_2(void);

/* editor_timing.c */
void insert_signature_event_pair(long address, long tick, short beats, short unit, short check_position);
void offset_sync_extension_events(long delta);
void retime_sync_reference_events(long start, long tempo, long offset);
long find_tempo_event(long start);
void write_tempo_events(long start, long end, long tempo, long offset);

/* editor_play.c */
void shift_events_by(long delta);
void locate_song_at_cursor(void);
void scrub_from_editor_cursor(void);
void request_midi_event_preview(short status, short channel, short note, char velocity);
void cursor_to_list_start(void);

/* editor_links.c */
void refresh_default_event_pointer(void);
short check_event_reserve(void);
void draw_free_events(void);
void renew_song_and_refresh_cursor(short action, short offset, short mode);
short check_dongle_in_editor(long base, short offset, void *data);
void share_event_variables(void);

/* editor_list.c */
short drag_list_item(short left, short baseline, short width, void *out_x, void *out_y, short height);
void object_list_hide(void *tree, void *items);
void object_list_change_state(short mask, void *tree, void *items);
short invert_event_row(void);
void edit_list_event_value(short step);
short show_arrow_mouse(void);

/* editor_text.c */
void store_text_in_events(void);
void insert_text_event(void);
void notepad_dialog(void);

/* editor_loop.c */
short main_event_loop(void);

/* track_session.c */
short object_edit_phase(short phase, short filter, short object);
short refresh_object_and_redraw(void);
short finish_embedded_track_extraction(short object, short mode);
short compact_edited_track(void);
void encode_note_and_preview(void);
void locate_object_end_after_marker(short object, void *address);
void renew_object_and_end_song_move(short result, short mode);

/* track_record.c */
void duplicate_unpaired_notes(short object);
void prepare_record_track(short mode, short object);
short update_signature_object(short action);
void shift_object_events(short object, long delta);
void tidy_recorded_track(short object);
void apply_current_track_parameter(void);

/* track_copy_dialog.c */
void segment_copy_command(short mode);

/* track_resolution.c */
void double_half_command(short object, short mode);
short object_has_events_after(short object, long tick);
void set_double_resolution(short enabled);
void double_resolution_command(void);

/* track_objects.c */
void copy_song_parameter_block(void *destination);
void set_object_two_offset(long object_address);
long repair_object_header(short object);
void upgrade_song_object_six(void);
long init_object_seven_defaults(void);

/* track_controls.c */
void set_objects_hidden(int flags, ...);
void draw_object_text_padded(short length, short item, void *text, void *tree);
void edit_disable_transpose(void);
short update_panel_object_visibility(short action, short item, void *tree);
void copy_raster_block(short unused_x, short unused_y, long coordinates, short source_high, short source_low, long destination);
void set_tree_objects_hidden(short hide, long tree_address, ...);

/* track_remote.c */
void dispatch_remote_note_command(void);
void capture_midi_panel_transform(void);
void set_up_object7_tables(void);
void transport_click_loop(void);

/* track_meters.c */
void draw_track_meters(short panel_only);

/* file_buffer.c */
short read_file_buffered(short command);
short read_file_bytes(long count, void *data);
short skip_file_bytes(long count);
short open_read_file(void *mask, void *path, long filename);
void close_read_file(short file);
short write_file_byte(short command);

/* midi_numbers.c */
short read_variable_length(void *result);
void write_variable_length(long value);
void write_file_bytes(short count, void *data);
void write_file_24bit(long value);
void write_file_long(long value);

/* midi_import.c */
void load_midi_file(void);
void load_midi_file_data(long remaining);

/* midi_export.c */
void save_midi_file(void);
void write_midi_file_events(void *result);
short write_midi_file_data(short format, short tracks, short first, short last);

/* file_access.c */
void build_current_path(void *path, void *mask);
short select_file(void *mask, void *path, long filename);
short set_drive_and_path(void *path);
long file_size(void *path, void *name);
long read_file_part(long offset, long count, void *path, void *name, long destination);
short open_file_in_path(short mode, void *path, void *name);
short create_file(void *path, void *name);
long write_whole_file(long count, void *path, void *name, long source);
void rename_file(void *path, void *name, long replacement);
void delete_file(void *path, void *name);

/* file_dialogs.c */
short backup_existing_file(void *path, void *filename);
short check_disk_space(long count, void *path);
short show_disk_free(void *path);
void delete_file_command(void);
void format_disk_command(void);

/* file_menu.c */
short update_file_menu_texts(short item, long text);
void show_song_load_error(void);
void show_file_write_error(void);
short file_result_passthrough(short result);
void stop_before_file_operation(void);

/* file_driver.c */
void read_loader_field_26_address(void *address);
void begin_input_driver_interval(void);
short end_input_driver_interval(void);
void init_export_names(void);
void post_key_message_to_loader(void *message);
void forward_key_to_loader(void);
void call_loader_when_song_allocated(short service, short mode);
void load_par_tab(void);
short driver_command(short command);
void save_work_area(void);
short load_second_resource(void *filename);
void copy_saved_screen_area(void);

/* file_settings.c */
void load_settings_block(void);
void read_file_skip_bytes(char skip, short gap, short count, short offset);
void load_song_settings_file(void *options);
void load_settings_command(void);

/* file_objects.c */
short convert_song_format(short object);
short load_object_file(short object, short mode, void *name, void *mask);
void load_arrange_command(short mode);
void load_sync_reference(short mode);
void load_sequence_command(short object, short mode);
void load_arrange(void);
void save_sync_reference(void);
void sequence_file_command(short object);

/* file_patterns.c */
short rebuild_object_for_pattern_save(short object, short index);
void load_pattern_command(void);
void load_pattern(short object, short mode);
void save_pattern_command(void);
short save_pattern(void);

/* song_storage.c */
void save_song_command(void);
void save_song(short result, short last);
long select_song_file(void);
void load_song_command(short mode);
void load_autoload_song(void);

/* record_finish.c */
short finish_recording(short from, short target, short mode);

/* signature_changes.c */
void insert_signature_change(long tick, short beats, short unit, short mode);
short rebuild_signature_changes(short enabled, short prune);

/* playback.c */
short configure_softlink_position_display(void);
void follow_play_position(long tick);
void refresh_transport_buttons(void);
void update_transport_menu_text(void);
void main_page_mouse_click(void);
void set_hyper_display(short enabled);
void toggle_play_algorithm(void);
void goto_position_command(void);
void format_signature_and_resolution(short signature, short resolution, void *destination);
long get_play_start_position(short recording);

/* tempo_driver.c */
short draw_frame_and_check_dongle(short mode, short action, short left, short top, short width, short height);
short dongle_song_offset(void);
void check_cartridge_hardware(void);
short check_transport_mode_four(void);
void apply_song_tempo(void);

/* unitor.c */
void send_number_sysex(short count);
void send_sysex_bytes(short last_index, void *message_data);
void send_sysex_message_pair(void *first, void *second);
void send_sysex_preamble_and_pair(void *first, void *second, long prefix);
void send_tempo_cycle_messages(long ending);
short position_to_smpte_message(long tick);
void send_unitor_position(void);
short send_unitor_command(short command);

/* midi_controls.c */
void apply_midi_panel_field(long value, void *field, void *address);
void handle_midi_panel_value(long value, short index, void *field, void *address, long context);
void edit_selected_midi_fields(short save, short group);

/* midi_display.c */
void locate_midi_panel_labels(void);
void draw_midi_panel_labels(void);
void refresh_midi_page_field(void);
void draw_midi_panel_output(void);
short redraw_midi_panel_controls(void);

/* midi_panel.c */
void edit_midi_thru(void);
void read_midi_panel_input(short count, short compare, short field, void *target);
short handle_midi_panel_click(short item);
short dispatch_midi_panel_key(void);
void open_midi_control_panel(void);

/* sync_events.c */
long sync_reference_to_position(long reference, short mode);
void compute_sync_reference_timing(short reference_mode);
void scan_sync_reference_intervals(short grid);
void create_sync_reference(long start, long end, long tempo, long time, short use_events, short object);
void recreate_sync_reference(void);
void rebuild_sync_reference(short enabled, short reference_mode);

/* sync_dialog.c */
short redraw_sync_position_and_meters(void);
void set_sync_reference_rate(void);
short refresh_sync_reference_field(short field_index);
void apply_sync_reference_settings(void);
void handle_sync_reference_action(long value, short index, void *field, void *page, long context);
void sync_reference_command(void);

/* tempo_interpreter.c */
short forward_dialog_click_to_main_page(short item);
void redraw_tempo_interpreter_field(long value, short index, void *field, void *page, long context);
void edit_tempo_interpreter(void);

/* midi_chunks.c */
void read_midi_header(long length);
short read_midi_chunk(void);

/* main_display.c */
void update_screen(void);
short update_screen_and_meters(void);

/* main_window.c */
void layout_main_screen(void);
void draw_main_work_area(short left, short top, short width, short height);
void redraw_main_page_callback(void);
void redraw_main_page(short flags);

/* main_keys.c */
void key_command(void);

/* main_timer.c */
void run_main_key_checks(void);
void dynamic_command(void);
void timer_tick(void);

/* main_menu.c */
void menu_command(short title, short item);

/* menu_edit.c */
void insert_move_command(short operation);
void cut_command(short operation);
void process_command(short object);

/* main_buttons.c */
void main_button_command(short button);

/* byte_code.c */
void interpret_byte_code(void);
void encode_text_codes(void *source, void *destination);

/* bit_registers.c */
short combine_bit_register_level(short level, long left, long right, void *carries, void *ready);
void combine_bit_registers(short pass, short bit, long first, void *sum, void *carries,
                           long flags, long second, long extra);

/* font_text.c */
void blit_font_glyphs(short columns, short small, void *text, void *destination);
short draw_text_fast(short left, short baseline, void *text);
short draw_text_in_box(short left, short baseline, void *text);

/* parameter_raster.c */
void blit_parameter_text_raster(long address, short left, short top, short height, short style);
void draw_padded_parameter_text(short left, short top, short width, void *text, short height, short style);

/* parameter_display.c */
short draw_parameter_field(long value, short format, short left, short top, long context, short field_index);

/* field_labels.c */
short draw_text_from_resource(short left, short baseline, void *resource_key);
void prepare_three_digit_glyphs(long address);
void collapse_matching_channel_bits(short channel_mask, short byte_offset, short channel_index,
                                    void *encoded_bits, void *length_out);
short select_screen_font(short tall);

/* time_fields.c */
void split_ticks_into_bar_fields(long ticks, void *bars_out, void *beats_out, long divisions_out, long remainder_out);
short scale_ticks_by_tempo(long ticks, short tempo, void *hours_out, void *minutes_out,
                           long seconds_out, long fraction_out);
short resolve_sync_time_reference(long position, void *reference_out);
void decode_smpte_position(long subframes, void *time_fields);

/* page_wait.c */
long read_system_ticks(void);
void start_wait_timer(void);
short within_time(short duration);
void wait_timer_passed(short duration);
void update_page_wait_frame(void);
short key_character(void);
void wait_page_event(void);
void set_default_fill_style(void);
void poll_until_mouse_released(void);

/* page_draw.c */
void set_fill_style(short left, short baseline, short width, short height);
void redraw_page_preserving_field(short first);
void draw_field_page(long tree, short count, long fields, short high, short low, short index);
void redraw_field_page_with_data(void *data);
short draw_field_page_item(short field_index, short draw_mode);
void draw_page_parameter_value(short field_index, short cell);
void draw_page_field(short field_index, short cell);
void draw_dialog_value_field(short field_index);

/* page_loop.c */
void reset_dialog_options(void);
short run_field_page(short initial_index, short field_count, void *tree, void *fields, long page_data);
void restore_page_state(void);

/* page_layout.c */
void prepare_field_page_item(short field_index);
void size_field_from_object(short field_index);
void update_page_field_size(short field_index);
short find_page_field_at_mouse(short field_count, short mouse_x, short mouse_y, void *tree, void *fields,
                               long object_out, long index_out, long x_out, long y_out, long width_out,
                               long height_out, long offset_out);

/* page_selection.c */
short edit_selected_page_field(short field_count, short edit_mode, void *tree, void *fields, long page_data,
                               long object_out, long index_out, long x_out, long y_out, long width_out,
                               long height_out, long offset_out);

/* page_input.c */
short field_page_click(short field_count, void *tree, void *fields, long page_data, long object_out,
                       long index_out, long x_out, long y_out, long width_out, long height_out, long offset_out);
short field_page_key(short field_count, void *tree, void *fields, long page_data, long object_out,
                     long index_out, long x_out, long y_out, long width_out, long height_out, long offset_out);

/* field_storage.c */
void compute_field_drawing_bounds(short width, short height, void *descriptor);
short read_page_field_word(short field_index);
long read_field_value(void *descriptor, void *page_data);
void write_field_value(long descriptor, long page_data, short high_word, short low_word, long context, short field_index);

/* field_steps.c */
short position_step_at_mouse(short left, short mouse_x, long tick, short type, short step);
long lookup_field_digit_step(short left, short mouse_x);
long tempo_step_at_mouse(short left, short mouse_x);
long time_field_step(short left, short mouse_x);
long scale_by_frame_rate(long interval, short scale);
long limit_field_value(long value, void *descriptor);
long step_field_value(long value, long step, void *descriptor);

/* field_input.c */
long change_field_value(long value, short step, long descriptor, short left, short baseline, short other_x,
                        short other_y, long context, short index, long page);
long ask_field_number(long value, short left, void *descriptor, void *context, short baseline,
                      short other_x, short other_y);
short ask_number(short value, short left, short baseline, void *descriptor);

/* field_drag.c */
short wait_for_drag_button_change(void);
long drag_field_value(long value, long step, short left, void *descriptor, void *page, short baseline,
                      short other_x, short other_y, long context, short index);

/* field_draw.c */
short draw_main_field_value(long value, short format, short item, long context);
short draw_object_parameter_field(long value, short format, short item, void *tree);
short draw_field_text(short left, short baseline, void *text);
short draw_field_text_at(short length, short left, short baseline, void *text);
void draw_text_padded(short length, short left, short baseline, void *text);

/* track_selection.c */
void select_track_by_object(short object_index);
short current_track_object(void);
void publish_current_track_object(void);
void select_object_and_refresh(short object_index);
void redraw_track_list_rows(short row);

/* track_parameters.c */
short edit_track_parameter(short index, short step);
void redraw_parameter_row(void);

/* track_names.c */
long edit_track_name(void);
void init_object(short track, short pattern, short output);
void draw_track_info_line(short object, void *name);

/* panel_draw.c */
void draw_object_label(short item, void *tree, void *text);
short draw_signature_object(short item, void *tree);
short draw_number_field_zero_filled(short handle, short left, short top, short value, short skip);
short draw_number_field(short handle, short left, short top, short value, short skip);
void draw_main_object(short item);
void main_object_select(short item);
void main_object_deselect(short item);
void object_deselect_and_draw(short item);
void redraw_full_screen(void);
void clip_to_screen_if_needed(short left, short top, short width, short height);

/* gem_controls.c */
void object_select(short item, void *tree);
void object_deselect(short item, void *tree);
void object_clear_crossed(short item, void *tree);
short object_hide(short item, void *tree);
void object_unhide(short item, void *tree);
void draw_object_highlight(short item, void *tree);
void draw_object_at(short item, short left, short top, void *tree);
void invert_rectangle(short left, short top, short width, short height);

/* pattern_select.c */
void change_pattern(short pattern);
void select_pattern(short pattern, short source_field);
void confirm_clear_pattern_bank(void);
short require_selected_pattern(void);
void enter_pattern_digit(short digit);
void access_arrange_bookmark(short store, short index);
short handle_extended_event_column_key(void);

/* pattern_names.c */
void *output_name_address(short output);
void edit_output_name(void);
void edit_pattern_name(void);
short draw_pattern_name_by_number(short pattern_index);

/* pattern_overview.c */
short draw_pattern_overview_item(short item_index, short pattern);
short refresh_pattern_overview(void);
void show_pattern_overview(void);
void locate_pattern_overview_item(short item_index);

/* track_panel.c */
void redraw_work_and_parameter_column(void);
short draw_locators(void);
short draw_parameter_row(void);
short redraw_parameter_column(void);
void draw_selected_track_parameter(void);
short redraw_track_rows(void);
void redraw_tracks_and_column(void);
long redraw_tracks_and_parameters(void);

/* track_rows.c */
void set_text_metrics(void);
short restore_parameter_font(void);
void set_font_for_32_tracks(void);
void redraw_track_list(void);
void redraw_track_row(void);
short draw_track_row(void);
void redraw_track_flags(short track_index);
void draw_track_flags(short track_index);
void redraw_track_output_name(void);
void draw_track_output_name(void);

/* channel_flags.c */
void insert_arrange_channel_mask(short store, short mask_index);
void apply_channel_mask(void);
void update_channel_flags(void);
short draw_channel_flags(void);
void draw_channel_flag(short muted, short number, short left, short top);
void channel_flags_click(short action, short vertical);
short row_from_y(short baseline);

/* arrange_timing.c */
long find_arrange_offset_for_pattern(short pattern_index, long tick_limit);
long recorded_track_arrange_offset(short object, long tick_limit);
short arrange_column_slot(short pattern_index);
short pattern_object_limit(short pattern_index);
short arrange_pattern_coupled_while_stopped(void);
void prepare_arrange_pattern_offset(void *offset_out);
void find_pattern_length(void);
short check_arrange_event(void);

/* arrange_entries.c */
void compact_arrange_object(void);
void add_new_pattern(void);
void add_pattern_entry(long insertion_address, long relative_tick, short pattern, short column);
void insert_arrange_entry(void);
void *duplicate_arrange_entry(long target_tick, short pattern, short column);
void delete_arrange_event(void);
void delete_or_move_arrange_entry(short action);
void delete_arrange_entry_command(void);
void check_arrange_data(short mode);

/* arrange_fields.c */
void arrange_list_click(short step);
void edit_arrange_entry_name(void);
short edit_arrange_entry_time(short step);
void edit_arrange_entry_length(short step);
void edit_arrange_transpose(short step);
void edit_arrange_entry_offset(short step);
void move_arrange_entry(short step);
short sort_list_and_redraw(void);
short show_cursor_arrange_entry(void);
short draw_pattern_length(void);
void draw_offset_sign(void);

/* arrange_columns.c */
void copy_arrange_values_command(short options);
void copy_arrange_values(short options);
void set_arrange_channel_masks(short first, short second);
void clear_column_patterns(void);
void refresh_column_patterns(void);
void find_column_patterns(long tick);
void update_column_patterns(void);
void clear_arrange_list_area(void);
void draw_column_patterns(void);
short arrange_column_x(short column);
void toggle_arrange_column_mute(short column_index, short item_index);

/* arrange_locators.c */
long header_position_get(short setting);
void header_position_set(short setting, long tick);
void set_locators(long left, long right);
void redraw_locators_and_apply_transport(void);
void store_recall_locators(short store, short index);
void sync_locators_to_editor_cursor(void);
void locators_to_arrange_entry(short locate);

/* arrange_copy.c */
void arrange_copy_command(void);
void arrange_copy(short column, short track, short destination, long begin, long end);

/* Arrangement and six-byte text events */
void read_arrange_entry(void);
void write_arrange_entry(void);
void store_arrange_position(long relative_tick);
long decode_arrange_event(void);
void read_arrange_entry_name(void *destination);
void write_arrange_entry_text(void *text);
short encode_event_character(short character);
short write_event_chars(void *source);
short read_event_chars(void *destination);

/* GEM object trees and rectangles */
void object_set_position(short index, short left, short top, void *tree);
void object_to_track_and_pattern(short index, void *track, void *pattern);
short object_number(short track, short pattern);
void object_set_state_bits(short index, short mask, void *tree);
void object_clear_state_bits(short index, short mask, void *tree);
short object_state_test(short index, short mask, void *tree);
short object_set_flags(short index, short mask, void *tree);
void object_clear_flags(short index, short mask, void *tree);
short object_flags_test(short index, short mask, void *tree);
void object_move_resize(short index, short move_x, short move_y, void *tree, short grow_x, short grow_y);
short intersect_rectangles(void *clip, void *area);

/* Tables, packed events and screen transfers */
void copy_page_state(void *source, void *destination);
long value_table_step(long step, long current, short mode, void *table);
void *next_event_head(void *event);
void *skip_continuations(void *event);
short index_in_table(short value, short count, short base, void *table);
void mirror_bit_one_to_zero(void *flags);
void set_word_bit(short bit, void *table);
short test_word_bit(short bit, void *table);
void set_long_bit(char bit, void *word);
short test_long_bit(char bit, void *word);
void store_register(short index, long value, void *table);
long load_register(short index, void *table);
short copy_screen_memory(void *source, void *destination);
short copy_screen_longwords(short count, void *source, void *destination);
void *next_note_on(long limit, void *event);
short find_next_note_in_window(long target, short radius, void *start);

/* Shared image and decoded event fields */
void reset_note_length_limits(void);
void remember_events_end(void);
void clamp_event_position(void);
long arrange_next_relative_position(void *entry);
long next_arrange_event_in_column(void *entry);
short read_extended_event_value(void);
void write_extended_event_value(short value);
short ruler_tick_spacing(short spacing);
short find_previous_note_in_window(long target, short radius, void *start);
long find_note_on_after(long after_tick, void *event);
long next_note_on_position(long after_tick, void *event);

/* Arrange and raster operations */
void shift_column_events(long delta, short column, void *first);
void copy_screen_block_back(short last_row, short last_word, long gap, void *source, void *destination, long source_limit);
void copy_screen_block(short last_row, short last_word, long gap, void *source, void *destination, long destination_limit);
void draw_note_bar_byte_scanlines(short lines, short groups, short last_row, void *screen, void *style);
void draw_note_bar_word_scanlines(short lines, short groups, short last_row, void *screen, void *style);

#ifdef __cplusplus
}
#endif
#endif
