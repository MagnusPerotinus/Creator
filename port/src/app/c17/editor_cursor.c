/* Move the selection within the visible rows until it reaches the
   middle. Beyond that point, scroll the rows underneath the cursor. */
#include "creator_c.h"
#include "services.h"
#include "editor_rows.h"

/* Stepping forward uses check_panic_key (event_filter.c): it moves the cursor to the next visible
   event and returns nonzero at the list's end or when interrupted. */
enum {
    scroll_step = 16,
    follow_limit = 8,
    loop_marker = 0x40,             /* status of the loop marker event (byte 0 = 0) */
    page_up = 0,
    page_down = 1,
    line_up = 2,
    line_down = 3,
    drag_shape = 6,                 /* graf_mouse THICK_CROSS */
    drag_threshold = 14,
    refresh_limit = 15,
    action_mask = 0xff,
    invalid_address = 0x25          /* error code for the loader status word */
};

static void count_motion(void)
{
    st_put_word(st_motion_word, st_word(st_motion_word) + 1);
}

/* 0x111BB8 invert_editor_selection */
void invert_editor_selection(void)
{
    hide_mouse();
    if (st_word(st_editor_open_word) == 1)
        invert_event_column();
    else
        invert_event_row();
}

/* 0x111B94 refresh_editor_cursor_selection */
void refresh_editor_cursor_selection(void)
{
    if (st_word(st_editor_open_word) == 1) {
        restore_mouse_shape(preview_and_invert_event_column());
    } else {
        invert_event_row();
        restore_mouse_shape(show_cursor_arrange_entry());
    }
}

/* 0x125908 notify_editor_cursor_move */
void notify_editor_cursor_move(void)
{
    notify_editors(decoded(st_step_mode_ptr) ? 0 : 3);
}

static void finish_scroll(void)
{
    if (st_word(st_editor_open_word) == 1)
        notify_editor_cursor_move();
    else
        refresh_column_patterns();
    refresh_editor_cursor_selection();
}

/* 0x125874 arrange_cursor_step */
void arrange_cursor_step(short direction)
{
    int row = st_word(st_cursor_row_word) + (direction > 0 ? 1 : -1);
    if (row < 0 || row > st_word(st_visible_rows_word) || (int32_t)row_address(row) <= 0)
        return;
    invert_editor_selection();
    st_put_word(st_cursor_row_word, row);
    st_set_cursor(row_address(row));
    update_layout_row();
    if (st_word(st_editor_open_word) == 1)
        notify_editor_cursor_move();
    refresh_editor_cursor_selection();
    count_motion();
}

/* 0x12586A arrange_cursor_forward */
void arrange_cursor_forward(void)
{
    arrange_cursor_step(1);
}

/* 0x125900 arrange_cursor_backward */
void arrange_cursor_backward(void)
{
    arrange_cursor_step(-1);
}

/* Scroll the list up one row and append the event after the last row (or an empty row). */
static bool append_row(bool first_scroll)
{
    short row = st_word(st_cursor_row_word);
    short last = st_word(st_visible_rows_word);
    uint32_t bottom = row_address(last);
    bool available = false;
    if ((int32_t)bottom > 0) {
        st_set_cursor(bottom);
        if (is_continuation_event())
            advance_to_last_extension();
        available = !check_panic_key();
        if (!available && row == last)
            return false;
    } else if (row == last || !row_address(row + 1)) {
        return false;
    }

    if (first_scroll)
        invert_editor_selection();
    if (last)
        scroll_rows(true);
    if (available)
        draw_editor_row_with_background(st_word(st_arrange_x_word), row_baseline(last));
    else
        draw_empty_editor_row(st_word(st_arrange_x_word), row_baseline(last));
    for (int index = 0; index < last; ++index)
        set_row_address(index, row_address(index + 1));
    set_row_address(last, available ? st_cursor_value() : 0);
    st_set_cursor(row_address(row));
    count_motion();
    update_layout_row();
    return true;
}

/* 0x125926 editor_cursor_down: above the middle row move the cursor; below it scroll. While playback
   is followed (st_follow_long) it scrolls up to 8 rows at once until the next event is due, stopping
   at a loop marker. */
void editor_cursor_down(void)
{
    if (st_word(st_arrange_view_word)) {
        scroll_event_list(scroll_step);
        return;
    }
    if (st_word(st_cursor_row_word) < st_word(st_half_rows_word)) {
        arrange_cursor_forward();
        return;
    }

    for (int step = 0; ; ++step) {
        if (!append_row(!step)) {
            if (!step)
                return;
            break;
        }
        long follow = st_long(st_follow_long);
        if (!follow)
            break;
        const unsigned char *event = st_pointer(st_cursor_value());
        if (!event[0] && (event[1] & status_mask) == loop_marker) {
            set_decoded(st_step_mode_ptr, 1);
            break;
        }
        int row = st_word(st_cursor_row_word);
        if (row >= st_word(st_visible_rows_word) || step >= follow_limit)
            break;
        const unsigned char *next = st_pointer(row_address(row + 1));
        if (!next || (next[0] & continuation) || packed_tick(next) >= follow)
            break;
    }
    finish_scroll();
}

/* 0x125B0E editor_cursor_up */
void editor_cursor_up(void)
{
    if (st_word(st_arrange_view_word)) {
        scroll_event_list(-scroll_step);
        return;
    }
    short row = st_word(st_cursor_row_word);
    if (row > st_word(st_half_rows_word)) {
        arrange_cursor_backward();
        return;
    }

    bool available = false;
    uint32_t top = row_address(0);
    if ((int32_t)top > 0) {
        st_set_cursor(top);
        available = !previous_filtered_event();
        if (available && decoded(st_flags_ptr) && back_up_editor_event_cursor())
            st_run_cursor(st_decode_callback);
        if (!available && !row)
            return;
    } else if (!row || !row_address(row - 1)) {
        return;
    }

    invert_editor_selection();
    if (st_word(st_visible_rows_word))
        scroll_rows(false);
    for (int index = st_word(st_visible_rows_word); index > 0; --index)
        set_row_address(index, row_address(index - 1));
    if (available)
        draw_editor_row_with_background(st_word(st_arrange_x_word), st_word(st_arrange_y_word));
    else
        draw_empty_editor_row(st_word(st_arrange_x_word), st_word(st_arrange_y_word));
    set_row_address(0, available ? st_cursor_value() : 0);
    st_set_cursor(row_address(row));
    update_layout_row();
    finish_scroll();
    count_motion();
}

/* 0x111C44 editor_cursor_up_callback */
void editor_cursor_up_callback(void)
{
    editor_cursor_up();
}

/* 0x111C4C editor_cursor_down_callback */
void editor_cursor_down_callback(void)
{
    editor_cursor_down();
}

/* 0x123E5E page_editor_cursor */
void page_editor_cursor(short direction)
{
    short editor = st_word(st_editor_open_word);
    if (editor != 0 && editor != 1)
        return;
    st_run_cursor(st_decode_callback);
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return;
    set_decoded(st_step_mode_ptr, 1);
    if (direction == line_up)
        editor_cursor_up();
    else if (direction == line_down)
        editor_cursor_down();
    else if (direction == page_up || direction == page_down) {
        for (int rows = st_word(st_visible_rows_word); rows > 0; --rows) {
            if (direction == page_up)
                previous_filtered_event();
            else
                check_panic_key();
        }
        draw_editor_view(0);
    }
}

/* 0x10D992 drag_editor_cursor: while the left button is held, move the cursor by half the mouse's
   vertical distance; jumps of 14 rows or more redraw the whole list instead of scrolling. */
void drag_editor_cursor(void)
{
    st_run_cursor(st_decode_callback);
    short origin = st_word(st_mouse_y_word);
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return;
    short moved = 0;
    graf_mouse(drag_shape, NULL);
    set_decoded(st_step_mode_ptr, 1);
    do {
        short target = (short)((short)(st_word(st_mouse_y_word) - origin) / 2);
        int distance = target - moved;
        if (distance >= drag_threshold || distance <= -drag_threshold) {
            if (st_word(st_arrange_view_word)) {
                st_put_word(st_mouse_buttons_word, 3);
                scroll_event_list(distance > 0 ? scroll_step : -scroll_step);
            } else {
                for (; moved < target; ++moved)
                    check_panic_key();
                for (; moved > target; --moved)
                    previous_filtered_event();
                if (decoded(st_flags_ptr) && back_up_editor_event_cursor())
                    st_run_cursor(st_decode_callback);
                draw_editor_view(0);
            }
        } else if (distance > 0) {
            ++moved;
            editor_cursor_down();
        } else if (distance < 0) {
            --moved;
            editor_cursor_up();
        }
        if (moved == target || st_word(st_motion_word) > refresh_limit) {
            st_put_word(st_edit_interrupt_word, 0);
            if (st_word(st_motion_word)) {
                st_put_word(st_motion_word, 0);
                refresh_editor_list_slider();
            }
        }
        read_mouse();
    } while (st_word(st_mouse_buttons_word) == 1);
    graf_mouse(0, NULL);
}

static void remember_tick(void)
{
    st_put_word(st_step_pending_word, 1);
    st_put_long(st_cursor_tick_long, position());
}

/* 0x10EB38 select_event_row */
short select_event_row(short column, short row)
{
    st_put_word(st_digit_timeout_word, 0);
    st_put_word(st_motion_word, 1);
    st_put_word(st_cached_word, 0);
    if (row < 0)
        row = 0;
    if (row > st_word(st_visible_rows_word))
        row = st_word(st_visible_rows_word);
    if (row < 0 || (int32_t)row_address(row) <= 0)
        return 0;
    invert_editor_selection();
    st_put_word(st_event_column_word, column);
    st_put_word(st_cursor_row_word, row);
    decode_at(row_address(row));
    remember_tick();
    update_layout_row();
    short result = 0;
    if (st_word(st_editor_open_word) == 1) {
        invert_event_column();
        notify_editors(0);
    } else {
        result = invert_event_row();
    }
    restore_mouse_shape(result);
    return 1;
}

/* 0x126084 goto_event_position: put the cursor on the event at `address`. Mode (low byte of action)
   0 selects it in place when it is visible; 2 compacts the object first, 3 sorts it first. */
short goto_event_position(long address, short action)
{
    int mode = action & action_mask;
    if (address > st_long(st_editor_end_long))
        count_events();
    if (address > st_long(st_editor_end_long)) {
        address = st_long(st_editor_end_long);
        form_alert(1, (const char *)atari_mem + st_beyond_end_text);
    }
    if (address < st_long(st_object_events_ptr) || address > st_long(st_editor_end_long) || (address & 1)) {
        set_decoded(st_loader_status_ptr, invalid_address);
        form_alert(1, (const char *)atari_mem + st_bad_address_text);
        return 0;
    }
    if (!mode) {
        for (short row = 0; row <= st_word(st_visible_rows_word); ++row) {
            if (row_address(row) == (uint32_t)address) {
                select_event_row(st_word(st_event_column_word), row);
                return 0;
            }
        }
    }
    decode_at((uint32_t)address);
    remember_tick();
    st_put_word(st_cursor_row_word, st_word(st_half_rows_word));
    if (mode == 2 && compact_and_count(st_word(st_working_object_word)))
        seek_matching_decoded_event(st_word(st_working_object_word));
    if (mode == 3)
        svc_1E(st_cell_pointer(st_object_events_ptr));
    if (mode && mode == action && st_word(st_hyper_enabled_word))
        dispatch_list_editor_update(1);
    draw_editor_view(st_word(st_grid_action_word));
    st_put_word(st_list_dirty_word, 0);
    st_put_word(st_grid_action_word, 0);
    return 1;
}
