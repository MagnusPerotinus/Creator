/* Main-page commands around the editor's screen and track switch. */
#include "editor_session.h"

enum {
    ghost_parameter = 20,           /* object header word 0x14: the track this one is a ghost of */
    remove_object = 0x100,          /* word to 0x4A038: byte 1 = song memory is being edited, play held */
    main_field_size = 14,           /* bytes per main page field descriptor */
    editor_field = 24,
    skip_field = 0x51,
    reopen_object = 5,
    title_delay = 30,
    address_shift = 16,
    window_name = 2,                /* wind_set WF_NAME */
    song_note_offset = 0x40a,
    object_name = 22,               /* object header offset of the track name */
    name_bytes = 8,
    reset_header = -99              /* init_object's direct_object: `pattern` is the object number itself */
};

/* 0x120F08 select_object_for_edit */
void select_object_for_edit(short object)
{
    if (object_has_data(object)) {
        set_decoded(st_relocate_ptr, remove_object);
        svc_19(object);
        set_decoded(st_relocate_ptr, relocation_mask);
    }
}

/* 0x11E6A6 save_field_and_enter_editor */
void save_field_and_enter_editor(void)
{
    st_put_word(st_saved_mode_word, decoded(st_step_mode_ptr));
    st_put_word(st_saved_field_word, st_word(st_active_field_word));
    edit_field_by_index(editor_field, 0);
}

/* 0x11E6C8 restore_field_after_editor */
void restore_field_after_editor(void)
{
    short field = st_word(st_saved_field_word);
    short offset = (short)(field * main_field_size);
    if (be_read16(atari_mem + st_field_table_word + offset) != skip_field)
        edit_field_by_index(field, 0);
    set_decoded(st_step_mode_ptr, st_word(st_saved_mode_word));
}

/* Before editing: a ghost track becomes a real copy of its source (after an alert, button 1
   cancels); an empty track is created, asking first when command mode says so (button 2 cancels). */
static bool prepare_track(short object)
{
    for (;;) {
        short source = track_parameter_get(ghost_parameter, object);
        if (!source)
            break;
        if (alert_from_text(1, atari_mem + st_ghost_edit_byte) == 1)
            return false;
        if (object != source) {
            select_object_for_edit(object);
            copy_track_command(source, object);
            copy_object_header(undo_object, object);
            track_parameter_set(ghost_parameter, object, 0);
        }
    }
    if (object_has_data(object))
        return true;
    if (check_edit_allowed())
        return false;
    wait_mouse_release();
    if (st_word(st_command_mode_word) > 1)
        st_put_word(st_command_mode_word, alert_from_text(3, atari_mem + st_new_track_byte));
    if (st_word(st_command_mode_word) == 2)
        return false;
    new_track(object);
    return true;
}

/* 0x11E590 open_event_editor */
void open_event_editor(short object)
{
    if (!st_word(st_selected_pattern_word) || !prepare_track(object))
        return;
    st_put_long(st_stored_locator_long, song_header_get(locator_setting));
    st_put_long(st_entry_header_long, song_header_get(header_setting));
    st_put_word(st_key_value_word, (short)song_header_get(key_setting));
    save_field_and_enter_editor();
    draw_track_info_line(object, NULL);
    enter_editor(object);
    object_list_set_disabled(st_cell_pointer(st_menu_tree_ptr), atari_mem + st_main_menu_words);
    object_list_clear_disabled(st_cell_pointer(st_menu_tree_ptr), atari_mem + st_editor_menu_words);
}

/* 0x122D6C reopen_editor_if_requested */
void reopen_editor_if_requested(void)
{
    if (st_word(st_reopen_word) == 1)
        open_event_editor(reopen_object);
    st_put_word(st_reopen_word, 0);
}

static void restore_main_page(void)
{
    if (st_word(st_exit_pending_word)) {
        st_put_word(st_exit_pending_word, 0);
        unsigned char *title = atari_mem + st_window_title_text;
        for (; *title; ++title)
            --*title;
    }
    object_list_set_disabled(st_cell_pointer(st_menu_tree_ptr), atari_mem + st_editor_menu_words);
    object_list_clear_disabled(st_cell_pointer(st_menu_tree_ptr), atari_mem + st_main_menu_words);
    apply_song_transport_settings();
    restore_field_after_editor();
    short delay = st_word(st_exit_delay_word);
    st_put_word(st_exit_delay_word, delay - 1);
    if (delay < 1) {
        st_put_word(st_exit_delay_word, title_delay);
        uint32_t title = st_address(atari_mem + st_window_title_text);
        wind_set(st_word(st_main_window_word), window_name, (short)(title >> address_shift), (short)title, 0, 0);
    }
    draw_track_info_line(-1, atari_mem + st_song_name_byte);
}

static void check_undo_object(void)
{
    if (st_long(st_exit_object_long) == svc_15(0, undo_object))
        return;
    if (!st_word(st_shift_update_word))
        set_decoded(st_solo_ptr, decoded(st_solo_ptr) | solo_flag);
    else
        form_alert(0, (char *)atari_mem + st_exit_alert_text);
    set_object_two_offset(st_long(st_exit_object_long));
    read_shift_state();
    st_put_word(st_shift_update_word, st_word(st_event_keys_word) & shift_keys);
}

/* 0x11E6FA exit_editor_checks: on leaving the editor restore the key and locators saved on entry,
   bring back the main page and menus, and check the edited track and the Arrange data. */
void exit_editor_checks(void)
{
    song_header_set(key_setting, st_word(st_key_value_word));
    unsigned char *note = st_read_pointer(st_cell_pointer(st_loader_ptr)) + song_note_offset;
    song_header_set(locator_setting, st_long(st_stored_locator_long));
    song_header_set(header_setting, st_long(st_entry_header_long));
    restore_main_page();
    *note = (unsigned char)(*note + st_word(st_button_note_word));
    check_undo_object();
    check_track_data(arrange_object, 1);
    check_arrange_data(0);
    update_list_slider(force_slider);
    recompute_track_loop_parameter(current_object_number());

    short first = object_number(0, st_word(st_selected_pattern_word));
    short object = st_word(st_working_object_word);
    short row = (short)(object - first);
    if (row <= st_word(st_last_row_word) && object >= first_track)
        redraw_track_list_rows(row);
    char *name = (char *)st_pointer((uint32_t)svc_15(object_name, 0));
    if (!compare_text(name_bytes, (char *)atari_mem + st_empty_track_text, name))
        init_object(reset_header, 0, 1);
    else
        redraw_tracks_and_column();
    draw_locators();
    wait_mouse_release();
}
