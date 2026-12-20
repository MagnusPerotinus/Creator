/* Pick a row with the drawing geometry, then dispatch the gesture. */
#include "arrange_graphics.h"

/* right_button and both_pressed are mouse button masks; scrub_button is main page button 0x3d
   (pause_button in main_buttons.h), pressed to start and again to stop playback while scrubbing. */
enum { right_button = 2, both_pressed = 3, scrub_button = 0x3d, mouse_tick_limit = 0xfff00,
       number_width = 20, paired_width = 42, number_height = 19, lower_gap = 6, insert_grab = 8 };

/* 0x11BD68 arrange_row_hit_test */
void arrange_row_hit_test(short left, short top, short width, void *entry, short bottom, short offset, short tail)
{
    (void)offset;
    (void)tail;
    short right = (short)(left + width);
    if (mouse_y() < top || mouse_y() >= bottom || mouse_x() < left || mouse_x() >= right)
        return;
    st_write_pointer(atari_mem + st_arrange_hit_ptr, entry);
    st_put_word(st_arrange_drag_x_word, left);
    st_put_word(st_arrange_drag_y_word, top);
    /* Store opposite edges until a drag starts. */
    st_put_word(st_arrange_drag_width_word, right);
    st_put_word(st_arrange_drag_height_word, bottom);
}

/* 0x11BDB8 arrange_column_at_mouse */
short arrange_column_at_mouse(void)
{
    int distance = (short)(mouse_x() - st_word(st_area_x_word) - ruler_width);
    int column = distance / column_pitch;
    if (column < 0)
        column = 0;
    if (column >= columns)
        column = columns - 1;
    return (short)(paired_tracks() ? column & 2 : column);   /* 32 tracks: only columns 0 and 2 */
}

/* 0x11BDEC arrange_tick_at_mouse */
long arrange_tick_at_mouse(void)
{
    long tick = pc_lmul(mouse_y() - st_long(st_arrange_origin_long), scale());
    if (tick < 0)
        return 0;
    return tick > mouse_tick_limit ? mouse_tick_limit : tick;
}

static unsigned char *pick_row(void)
{
    st_put_long(st_arrange_hit_ptr, 0);
    for_each_arrange_row(0, arrange_row_hit_test);
    return st_cell_pointer(st_arrange_hit_ptr);
}

/* Is the mouse on the pattern number in the hit box's upper right corner? */
static bool on_pattern_number(unsigned char *hit)
{
    short offset = (short)pc_ldiv(arrange_next_relative_position(hit), scale());
    short top = st_word(st_arrange_drag_y_word);
    if (offset < 0)
        top = (short)(top - offset);
    short right = st_word(st_arrange_drag_width_word);
    short bottom = (short)(st_word(st_arrange_drag_height_word) - lower_gap);
    short limit = (short)(top + number_height);
    if (bottom > limit)
        bottom = limit;
    short left = (short)(right - (paired_tracks() ? paired_width : number_width));
    return mouse_x() > left && mouse_x() <= right && mouse_y() >= top && mouse_y() < bottom;
}

/* Right click on empty space: insert the selected pattern there and, if the new box is under the
   mouse, drag it at once (both_buttons lets mouse_button_held accept either button). */
static void insert_at_mouse(void)
{
    short previous = (short)(cursor_entry_address()[record_size - 1] & channel_mask);
    short column = arrange_column_at_mouse();
    void *entry = duplicate_arrange_entry(arrange_tick_at_mouse(), st_word(st_selected_pattern_word), column);
    st_set_cursor(st_address(entry));
    if (column == previous)
        redraw_arrange_column(column);
    else
        redraw_arrange_view();
    st_put_word(st_mouse_y_word, mouse_y() + insert_grab);
    if (pick_row() == cursor_entry_address()) {
        st_put_word(st_mouse_buttons_word, both_buttons);
        drag_arrange_entry();
    }
}

/* 0x11BE1E arrange_view_click: ruler click, step the pattern number of the cursor entry, insert
   (right button), delete (Alternate+Shift), select, rename (double click) or drag. */
void arrange_view_click(void)
{
    if (mouse_x() < (short)(st_word(st_area_x_word) + ruler_margin)) {
        arrange_ruler_click();
        return;
    }
    set_decoded(st_step_mode_ptr, 1);
    unsigned char *hit = pick_row();
    unsigned char *previous = cursor_entry_address();
    if (hit && on_pattern_number(hit)) {
        if (hit == previous) {
            short step = mouse_value_step();
            *hit = (unsigned char)step_field_value((signed char)*hit, step, atari_mem + st_arrange_step_long);
            redraw_arrange_row(hit);
            set_decoded(st_relocate_ptr, relocation_mask);
            if (arrange_pattern_coupled_while_stopped())
                select_pattern((signed char)*hit, 0);
            return;
        }
    } else {
        if (st_word(st_mouse_buttons_word) == right_button) {
            insert_at_mouse();
            return;
        }
        if (!hit)
            return;
        if ((st_word(st_event_keys_word) & (alternate_key | shift_keys)) > alternate_key) {   /* Alternate + Shift */
            st_set_cursor(st_address(hit));
            delete_arrange_event();
            return;
        }
    }
    if (hit != previous) {
        st_set_cursor(st_address(hit));
        redraw_arrange_row(previous);
        redraw_arrange_row(cursor_entry_address());
        if (!st_word(st_mouse_buttons_word))
            return;
    }
    if (st_word(st_clicks_word) == 2)
        edit_arrange_entry_name();
    else
        drag_arrange_entry();
}

/* No modifier: set the song position. With a modifier the left button sets the left locator,
   the right button the right one. */
static void set_ruler_position(long tick)
{
    scroll_arrange_view(move_frame, tick);
    if (!st_word(st_event_keys_word)) {
        set_song_position(tick);
        return;
    }
    if (st_word(st_mouse_buttons_word) == 1)
        header_position_set(locator_setting, tick - first_bar);
    else
        header_position_set(header_setting, tick - first_bar - 1);
    redraw_locators_and_apply_transport();
}

/* 0x11C71A arrange_ruler_click: drag along the ruler to set the position or a locator. The right
   button alone scrubs unsnapped under internal sync; pressing both buttons leaves playback running. */
void arrange_ruler_click(void)
{
    short saved70 = decoded(st_scrub_70_ptr);
    short saved72 = decoded(st_scrub_72_ptr);
    bool scrub = st_word(st_mouse_buttons_word) == right_button && !st_word(st_event_keys_word);
    bool started = false;
    if (scrub) {
        select_internal_sync();
        started = !decoded(st_run_ptr);
        if (started)
            main_button_command(scrub_button);
        set_decoded(st_scrub_72_ptr, 0);
        set_decoded(st_scrub_70_ptr, 0);
    }
    long previous = 0;
    do {
        auto_scroll_arrange_drag();
        hide_mouse();
        long tick = arrange_tick_at_mouse();
        if (!scrub)
            tick = snap_tick(tick, 1, 0);
        st_put_word(st_boxed_text_word, 1);
        if (previous != tick) {
            set_ruler_position(tick);
            previous = tick;
        }
        draw_position_fields();
        if (!st_word(st_event_keys_word))
            scroll_view_to_position(song_position());
        draw_track_meters(0);
        if (scrub && st_word(st_mouse_buttons_word) == both_pressed)
            break;
    } while (read_mouse());
    st_put_word(st_boxed_text_word, 0);
    restore_mouse_shape(draw_locators());
    set_decoded(st_step_mode_ptr, 0);
    if (scrub) {
        if (st_word(st_mouse_buttons_word) != both_pressed) {
            if (started)
                main_button_command(scrub_button);
            restore_sync_mode();
        }
        set_decoded(st_scrub_70_ptr, saved70);
        set_decoded(st_scrub_72_ptr, saved72);
    }
    wait_mouse_release();
}
