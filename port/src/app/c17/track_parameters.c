/* The first click selects a parameter and changes the column heading.
   Editing the active field writes the track header and updates playback. */
#include "pattern_panel.h"
#include <string.h>

/* The *_control values are main page objects of the parameter labels; the first
   (0x7b) belongs to parameter row 0. column_heading: object whose text names the
   chosen parameter above the track list. edited_page: main page redraw flag.
   matching_channels .. whole_song: scopes for apply_parameter_to_tracks chosen
   by the modifier keys held while editing. */
enum {
    channel_control = 0x7b,
    grid_control = 0x7c,
    groove_control = 0x7d,
    loop_control = 0x81,
    delay_control = 0x82,
    ghost_control = 0x85,
    column_heading = 0x6b,
    last_control_track = 33,
    double_click = 2,
    edited_page = 5,
    refresh_input = 2,
    record_buffer = 1,
    default_object = 0,
    matching_channels = 1,
    all_channels = 2,
    whole_song = 3
};

static short active_field(enum st_cell table)
{
    return field_word(table, st_word(st_active_field_word));
}

static short control(void)
{
    return active_field(st_field_table_word);
}

static short choose_parameter(short index)
{
    hide_mouse();
    object_deselect_and_draw(control());
    st_put_word(st_active_field_word, index);
    st_put_word(st_parameter_index_word, index);
    main_object_select(control());
    enable_boxed_text();
    draw_parameter_row();
    disable_boxed_text();

    /* Copy the mapped string address from the selected label's TEDINFO. */
    unsigned char *tree = main_tree();
    short item = (short)(st_word(st_active_field_word) + channel_control);
    memcpy(item_spec(tree, column_heading), item_spec(tree, item), sizeof(uint32_t));
    /* Preserve the original fallback for a selection outside both banks. */
    if (st_word(st_selected_track_word) > last_control_track)
        st_write_pointer(atari_mem + st_song_position_ptr, (const void *)(uintptr_t)clab_trap8);
    objc_draw((struct OBJECT *)tree, column_heading, 0, st_word(st_work_x_word), st_word(st_work_y_word),
              st_word(st_work_width_word), st_word(st_work_height_word));
    return restore_mouse_shape(redraw_track_rows());
}

static short input_parameter(short previous, short step)
{
    int offset = st_word(st_active_field_word) * field_stride;
    unsigned char *descriptor = atari_mem + st_field_table_word + offset;
    short top = (short)(st_word(st_track_label_y_word) + st_word(st_font_height_word) * st_word(st_active_field_word));
    short value = (short)change_field_value(previous, step, (long)st_address(descriptor), st_word(st_track_label_x_word),
                                            top, parameter_left(parameter_indent),
                                            track_top(st_word(st_selected_track_word)), 0, 0, 0);
    if (st_word(st_clicks_word) == double_click && st_word(st_screen_flags_word) == 1)
        st_put_word(st_screen_flags_word, edited_page);
    return value;
}

/* Store the new value in the track header and carry out its side effects
   (quantize, groove, output name, loop marker). In pattern 0 the header is also
   copied to object 0 through the record buffer. */
static void update_header(short object, bool populated, short previous, short value)
{
    object_header_set(active_field(st_field_offsets_word), st_word(st_selected_track_word),
                      st_word(st_selected_pattern_word), value);
    short item = control();
    set_decoded(st_loop_update_ptr, item == delay_control || item == loop_control);
    if (item == grid_control && value != previous)
        set_track_quantize(object, previous, value);
    if (control() == groove_control && value != previous)
        apply_track_quantize(object, value, 0, 0);

    int flags = st_end_notes_fields_word + st_word(st_active_field_word) * 2;
    if (be_read16(atari_mem + flags))
        set_decoded(st_end_notes_ptr, populated ? object : record_buffer);
    if (!populated && st_word(st_selected_pattern_word)) {
        copy_object_header(default_object, record_buffer);
        st_put_word(st_panel_input_word, refresh_input);
    }
    if (!st_word(st_selected_pattern_word)) {
        short target = object_number(st_word(st_selected_track_word), 0);
        copy_object_header(target, record_buffer);
        copy_object_header(record_buffer, default_object);
    }
    if (control() == channel_control) {
        enable_boxed_text();
        redraw_track_output_name();
        disable_boxed_text();
        set_decoded(st_record_output_ptr, st_word(st_record_base_word));
    }
    if (control() == loop_control) {
        apply_loop_length_to_object(object, value);
        set_decoded(st_end_notes_ptr, object);
    }
}

/* Modifier keys choose the scope: Alternate matching_channels, either Shift
   all_channels, Alternate+left Shift whole_song, anything else none. */
static short edit_scope(void)
{
    read_shift_state();
    switch (st_word(st_event_keys_word)) {
    case alternate_key: return matching_channels;
    case 1:
    case 2: return all_channels;
    case alternate_key | 2: return whole_song;
    default: return 0;
    }
}

/* 0x11EDD4 edit_track_parameter */
short edit_track_parameter(short index, short step)
{
    if (index >= parameter_rows)
        index = parameter_rows - 1;
    if (index < 0)
        index = 0;
    if (index != st_word(st_active_field_word))
        return choose_parameter(index);
    if (!st_word(st_selected_pattern_word) && control() == channel_control)
        return 0;

    short object = current_object_number();
    bool populated = object_has_data(object) != 0;
    bool ghost = control() == ghost_control;
    short previous = selected_header(active_field(st_field_offsets_word));
    if (ghost && ((populated && !previous) || !st_word(st_selected_pattern_word)))
        return 0;

    short result = hide_mouse();
    if (ghost) {
        /* Stepping below the first link removes it through the undo path. */
        if (populated && previous == first_track && step < 0) {
            save_track_for_undo();
            enable_boxed_text();
            redraw_parameter_row();
            redraw_track_row();
            disable_boxed_text();
            return 0;
        }
        if (!populated) {
            if (step < 1)
                return result;
            short denied = check_edit_allowed();
            if (denied)
                return denied;
            if (!new_ghost_track(object, 1))
                return 0;
            previous = object_number(0, st_word(st_selected_pattern_word));
            st_put_word(st_redraw_tracks_word, 1);
            step = 0;
        }
        st_put_word(st_refresh_pending_word, 1);
        populated = object_has_data(object) != 0;
    }

    short value = input_parameter(previous, step);
    update_header(object, populated, previous, value);
    result = st_word(st_event_keys_word);
    if (result && st_word(st_field_input_word) == 1) {
        short scope = edit_scope();
        short bank = st_word(st_selected_pattern_word);
        if (st_word(st_selected_track_word) >= tracks_per_pattern)
            ++bank;
        apply_parameter_to_tracks(scope, previous, value, st_word(st_active_field_word),
                                  object_number(0, bank), tracks_per_pattern);
        result = (short)redraw_tracks_and_parameters();
    }
    return restore_mouse_shape(result);
}

/* 0x123704 redraw_parameter_row */
void redraw_parameter_row(void)
{
    hide_mouse();
    restore_mouse_shape(draw_parameter_row());
}
