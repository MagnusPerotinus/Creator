/* Main track list, including drop targets outside the track rows. */
#include "main_buttons.h"

enum {
    output_boundary = 60, drag_inset = 19, undo_boundary = 70,
    unitor_select = 0x40, unitor_alternate = 0x80,
    output_mask = 0x1f, reset_header = -99, clear_mute = 0xfe,
    preset_word = 8, parameter_18 = 0x12, loop_setting = 0x14,
    first_auxiliary = 5, second_auxiliary = 6, signature_object = 15,
    signature_menu = 0x9d, undo_wrong_track = 0x335bd, undo_five = 0x335c0,
    undo_six = 0x335c3, undo_arrange = 0x335c6, undo_signature = 0x335c9
};

static short drop_on_undo(void)
{
    long track = track_directory_entry();
    long current = song_header_get(directory_offset);
    if (track != current) {
        short previous = decoded(st_external_sync_ptr);
        renew_song_and_refresh_cursor((short)current, 0, 0);
        current = save_track_for_undo();
        set_decoded(st_external_sync_ptr, previous == 2 ? 1 : previous);
    }
    return (short)current;
}

static void drop_on_track(short source, short target)
{
    if ((buttons() & 2) && object_has_data(source) && object_has_data(target)) {
        if (alert_from_text(2, atari_mem + st_move_track_byte) == 1)
            return;
        select_object_for_edit(target);
    }
    copy_track_command(source, target);
    if (buttons() & 2)
        svc_28(source);
    if (refresh_current_object_events())
        st_put_word(st_record_finish_word, 1);
}

static short drag_track(void)
{
    if (!st_word(st_selected_pattern_word))
        return 0;
    short height = st_word(st_track_height_word);
    short top = (short)(st_word(st_main_text_y_word) + track_index() * height);
    if (!drag_list_item(parameter_left(-drag_inset), top, st_word(st_track_width_word),
                        atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word, height))
        return 0;
    if (st_word(st_mouse_x_word) < parameter_left(-undo_boundary))
        return drop_on_undo();

    short row = row_from_y(st_word(st_track_y_word));
    if (row < 0 || row > st_word(st_last_row_word))
        return row;
    renew_song_and_wait_for_header(row, 0);
    short source = current_object_number();
    if (row != track_index())
        drop_on_track(source, object_number(row, st_word(st_selected_pattern_word)));
    redraw_track_list();
    redraw_track_list_rows(row);
    return row;
}

void main_track_click(void)
{
    short previous = track_index();
    redraw_track_list_rows(row_from_y(st_word(st_track_y_word)));
    if (modifiers()) {
        if (buttons() == 2) {
            send_unitor_command((short)(track_index() + unitor_alternate));
        } else {
            if (!(modifiers() & shift_keys))
                send_unitor_command(4);
            send_unitor_command((short)(track_index() + unitor_select));
        }
    }

    short left = st_word(st_mouse_x_word);
    if (previous != track_index() || left <= parameter_left(0)) {
        restore_mouse_shape(left);
    } else if (left > parameter_left(parameter_indent)) {
        short step = mouse_value_step();
        edit_track_parameter(st_word(st_parameter_index_word), step);
    } else if (left > parameter_left(output_boundary)) {
        if (st_word(st_clicks_word) == 2)
            edit_output_name();
    } else if (st_word(st_clicks_word) == 2) {
        new_track(current_object_number());
        restore_mouse_shape((short)edit_track_name());
    } else {
        restore_mouse_shape(drag_track());
    }
}

void main_track_flags(short button, short object)
{
    if (button == solo_button) {
        unsigned solo = (uint16_t)decoded(st_solo_ptr);
        if (solo & (solo_flag - 1)) {
            set_decoded(st_solo_ptr, (int)(solo & solo_flag));
            main_object_deselect(solo_button);
            set_decoded(st_relocate_ptr, relocation_mask);
        } else {
            update_solo_track_slot();
            main_object_select(solo_button);
        }
        wait_mouse_release();
        return;
    }
    if (button == track_flags) {
        redraw_track_list_rows(row_from_y(st_word(st_track_y_word)));
        if (buttons() == 2) {
            edit_output_filter();
            return;
        }
        object = current_object_number();
        if (!object_has_data(object))
            return;
    }
    short flags = track_parameter_get(0, object);
    if (flags & 1) {
        track_parameter_set(0, object, (short)(flags & clear_mute));
        main_object_deselect(mute_button);
    } else {
        track_parameter_set(0, object, (short)(flags | 1));
        main_object_select(mute_button);
    }
    set_decoded(st_end_notes_ptr, object);
    redraw_track_flags(track_index());
    set_decoded(st_relocate_ptr, relocation_mask);
    wait_mouse_release();
}

void main_track_preset(short object)
{
    main_object_select(preset_button);
    short fourth = track_parameter_get(4, object);
    short eighth = track_parameter_get(preset_word, object);
    short saved_parameter = track_parameter_get(parameter_18, object);
    short loop = track_parameter_get(loop_setting, object);
    short output = track_parameter_get(output_field, object);
    short index = (short)((output & output_mask) - 1);
    if (index >= 0 && (buttons() & 2)) {
        copy_object_header(object, object_number(index, 0));
    } else {
        if (index < 0)
            init_object(reset_header, object, output);
        else
            copy_object_header(object_number(index, 0), object);
        track_parameter_set(loop_setting, object, loop);
        track_parameter_set(output_field, object, output);
        if (object_has_data(object)) {
            track_parameter_set(4, object, fourth);
            track_parameter_set(preset_word, object, eighth);
            track_parameter_set(parameter_18, object, saved_parameter);
        } else {
            copy_object_header(object, 1);
        }
        redraw_parameter_column();
        redraw_track_rows();
    }
    main_object_deselect(preset_button);
}

static void show_restored_object(short object)
{
    select_track_by_object(object);
    set_decoded(st_relocate_ptr, relocation_mask);
    switch (object) {
    case arrange_object: {
        uint32_t events = (uint32_t)svc_15(object_header, arrange_object);
        st_put_long(st_object_events_ptr, (long)events);
        st_set_cursor(events);
        redraw_editor();
        alert_from_text(1, atari_mem + undo_arrange);
        break;
    }
    case first_auxiliary:
        alert_from_text(1, atari_mem + undo_five);
        break;
    case second_auxiliary:
        alert_from_text(1, atari_mem + undo_six);
        break;
    case signature_object:
        alert_from_text(1, atari_mem + undo_signature);
        if (!st_word(st_signature_changes_word))
            toggle_menu_check(signature_menu, atari_mem + st_signature_changes_word);
        update_signature_object(1);
        break;
    default:
        break;
    }
    redraw_tracks_and_parameters();
}

void main_track_undo(short object)
{
    if (decoded(st_external_sync_ptr) || decoded(st_recording_ptr)) {
        if (decoded(st_record_select_ptr)) {
            if (buttons() != 2)
                delete_events_of_channel(1, decoded(st_record_channel_ptr), 0);
            set_decoded(st_record_channel_ptr, (decoded(st_record_channel_ptr) - 1) & channel_mask);
        }
        return;
    }

    renew_song_and_refresh_cursor(0, 0, 0);
    set_colors_normal();
    short restored = (short)svc_0C(undo_scan);
    if (panel_active() && restored != object) {
        svc_0C(undo_scan);
        alert_from_text(1, atari_mem + undo_wrong_track);
    } else if (!st_word(st_editor_open_word) && !panel_active()) {
        show_restored_object(restored);
    }
}
