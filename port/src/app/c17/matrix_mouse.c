/* In the matrix, the hit tick and the event address are different
   longwords. Keep the loader cursor intact while searching for a note. */
#include "matrix.h"
#include <stdlib.h>

enum {
    channel_mask = 15,
    last_mouse_tick = 0xffff0,
    hit_padding = 2,
    max_handle = 16,
    /* *_column: event list columns; *_shape: mouse forms; free_axis: both buttons held. */
    pitch_column = 3,
    velocity_column = 4,
    length_column = 5,
    move_shape = 5,
    resize_shape = 3,
    erase_button = 2,
    free_axis = 3,
    new_note_options = 3
};

/* 0x12C408 note_bar_column_at_mouse */
short note_bar_column_at_mouse(void)
{
    int offset = st_word(st_mouse_x_word) - st_word(st_grid_left_word);
    if (offset < 0 || offset / char_width >= st_word(st_pitch_count_word))
        return -1;
    return (short)(st_word(st_first_pitch_word) + offset / char_width);
}

/* 0x12B4C2 snap_matrix_cursor_position */
void snap_matrix_cursor_position(void)
{
    long grid = st_long(st_matrix_grid_long);
    if (!st_word(st_matrix_snap_word) || grid <= 0)
        return;
    /* Creator advances to the next grid line at three quarters. */
    long offset = (grid >> 2) + (st_long(st_cursor_tick_long) - matrix_start());
    st_put_long(st_cursor_tick_long, offset - pc_lmod(offset, grid) + matrix_start());
}

/* Tests the decoded note against the mouse row and records it as the hit. The lower quarter of the
   note (at most max_handle pixels) is the resize handle. A note off above the mouse on the first
   candidate shows a hint instead. */
static bool hit_note(short mouse_y, bool first)
{
    short status = decoded(st_status_ptr);
    short value = decoded(st_velocity_ptr);
    uint32_t address = st_cursor_value();
    long tick = position();
    st_put_long(st_hit_position_long, tick);
    short top = (short)(pc_ldiv(tick - matrix_start(), matrix_scale()) - hit_padding);
    if (!value) {
        if (first && mouse_y <= top)
            alert_from_text(1, atari_mem + st_release_hint_byte);
        return false;
    }
    if (mouse_y < top)
        return false;
    long duration = cursor_note_length();
    short height = (short)(pc_ldiv(duration, matrix_scale()) + 2 * hit_padding);
    short bottom = (short)(top + height);
    if (mouse_y > bottom)
        return false;
    int handle = height >> 2;
    if (handle > max_handle)
        handle = max_handle;
    st_put_word(st_resize_note_word, mouse_y >= (short)(bottom - handle));
    st_put_word(st_hit_status_word, status);
    st_put_word(st_hit_velocity_word, value);
    st_put_long(st_step_length_long, duration);
    st_put_long(st_hit_address_long, (long)address);
    return true;
}

/* 0x12C42C matrix_note_at_mouse */
short matrix_note_at_mouse(void)
{
    short mouse_y = (short)(st_word(st_mouse_y_word) - st_word(st_grid_top_word));
    short pitch = note_bar_column_at_mouse();
    if (mouse_y < 0 || pitch < 0 || matrix_scale() <= 0)
        return outside_matrix;

    st_put_word(st_prior_note_word, pitch);
    long tick = matrix_start() + (short)(matrix_scale() * mouse_y);
    st_put_long(st_cursor_tick_long, tick > last_mouse_tick ? first_bar : tick);
    long from = matrix_start() - matrix_lookback;
    uint32_t saved = st_cursor_value();
    bool first = true;
    short result = empty_cell;
    if (seek_event_position(from < 0 ? 0 : from, st_cell_pointer(st_object_events_ptr))) {
        do {
            if (position() > matrix_end())
                break;
            if ((decoded(st_status_ptr) & status_mask) == note_on && decoded(st_note_ptr) == pitch) {
                if (hit_note(mouse_y, first)) {
                    result = note_hit;
                    break;
                }
                first = false;
            }
        } while (!next_event());
    }
    decode_at(saved);
    return result;
}

static void move_note(void)
{
    short last_x = st_word(st_mouse_x_word);
    short start_y = st_word(st_mouse_y_word);
    short mouse_y = start_y;
    short pitch = st_word(st_prior_note_word);
    if (!mouse_button_held(move_shape))
        return;
    update_matrix_cursor_line(erase_line, 0, 0, 0);
    bool horizontal = true;
    bool vertical = true;
    while (st_word(st_mouse_buttons_word)) {
        short current_x = st_word(st_mouse_x_word);
        /* The first movement beyond one pixel locks the drag axis.
           Holding both buttons releases the lock for the next sample. */
        if (horizontal && abs(current_x - last_x) > (int)vertical) {
            vertical = false;
            short target = note_bar_column_at_mouse();
            last_x = current_x;
            if (target > 0 && target != pitch) {
                select_event_column(pitch_column);
                st_run_cursor(st_decode_callback);
                change_note_and_matching_off(target);
                draw_cursor_event_value(1);
                update_preview_request();
                draw_note_bar_area(1);
                pitch = target;
            }
        }
        short current_y = st_word(st_mouse_y_word);
        if (vertical && abs(current_y - mouse_y) > (int)horizontal) {
            horizontal = false;
            select_event_column(0);
            short delta = (short)((current_y - start_y) * matrix_scale());
            st_put_long(st_cursor_tick_long, st_long(st_hit_position_long) + delta);
            snap_matrix_cursor_position();
            st_put_word(st_matrix_inhibit_word, 1);
            edit_event_position(typed_value, st_long(st_cursor_tick_long));
            st_put_word(st_matrix_inhibit_word, 0);
            mouse_y = current_y;
        }
        if (st_word(st_mouse_buttons_word) == free_axis)
            horizontal = vertical = true;
        read_mouse();
    }
}

static void resize_note(void)
{
    short start_y = st_word(st_mouse_y_word);
    short previous = start_y;
    if (!mouse_button_held(resize_shape))
        return;
    long length = st_long(st_step_length_long);
    update_matrix_cursor_line(erase_line, 0, 0, 0);
    while (st_word(st_mouse_buttons_word)) {
        short mouse_y = st_word(st_mouse_y_word);
        if (previous != mouse_y) {
            select_event_column(length_column);
            st_put_word(st_matrix_inhibit_word, 1);
            edit_note_length(typed_value, length + (short)((mouse_y - start_y) * matrix_scale()));
            st_put_word(st_matrix_inhibit_word, 0);
            previous = mouse_y;
        }
        read_mouse();
    }
}

static void velocity_click(long address)
{
    if (st_cursor_value() != (uint32_t)address)
        goto_event_position(address, 0);
    else if (st_word(st_event_column_word) == velocity_column)
        edit_event_field(mouse_value_step());
    else
        select_event_column(velocity_column);
    update_preview_request();
}

/* A click on an empty cell previews the pitch; a right click (erase_button) also inserts a note there,
   using the status and velocity of the last note hit, unless the velocity option is on. */
static void empty_click(void)
{
    short status = st_word(st_hit_status_word);
    short pitch = st_word(st_prior_note_word);
    short value = st_word(st_hit_velocity_word);
    request_midi_event_preview(note_on, status, pitch, (char)value);
    if (st_word(st_mouse_buttons_word) != erase_button || st_word(st_matrix_option_word))
        return;
    snap_matrix_cursor_position();
    set_position(st_long(st_cursor_tick_long));
    set_decoded(st_flags_ptr, 0);
    set_decoded(st_status_ptr, note_on | (status & channel_mask));
    set_decoded(st_note_ptr, pitch);
    set_decoded(st_velocity_ptr, value);
    st_put_word(st_scroll_lock_word, 1);
    insert_event(0, new_note_options);
    st_put_word(st_scroll_lock_word, 0);
}

/* A click in the matrix. On a note: with the velocity option set it edits the velocity; otherwise the
   right button deletes the note, a click on its lower end changes its length and anywhere else drags
   it. While stopped the editor is left in step mode. */
void matrix_mouse_click(short step_mode)
{
    open_object_in_editor(-1);
    short result = matrix_note_at_mouse();
    if (result == outside_matrix)
        return;
    if (!decoded(st_run_ptr))
        step_mode = 1;
    if (result == empty_cell) {
        empty_click();
    } else {
        long address = st_long(st_hit_address_long);
        if (st_word(st_matrix_option_word)) {
            velocity_click(address);
            return;
        }
        st_put_word(st_scroll_lock_word, 1);
        goto_event_position(address, 0);
        st_put_word(st_scroll_lock_word, 0);
        update_preview_request();
        if (st_word(st_mouse_buttons_word) == erase_button)
            remove_cursor_event(1);
        else if (st_word(st_resize_note_word))
            resize_note();
        else
            move_note();
        graf_mouse(0, NULL);
    }
    set_decoded(st_step_mode_ptr, step_mode);
}
