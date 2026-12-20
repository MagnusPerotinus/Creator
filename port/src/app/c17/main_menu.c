/* GEM title and item numbers match port/tests/menu-items.csv.
   Disabled separators still follow the cleanup path of their menu. */
#include "song_panel.h"
#include "menu_items.h"

/* *_title are menu bar titles. Menu item ranges not named in menu_items.h: first/last_length (note
   length operations), first/last_quantize (quantize modes), first/last_request (transport requests
   written to st_transpose_ptr), first/last_learn (clock learning). tempo_interpreter_item is menu item
   0x88, while quantize_item, also 0x88, is the main page Quantize button (main_buttons.h). The *_offset,
   midi_click and clock_option values are byte offsets in the loader's transport options block,
   dynamic_mouse one in the svc_12 control block and play_click one in the song header. Bit mapped_bit
   of track header byte track_flags_offset marks a track that uses the drum map. */
enum {
    desk_title = 3, file_title = 4, first_edit_title = 5, last_edit_title = 7,
    midi_title = 8, sync_title = 10, display_title = 11, copy_title = 12,
    about_item = 0x0f, tempo_interpreter_item = 0x88, signature_object = 15,
    dialog_descriptor = 0xcc, about_mode = 0x50, about_field = 10,
    about_button = 9, about_margin = 20, about_value = 8, about_digits = 5,
    decimal = 10, decimal_group = 10000, number_bytes = 16, low_group = 4,
    directory_driver = 9, new_song_relocate = 0x300, channel_total = 16,
    quantize_item = 0x88, first_length = 0x50, last_length = 0x56, length_operation = 10,
    humanize = 17, first_quantize = 0x58, last_quantize = 0x5d,
    first_request = 0x68, last_request = 0x6b, first_learn = 0x8c, last_learn = 0x8e,
    play_click = 0x32a, dynamic_mouse = 0xa8, midi_click = 0x12, clock_option = 10,
    option_offset = 6, overdub_offset = 8, mapped_bit = 7, track_flags_offset = 11,
    copy_pattern = 12, status_arrange = 0x42, arrange_refresh = 7, edit_refresh = 5
};

static void clear_title(short title)
{
    menu_tnormal((struct OBJECT *)st_cell_pointer(st_menu_tree_ptr), title, 1);
}

/* The About dialog, showing st_start_state_long as a decimal number. */
static void about_creator(void)
{
    unsigned char *tree = st_read_pointer(st_cell_pointer(st_keyboard_tree_ptr));
    unsigned char *descriptor = st_read_pointer(tree + dialog_descriptor);
    uint32_t previous = be_read32(descriptor);
    /* Two overlapping decimal fields place the visible number at byte 8. */
    unsigned char digits[number_bytes] = {0};
    number_to_text((short)pc_ldiv(st_long(st_start_state_long), decimal_group), about_value, decimal, digits);
    number_to_text((short)pc_lmod(st_long(st_start_state_long), decimal_group), about_digits, decimal, digits + low_group);
    st_write_pointer(descriptor, digits + about_value);
    run_dialog(0, about_mode, about_field, tree, about_margin, about_margin);
    be_write32(descriptor, previous);
    object_deselect(about_button, tree);
    read_mouse();
    if (st_word(st_mouse_buttons_word) == 2)
        be_write32(st_cell_pointer(st_desk_target_ptr), be_read32(st_cell_pointer(st_desk_source_ptr) + about_value));
}

/* Return true if Quit has already closed the application. */
static bool file_menu(short item, short object)
{
    set_decoded(st_move_depth_ptr, 1);
    apply_song_transport_settings();
    store_song_settings();
    update_file_menu_texts(item, 0);
    switch (item) {
    case menu_load_song: {
        load_song_command(0);
        uint32_t events = (uint32_t)svc_15(object_header, arrange_object);
        st_put_long(st_object_events_ptr, (long)events);
        st_set_cursor(events);
        break;
    }
    case menu_save_song: save_song_command(); break;
    case menu_load_system: load_settings_command(); break;
    case menu_load_arrange:
        load_arrange_command(0);
        if (st_word(st_screen_flags_word))
            st_put_word(st_screen_flags_word, arrange_refresh);
        break;
    case menu_save_arrange: load_arrange(); break; /* The original Save Arrange service. */
    case menu_load_pattern: load_pattern_command(); break;
    case menu_save_pattern: save_pattern_command(); break;
    case menu_load_sequence:
        if (!check_edit_allowed() && require_selected_pattern())
            load_sequence_command(object, 0);
        break;
    case menu_save_sequence: sequence_file_command(object); break;
    case menu_import_midi: load_midi_file(); break;
    case menu_export_midi: save_midi_file(); break;
    case menu_delete_file: delete_file_command(); break;
    case menu_format_disk: format_disk_command(); break;
    case menu_new_song:
        if (alert_from_text(1, atari_mem + st_new_song_byte) == 2) {
            new_song();
            st_put_word(st_redraw_depth_word, 1);
            redraw_main_page_callback();
            set_decoded(st_relocate_ptr, new_song_relocate);
        }
        break;
    case menu_new_pattern:
        if (require_selected_pattern())
            confirm_clear_pattern_bank();
        break;
    case menu_new_arrange:
        svc_19(arrange_object);
        add_new_pattern();
        redraw_editor();
        break;
    case menu_quit:
        if (quit_program(1))
            return true;
        break;
    default: break;
    }
    driver_command(directory_driver);
    svc_38(1, 0);
    st_put_word(st_menu_pending_word, 1);
    renew_song_and_wait_for_header(update_file_menu_texts(-1, 0), 0);
    set_decoded(st_move_depth_ptr, 0);
    st_put_word(st_list_dirty_word, 1);
    st_put_word(st_redraw_depth_word, 1);
    set_tempo_from_header();
    apply_song_transport_settings();
    apply_song_settings();
    return false;
}

static void refresh_lines(void)
{
    if (st_word(st_editor_open_word) == 1) {
        notify_editors(editor_ready);
        redraw_editor();
    }
}

/* Extract All Lines, or Lines to Channels (one pass per MIDI channel). Alert button 1 cancels, the
   others choose the extract mode. */
static void extract_multiple(short object, bool by_channel)
{
    int prompt = by_channel ? st_lines_channels_byte : st_extract_all_byte;
    short mode = alert_from_text(3, atari_mem + prompt);
    if (mode <= 1)
        return;
    open_object_in_editor(object);
    for (short line = 0; line < channel_total; ++line) {
        short channel = by_channel ? (short)(line + 1) : 0;
        if (extract_lines(object, mode, channel))
            break;
    }
    if (!by_channel) {
        copy_track_command(object, next_free_object(object));
        select_object_and_refresh(object);
    }
    refresh_lines();
}

static void edit_item(short item, short object)
{
    static const short modes[] = {0, 1, 2, 4, 3, 5};
    if (item >= first_length && item <= last_length) {
        humanize_length_command((short)(length_operation + item - first_length), item);
        return;
    }
    if (item >= first_quantize && item <= last_quantize) {
        select_quantize_mode(modes[item - first_quantize], item);
        return;
    }
    switch (item) {
    case menu_process_data: process_command(object); break;
    case menu_transform: run_transform_dialog(object, 0); break;
    case menu_delete_keep: open_delete_keep_transform(object); break;
    case menu_short_notes: delete_short_notes(); break;
    case menu_double_notes: delete_double_notes_command(); break;
    case menu_cut_inside: cut_command(0); break;
    case menu_cut_outside: cut_command(1); break;
    case menu_reverse_inside: cut_command(4); break;
    case menu_cut_move: insert_move_command(2); break;
    case menu_insert_move: insert_move_command(3); break;
    case menu_double_speed:
    case menu_half_speed:
        double_half_command(object, (short)(item == menu_double_speed));
        redraw_editor_if_open();
        break;
    case menu_extract_channel: split_channels_to_tracks_command(); break;
    case menu_demix: split_channel_command(); break;
    case menu_mixdown: merge_tracks_command(1); break;
    case menu_extract_line: extract_lines_command(object); refresh_lines(); break;
    case menu_extract_all: extract_multiple(object, false); break;
    case menu_lines_to_channels: extract_multiple(object, true); break;
    case menu_overlap: correct_note_lengths(object, 3); refresh_lines(); break;
    case menu_legato: correct_note_lengths(object, 2); refresh_lines(); break;
    case menu_adaptive: set_quantize_command(); break;
    case menu_groove: edit_groove_parameters(); break;
    case menu_capture: edit_capture_parameters(); break;
    case menu_humanize: humanize_length_command(humanize, item); break;
    case menu_quantize: main_button_command(quantize_item); break;
    default: break;
    }
}

static void edit_menu(short item, short object)
{
    if (!require_selected_pattern() || (st_word(st_editor_open_word) == 1 && check_edit_allowed()))
        return;
    update_file_menu_texts(item, 0);
    edit_item(item, object);
    if (!st_word(st_editor_open_word)) {
        enable_boxed_text();
        redraw_track_row();
        disable_boxed_text();
        if (st_word(st_screen_flags_word) == 1)
            st_put_word(st_screen_flags_word, edit_refresh);
    } else {
        st_put_word(st_list_dirty_word, 1);
    }
    restore_mouse_shape(refresh_object_and_redraw());
}

static void toggle_units(short item, enum st_cell option)
{
    toggle_menu_check(item, atari_mem + option);
    st_put_word(st_redraw_depth_word, 1);
    redraw_main_page_callback();
}

static void toggle_track_count(short item)
{
    toggle_menu_check(item, st_cell_pointer(st_paired_tracks_ptr));
    set_text_metrics();
    if (st_word(st_last_row_word) < st_word(st_selected_track_word))
        redraw_track_list_rows(st_word(st_last_row_word));
    st_put_word(st_redraw_depth_word, full_redraw);
    st_put_word(st_panel_input_word, 1);
    st_put_word(st_arrange_redraw_word, 1);
}

static void toggle_transport(short item, int offset)
{
    toggle_menu_check(item, st_cell_pointer(st_transport_options_ptr) + offset);
}

/* Clock learning clears the title before entering its own event loop. */
static bool options_menu(short title, short item)
{
    static const short requests[] = {6, 5, 7, 4};
    static const short learn_modes[] = {-1, 1, 2};
    if (item >= first_request && item <= last_request) {
        set_decoded(st_transpose_ptr, requests[item - first_request]);
        return false;
    }
    if (item >= first_learn && item <= last_learn) {
        clear_title(title);
        start_sync_learning(learn_modes[item - first_learn]);
        return true;
    }
    switch (item) {
    case menu_midi_thru: edit_midi_thru(); break;
    case menu_input_handling: edit_input_handling(); break;
    case menu_output_filter: edit_output_filter(); break;
    case menu_key_remote: toggle_menu_check(item, st_cell_pointer(st_remote_key_ptr)); break;
    case menu_midi_click: toggle_transport(item, midi_click); break;
    case menu_true_program: toggle_menu_check(item, st_cell_pointer(st_scrub_70_ptr)); break;
    case menu_true_volume: toggle_menu_check(item, st_cell_pointer(st_scrub_72_ptr)); break;
    case menu_start_offset: toggle_transport(item, 4); break;
    case menu_continue_offset: toggle_transport(item, 0); break;
    case menu_clock_out: toggle_transport(item, clock_option); break;
    case menu_position_pointer: toggle_menu_check(item, st_cell_pointer(st_sort_descending_ptr) + 2); break;
    case menu_clock_in:
        toggle_menu_check(item, atari_mem + st_clock_input_word);
        apply_song_tempo();
        break;
    case menu_record_overdub: toggle_transport(item, option_offset); break;
    case menu_punch_overdub: toggle_transport(item, overdub_offset); break;
    case menu_screen_record: toggle_menu_check(item, atari_mem + st_screen_record_word); break;
    case menu_play_click:
        toggle_byte_menu_option(item, st_pointer((uint32_t)svc_14(play_click)));
        update_play_click_state();
        break;
    case menu_mouse_slider: toggle_menu_check(item, atari_mem + st_page_wait_word); break;
    case menu_dynamic_mouse: toggle_menu_check(item, st_cell_pointer(st_external_sync_ptr) + dynamic_mouse); break;
    case menu_delay_ms: toggle_units(item, st_delay_ms_word); break;
    case menu_position_ms: toggle_units(item, st_display_ms_word); break;
    case menu_position_frames: toggle_units(item, st_display_frames_word); break;
    case menu_couple: toggle_menu_check(item, atari_mem + st_coupled_word); break;
    case menu_resolution: double_resolution_command(); break;
    case menu_paired_tracks: toggle_track_count(item); break;
    case menu_no_push: toggle_menu_check(item, atari_mem + st_snap_bar_word); break;
    case menu_data_reduction: toggle_menu_check(item, atari_mem + st_data_reduction_word); break;
    case menu_play_algorithm: toggle_play_algorithm(); break;
    case menu_sync: sync_reference_command(); break;
    case menu_fittime: run_fittime_calculator(); break;
    case menu_soft_link: edit_soft_link_settings(); break;
    case menu_drum_map: edit_drum_map(); break;
    case menu_universal_map: edit_universal_map(); break;
    case menu_overview: show_pattern_overview(); break;
    case menu_notepad: notepad_dialog(); break;
    case menu_disable_transpose: edit_disable_transpose(); break;
    case menu_count_in: edit_count_in(); break;
    default: break;
    }
    return false;
}

/* Switching signature changes off while the signature object (15) has events first asks (button 2
   continues) and selects that object for editing before the check mark is toggled. */
static void toggle_signatures(void)
{
    if (st_word(st_signature_changes_word) && object_has_data(signature_object)) {
        if (alert_from_text(2, atari_mem + st_signature_alert_byte) != 2 ||
            object_edit_phase(1, 0, signature_object))
            return;
        select_object_for_edit(signature_object);
        object_edit_phase(2, 0, signature_object);
        update_signature_object(1);
        redraw_editor();
    }
    toggle_menu_check(signature_menu, atari_mem + st_signature_changes_word);
}

static void display_menu(short item)
{
    switch (item) {
    case menu_hyper: set_hyper_display(0); break;
    case menu_matrix: toggle_matrix_display(); break;
    case menu_graphic: toggle_graphic_display(); break;
    case menu_global_position:
        toggle_menu_check(item, atari_mem + st_global_position_word);
        if (st_word(st_editor_open_word) == 1) {
            publish_arrange_tick_offset();
            redraw_editor();
        }
        break;
    case signature_menu: toggle_signatures(); break;
    case menu_mapped_drums: {
        toggle_menu_check(item, atari_mem + st_drum_mode_word);
        long address = svc_15(track_flags_offset, st_word(st_working_object_word));
        update_flag_by_index(st_word(st_drum_mode_word), mapped_bit, st_pointer((uint32_t)address));
        redraw_editor();
        break;
    }
    default: break;
    }
}

static void copy_menu(short item)
{
    if (require_selected_pattern()) {
        switch (item) {
        case menu_track:
        case menu_segment:
        case menu_multi: segment_copy_command((short)(item - menu_track)); break;
        case menu_pattern: copy_track_to_command(copy_pattern, 0); break;
        case menu_arrange:
            segment_copy_command(3);
            if (decoded(st_loader_status_ptr) == status_arrange)
                set_decoded(st_loader_status_ptr, 0);
            break;
        case menu_arrange_to_pattern: arrange_copy_command(); break;
        default: break;
        }
    }
    if (st_word(st_editor_open_word) == 1)
        st_put_word(st_list_dirty_word, 1);
}

/* 0x120F3C menu_command */
void menu_command(short title, short item)
{
    if (!st_word(st_menus_enabled_word))
        return;
    if (item == tempo_interpreter_item) {
        edit_tempo_interpreter();
    } else {
        if (check_transport_mode_four())
            return;
        clear_temporary_track_parameters();
        remember_events_end();
        update_file_menu_texts(-1, 0);
        short object = st_word(st_editor_open_word) == 1 ? st_word(st_working_object_word) : current_object_number();
        if (title == desk_title && item == about_item) {
            about_creator();
            return;
        }
        if (title == file_title && file_menu(item, object))
            return;
        if (title >= first_edit_title && title <= last_edit_title)
            edit_menu(item, object);
        if (title >= midi_title && title <= sync_title && options_menu(title, item))
            return;
        if (title == display_title)
            display_menu(item);
        if (title == copy_title)
            copy_menu(item);
    }
    update_file_menu_texts(-1, 0);
    clear_title(title);
    update_transport_display_state();
    if (st_word(st_editor_open_word) == 1)
        redraw_work_and_parameter_column();
}
