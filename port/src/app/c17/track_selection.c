/* Track numbers are zero-based. The second bank shares the first
   bank's pattern number when the page shows 32 tracks. */
#include "pattern_panel.h"

/* force_row: added to a row, the row is reselected even if unchanged.
   no_slot: st_published_track_ptr value when the pattern has no arrangement slot.
   repeat_delay, repeat_rate: Kbrate key repeat values.
   pending_repaint, selected_page: main page redraw flags (st_screen_flags_word). */
enum {
    force_row = 0x40,
    no_slot = 0x45,
    left_button = 1,
    right_button = 2,
    ghost_field = 20,
    number_indent = -19,
    number_skip = 4,
    repeat_delay = 11,
    repeat_rate = 6,
    pending_repaint = 8,
    selected_page = 5,
    solo_slot_mask = 0x7fff
};

/* 0x11E45C select_track_by_object */
void select_track_by_object(short object_index)
{
    if (object_index < tracks_per_pattern)
        return;
    short track = (short)(object_index % tracks_per_pattern);
    short pattern = (short)(object_index / tracks_per_pattern - 1);
    if (st_word(st_last_row_word) >= tracks_per_pattern && pattern == st_word(st_selected_pattern_word) + 1) {
        track = (short)(track + tracks_per_pattern);
        --pattern;
    }
    change_pattern(pattern);
    redraw_track_list_rows(track);
}

/* 0x10B3CC current_track_object */
short current_track_object(void)
{
    short slot = arrange_column_slot(st_word(st_selected_pattern_word));
    return slot ? (short)(slot + st_word(st_selected_track_word)) : 0;
}

/* 0x11E8B0 publish_current_track_object */
void publish_current_track_object(void)
{
    short slot = current_track_object();
    set_decoded(st_published_track_ptr, slot ? slot : no_slot);
}

/* 0x11E8D4 select_object_and_refresh */
void select_object_and_refresh(short object_index)
{
    svc_28(object_index);
    refresh_object_and_redraw();
}

/* While recording: a left click selects in patterns other than 0; a right
   click, or any click with record select on, does not. */
static bool can_select_row(void)
{
    short buttons = st_word(st_mouse_buttons_word);
    if (buttons == left_button && st_word(st_selected_pattern_word))
        return true;
    return buttons != right_button && (!buttons || !decoded(st_record_select_ptr));
}

static short row_top(short row)
{
    return (short)(track_top(row) - st_word(st_text_cell_word));
}

static void highlight_track(short row)
{
    short previous = st_word(st_selected_track_word);
    hide_mouse();
    set_font_for_32_tracks();
    if (previous <= st_word(st_last_row_word)) {
        invert_rectangle(parameter_left(number_indent), row_top(previous),
                         st_word(st_track_width_word), st_word(st_track_height_word));
        draw_track_flags(previous);
    }
    st_put_word(st_selected_track_word, row);
    fill_rectangle(parameter_left(number_indent), row_top(row), st_word(st_track_width_word),
                   st_word(st_track_height_word));
    enable_boxed_text();
    st_put_word(st_redraw_depth_word, 1);
    draw_track_row();
    st_put_word(st_redraw_depth_word, 0);
    disable_boxed_text();
    restore_parameter_font();
    Kbrate(repeat_delay, repeat_rate);
    redraw_parameter_column();
}

/* 0x11FA6E redraw_track_list_rows */
void redraw_track_list_rows(short row)
{
    short previous = current_object_number();
    bool force = row >= force_row;
    if (force)
        row = (short)(row - force_row);
    if (row > st_word(st_last_row_word))
        row = st_word(st_last_row_word);
    if (row < 0)
        row = 0;

    if (decoded(st_external_sync_ptr) || decoded(st_recording_ptr)) {
        if (!can_select_row()) {
            /* Instead, delete the record buffer's events whose channel nibble equals the row. */
            delete_events_of_channel(1, row, 0);
            return;
        }
        if (object_header_get(ghost_field, row, st_word(st_selected_pattern_word)))
            return;
    }
    if (st_word(st_screen_flags_word) == 1)
        st_put_word(st_screen_flags_word, selected_page);
    if (!force && row == st_word(st_selected_track_word))
        return;
    if (st_word(st_screen_flags_word))
        st_put_word(st_screen_flags_word, st_word(st_screen_flags_word) | pending_repaint);
    highlight_track(row);

    hide_mouse();
    draw_number_field(st_word(st_vdi_word), st_word(st_track_number_x_word), st_word(st_track_number_y_word),
                      (short)(st_word(st_selected_track_word) + 1), number_skip);
    short object = current_object_number();
    set_decoded(st_selected_object_ptr, object);
    short parameter = st_word(st_parameter_index_word);
    if (parameter && !object_has_data(object) && parameter != parameter_rows - 1)
        edit_field_by_index(0, 0);
    restore_mouse_shape(finish_recording(previous, object, 1));
    set_decoded(st_active_track_ptr, st_word(st_selected_track_word));
    if (decoded(st_solo_ptr) & solo_slot_mask)
        update_solo_track_slot();
}
