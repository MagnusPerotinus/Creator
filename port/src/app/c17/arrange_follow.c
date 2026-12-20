/* Follow playback with a horizontal XOR line and move within one column. */
#include "arrange_graphics.h"

enum { playhead_inset = 2, playhead_trim = 5 };

static void toggle_playhead(void)
{
    draw_field_frame_xor(st_word(st_playhead_x_word), st_word(st_playhead_y_word),
                         st_word(st_playhead_width_word), st_word(st_playhead_height_word));
}

/* 0x11C5A4 scroll_arrange_view: the playhead line, drawn in XOR like the drag frame. follow_tick
   moves it to `tick` (in Arrange mode the cursor follows the playing entry too); the other actions
   are those of update_arrange_drag_frame. */
void scroll_arrange_view(short action, long tick)
{
    if (action == follow_tick) {
        if (st_word(st_playhead_x_word) != frame_hidden &&
            st_word(st_playhead_y_word) == (short)(arrange_position_to_y(tick) + 1))
            return;
        hide_mouse();
        scroll_arrange_view(erase_frame, 0);
        if (song_header_get(arrange_setting))
            follow_arrange_column_position();
        hide_mouse();
        scroll_arrange_view(move_frame, tick);
        restore_mouse_shape(0);
        return;
    }
    if (action < erase_frame || action > show_frame)
        return;
    if ((action == erase_frame || action == move_frame) && st_word(st_playhead_x_word) != frame_hidden)
        toggle_playhead();
    if (action == erase_frame || action == reset_frame) {
        st_put_word(st_playhead_x_word, frame_hidden);
        return;
    }
    short row = (short)(arrange_position_to_y(tick) + 1);
    if (row >= area_bottom())
        row = (short)(area_bottom() - 1);
    if (row < st_word(st_area_y_word))
        row = st_word(st_area_y_word);
    st_put_word(st_playhead_x_word, st_word(st_area_x_word) + playhead_inset);
    st_put_word(st_playhead_y_word, row);
    st_put_word(st_playhead_width_word, st_word(st_area_width_word) - playhead_trim);
    st_put_word(st_playhead_height_word, -1);
    toggle_playhead();
}

/* Select the entry of `column` at the song position by faking a click there. */
static void click_column(short column)
{
    st_put_word(st_mouse_buttons_word, 0);
    st_put_word(st_mouse_x_word, arrange_column_x(column) + 3);
    st_put_word(st_mouse_y_word, arrange_position_to_y(song_position()) + 3);
    arrange_view_click();
}

/* 0x11C6A4 follow_arrange_column_position */
void follow_arrange_column_position(void)
{
    unsigned char *entry = cursor_entry_address();
    short mode = decoded(st_step_mode_ptr);
    if (packed_tick(entry) <= song_position() && song_position() < next_arrange_event_in_column(entry))
        return;
    click_column(entry_column(entry));
    set_decoded(st_step_mode_ptr, mode);
}

/* 0x11C886 navigate_arrange_entries */
void navigate_arrange_entries(short forward)
{
    if (st_word(st_midi_panel_word))
        return;
    if (!st_word(st_arrange_view_word)) {
        if (forward)
            editor_cursor_down_callback();
        else
            editor_cursor_up_callback();
    } else {
        unsigned char *previous = cursor_entry_address();
        short column = entry_column(previous);
        scroll_arrange_view(erase_frame, 0);
        do {
            if (forward ? check_panic_key() : previous_filtered_event()) {
                st_set_cursor(st_address(previous));
                break;
            }
        } while (entry_column(cursor_entry_address()) != column);
        st_put_long(st_row_entries_ptr, (long)st_cursor_value());
        if (scroll_to_cursor_event()) {
            redraw_arrange_window();
        } else {
            redraw_arrange_row(previous);
            redraw_arrange_row(cursor_entry_address());
        }
    }
    locators_to_arrange_entry(1);
}

/* 0x11C996 simulate_arrange_view_click */
void simulate_arrange_view_click(short step)
{
    if (!st_word(st_arrange_view_word))
        return;
    int delta = paired_tracks() ? 2 * step : step;
    click_column((short)((entry_column(cursor_entry_address()) + delta) & column_mask));
    set_decoded(st_step_mode_ptr, 0);
}

/* 0x11C504 scroll_view_to_position */
void scroll_view_to_position(long tick)
{
    short row = arrange_position_to_y(tick);
    if (st_word(st_midi_panel_word))
        return;
    init_arrange_area();
    short top = st_word(st_area_y_word);
    if ((row < top || row >= (short)(area_bottom() - ruler_margin)) && !st_word(st_mouse_buttons_word)) {
        long anchor = snap_tick(tick, 0, 0);
        st_put_long(st_arrange_origin_long, top - pc_ldiv(anchor + scale() / 2, scale()));
        st_put_word(st_scroll_pending_word, 1);
        redraw_arrange_window();
        st_put_word(st_scroll_pending_word, 0);
        st_put_word(st_screen_flags_word, 0);
    }
    scroll_arrange_view(follow_tick, tick);
}
