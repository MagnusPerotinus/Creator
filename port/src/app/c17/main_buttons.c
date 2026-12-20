/* Button dispatch on the main page. The keys come directly from the
   46-entry table at 0x11D53E. */
#include "main_buttons.h"

/* special_editor is object 5 (sync reference). matrix_scan is the Atari scan code of M (0x32), sent with
   'm' to the page key handler. cycle_field is the song field index of the cycle switch. */
enum {
    version_length = 13, special_editor = 5, all_channels = 999, direct_quantize = 99,
    matrix_scan = 0x3200, cycle_field = 0x1d, note_stride = 8,
    /* The channel buttons pass D1, the remaining table count at the
       matching key, as the vertical argument of read_mouse_scaled. */
    arrange_count = 25, channel_count = 18
};

/* The version field. Clicking it with both buttons (mask 3) shows the version text and, when one was
   detected, an alert for the Unitor (accessory 1) or the Unitor and Steady Eye. */
static void version_click(void)
{
    st_put_word(st_button_option_word, 0);
    if (buttons() == 3) {
        draw_object_text_padded(version_length, bars_item, atari_mem + st_version_text, main_tree());
        short hardware = decoded(st_accessory_ptr);
        if (hardware)
            form_alert(1, (const char *)atari_mem +
                       (hardware == 1 ? st_unitor_ok_text : st_steady_eye_ok_text));
    }
    set_decoded(st_step_mode_ptr, 0);
    st_put_long(st_button_state_long, 0);
}

/* The Edit button opens the event editor on the current track; not while recording or in external sync
   states 2 and up. Shift opens object 5 (the sync reference) instead, and in sync state 1 the record
   buffer (object 1). */
static void open_selected_editor(void)
{
    short sync = decoded(st_external_sync_ptr);
    if (decoded(st_recording_ptr) || sync >= 2)
        return;
    if (modifiers() == shift_keys)
        open_event_editor(special_editor);
    else
        open_event_editor(sync ? 1 : current_object_number());
}

static void change_parameter(void)
{
    short step = mouse_value_step();
    int index = st_word(st_parameter_index_word) + step;
    if (index >= parameter_rows)
        index = 0;
    if (index < 0)
        index = parameter_rows - 1;
    edit_track_parameter((short)index, 0);
}

/* The cursor button, held down: the right button scrubs from the editor cursor, the left drags it. */
static void move_cursor(void)
{
    do {
        if (buttons() == 2)
            scrub_from_editor_cursor();
        if (buttons() == 1)
            drag_editor_cursor();
        read_mouse();
    } while (buttons());
}

/* 0x11D2BE main_button_command */
void main_button_command(short button)
{
    if (button == track_list) {
        main_track_click();
        return;
    }
    /* A click right of the parameter labels steps the value; on the label the step is 0. */
    if (button >= first_parameter_item && button < first_parameter_item + parameter_rows) {
        short step = st_word(st_track_label_x_word) < st_word(st_mouse_x_word) ? mouse_value_step() : 0;
        edit_track_parameter((short)(button - first_parameter_item), step);
        return;
    }

    short object = current_object_number();
    switch (button) {
    case arrange_item:
        change_arrange_zoom(mouse_value_step());
        break;
    case arrange_up:
    case arrange_down:
        main_page_field_click(arrange_item, mouse_value_step());
        break;
    case arrange_flags:
        channel_flags_click(all_channels, arrange_count);
        break;
    case channel_flags:
        channel_flags_click(0, channel_count);
        break;
    case mute_first:
        /* Right Shift + right click: shows every alert of the language text. */
        if (modifiers() == 1 && buttons() == 2)
            test_all_messages();
        else
            toggle_arrange_column_mute(0, button);
        break;
    case mute_second:
    case mute_third:
    case mute_fourth:
        toggle_arrange_column_mute((short)(button - mute_second + 1), button);
        break;
    case version_button:
        version_click();
        break;
    case solo_button:
    case track_flags:
    case mute_button:
        main_track_flags(button, object);
        break;
    case preset_button:
        main_track_preset(object);
        break;
    case parameter_button:
        change_parameter();
        break;
    case undo_track:
        main_track_undo(object);
        break;
    case stop_button:
    case punch_button:
    case record_ready:
    case record_alternate:
    case record_button:
    case play_button:
    case pause_button:
        main_transport_click(button, object);
        break;
    case go_to_grid:
    case locate_left:
    case locate_right:
    case rewind_button:
    case forward_button:
        main_position_click(button);
        break;
    case editor_button:
        open_selected_editor();
        break;
    case matrix_button:
        st_put_word(st_key_code_word, 'm');
        st_put_word(st_scan_word, matrix_scan);
        dispatch_page_key();
        break;
    case quantize_button:
        /* A key or plain click quantizes the track (the right button with mode 99); a click with a
           modifier key edits the slot quantize instead. */
        if (!modifiers() || !buttons())
            quantize_current_track(buttons() == 2 ? direct_quantize : 0);
        else
            edit_slot_quantize(object);
        break;
    case next_entry:
    case previous_entry:
        navigate_arrange_entries((short)(button == next_entry));
        break;
    case k_shortcut:
        st_put_word(st_scan_word, 0);
        st_put_word(st_key_code_word, 'k');
        key_command();
        break;
    case step_up:
    case step_down:
        set_decoded(st_step_mode_ptr, 1);
        if (button == step_up)
            editor_cursor_up_callback();
        else
            editor_cursor_down_callback();
        break;
    case input_options:
        if (buttons() == 1)
            edit_midi_thru();
        else
            edit_input_handling();
        break;
    case cursor_button:
        move_cursor();
        break;
    case sync_options:
        if (buttons() == 1)
            sync_reference_command();
        else
            run_fittime_calculator();
        break;
    case tempo_options:
        if (buttons() == 1)
            edit_tempo_interpreter();
        else
            notepad_dialog();
        break;
    case pattern_name:
        if (st_word(st_clicks_word) == 2)
            edit_pattern_name();
        break;
    case adjacent_track:
    case next_track:
    case previous_track: {
        bool backwards = button == previous_track || (button == adjacent_track && buttons() == 2);
        redraw_track_list_rows((short)(track_index() + (backwards ? -1 : 1)));
        break;
    }
    case edit_cycle:
        edit_song_field(cycle_field, 1);
        break;
    case remember_note: {
        int offset = st_word(st_editor_open_word) * note_stride;
        st_put_word(st_button_note_word, be_read16(st_cell_pointer(st_note_ptr) + offset));
        break;
    }
    default:
        main_page_field_click(button, mouse_value_step());
        break;
    }
}
