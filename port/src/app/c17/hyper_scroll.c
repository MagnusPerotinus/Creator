/* Time scrolling, cursor overlay and the sixteen-row vertical scrollbar. */
#include "hyper_edit.h"

enum {
    previous_page = 0x6300,  /* scan codes of keypad ( and ), without modifiers: one bar back / on */
    next_page = 0x6400,
    scroll_limit = 0xfd8f0,  /* the view does not scroll to positions from here on */
    leading_margin = 17,     /* no scroll while tick + 17 >= view start and tick + 32 < view end */
    trailing_margin = 32,
    minimum_thumb = 17,
    drag_scale = 18,
    hand_cursor = 3,         /* GEM POINT_HAND */
    xor_mode = 3,
    replace_mode = 1,
    redraw_toolbar = 6,      /* st_header_redraw_word value that redraws the header titles too */
    last_update = 25         /* highest notify_editors code */
};

/* 0x119A74 scroll_list_to_position */
short scroll_list_to_position(long tick)
{
    if (tick >= scroll_limit || (tick + leading_margin >= st_long(st_list_start_long)
                                 && tick + trailing_margin < st_long(st_list_end_long)))
        return 0;
    set_list_start_position(tick);
    redraw_list_editor();
    return 1;
}

static bool locate_marker(void)
{
    unsigned char *event = st_pointer(st_cursor_value());
    long tick = packed_tick(event);
    if (tick < st_long(st_list_start_long) || tick >= st_long(st_list_end_long))
        return false;
    locate_list_definition_and_rows();
    short first = definition()[0];
    short limit = (short)(first + st_word(st_list_visible_word));
    short index = find_list_row_for_event(first, limit > hyper_rows ? hyper_rows : limit, event);
    if (index < 0)
        return false;
    void *row = list_row_definition((short)(index - first));
    st_put_word(st_marker_x_word, grid_left());
    st_put_word(st_marker_bottom_word, row_bottom(index - first));
    st_write_pointer(atari_mem + st_marker_row_ptr, row);
    return next_event_for_list_row(tick + 1, event, row) != NULL;
}

static short invert_marker(void)
{
    unsigned char points[rectangle_bytes];
    short left = st_word(st_event_x_word);
    short bottom = st_word(st_marker_bottom_word);
    short handle = st_word(st_vdi_word);
    set_rectangle(points, left, bottom - st_word(st_bar_height_word) + 1, left + clipped_width() - 1, bottom);
    vswr_mode(handle, xor_mode);
    vr_recfl(handle, points);
    return vswr_mode(handle, replace_mode);
}

/* 0x119AAC toggle_list_marker */
void toggle_list_marker(short action)
{
    /* The 68000 table at 0x119ACE has the same displacement (0x44)
       for actions 2, 3 and 4. All three locate the cursor first. */
    if (action == marker_reset) {
        st_put_word(st_marker_visible_word, 0);
        return;
    }
    bool visible = st_word(st_marker_visible_word) != 0;
    if (action == marker_restore) {
        if (!visible)
            return;
        visible = false;
    } else {
        if (action < marker_blink || action > marker_repaint || !locate_marker())
            return;
        visible = !visible && action != marker_repaint;
    }
    st_put_word(st_marker_visible_word, visible);
    hide_mouse();
    if (visible && action == marker_invert) {
        restore_mouse_shape(invert_marker());
    } else {
        short left = st_word(st_marker_x_word);
        restore_mouse_shape(draw_list_row_bar(st_word(st_marker_bottom_word), (short)!visible, left,
                                              st_cell_pointer(st_marker_row_ptr), left, no_grid));
    }
}

/* 0x119C70 redraw_list_after_scroll */
void redraw_list_after_scroll(void)
{
    hide_mouse();
    draw_list_scrollbar();
    restore_mouse_shape(redraw_list_editor());
}

/* Make `first` the top row shown, limited so the last row still fills the pane. */
static void set_first_row(int first)
{
    if (first < 0)
        first = 0;
    if (first >= hyper_rows)
        first = hyper_rows - 1;
    definition()[0] = (unsigned char)first;
    compute_list_layout();
    int maximum = hyper_rows - st_word(st_list_visible_word);
    if (first > maximum) {
        definition()[0] = (unsigned char)(maximum > 0 ? maximum : 0);
        compute_list_layout();
    }
}

/* 0x119C86 drag_list_scrollbar */
/* A click above or below the thumb pages by the visible rows; on the thumb it drags. */
void drag_list_scrollbar(void)
{
    short start_y = st_word(st_mouse_y_word);
    short first = definition()[0];
    short height = (short)(st_word(st_list_height_word) - st_word(st_toolbar_height_word));
    if (height <= 0)
        return;
    if (st_word(st_thumb_height_word) < minimum_thumb)
        st_put_word(st_thumb_height_word, minimum_thumb);
    int top = st_word(st_list_y_word) + st_word(st_toolbar_height_word) + st_word(st_thumb_offset_word);
    if (start_y < top) {
        int prior = first - st_word(st_list_visible_word);
        definition()[0] = (unsigned char)(prior > 0 ? prior : 0);
    } else if (start_y > top + st_word(st_thumb_height_word)) {
        set_first_row(first + st_word(st_list_visible_word));
    } else {
        restore_mouse_shape(graf_mouse(hand_cursor, NULL));
        do {
            int delta = (short)((st_word(st_mouse_y_word) - start_y) * drag_scale);
            int previous = definition()[0];
            set_first_row(first + delta / height);
            if (previous != definition()[0])
                redraw_list_after_scroll();
            read_mouse();
        } while (st_word(st_mouse_buttons_word));
        hide_mouse();
        graf_mouse(0, NULL);
        return;
    }
    redraw_list_after_scroll();
}

/* 0x11AD48 list_page_scroll */
void list_page_scroll(short scan)
{
    if (scan != previous_page && scan != next_page)
        return;
    long start = st_long(st_list_start_long);
    position_to_bar((long)be_read32(st_cell_pointer(st_editor_origin_ptr)) + start);
    long duration = st_long(st_bar_ticks_long);
    set_list_start_position(scan == previous_page ? start - duration : start + duration);
    st_put_word(st_redraw_state_word, 1);
    redraw_list_editor();
}

static void follow_transport(void)
{
    if (st_word(st_list_drag_word)) {
        draw_editor_view((short)(st_word(st_list_drag_word) - 1));
        st_put_word(st_list_drag_word, 0);
    }
    toggle_list_marker(marker_blink);
    if (decoded(st_step_mode_ptr))
        return;
    long tick = song_position() - (long)be_read32(st_cell_pointer(st_transport_origin_ptr));
    if (tick > 0 && (tick < st_long(st_list_start_long) || tick >= st_long(st_list_end_long)))
        scroll_list_to_position(tick);
}

static void dispatch_click(void)
{
    toggle_list_marker(marker_restore);
    short row = list_row_at_mouse();
    st_put_word(st_list_mouse_row_word, row);
    if (row < -1)
        return;
    short column = list_column_at_mouse(row);
    st_put_word(st_list_mouse_column_word, column);
    hide_mouse();
    short step = mouse_value_step();
    list_editor_click(column, row, step);
    restore_mouse_shape(step);
}

/* 0x11ADAA dispatch_list_editor_update */
/* Hyper Edit's handler for the editor notification codes (notify_editors): follow the cursor, redraw,
   blink the cursor bar, follow the transport (10), mouse click (11), page keys (12), layout (13, 18, 19). */
void dispatch_list_editor_update(short action)
{
    if (action < 0 || action > last_update)
        return;
    /* The table at 0x11ADC8 sends 20..24 to the same return as 9. */
    // Numeric action codes follow the editor notification table in the ST image.
    // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)
    switch (action) {
    case 0:
    case 3:
        toggle_list_marker(marker_restore);
        scroll_list_to_position(position());
        toggle_list_marker(marker_invert);
        break;
    case 1:
    case 2:
    case 5:
    case 6:
    case 16:
    case last_update:
        if (action != 1)
            st_put_word(st_redraw_state_word, 1);
        if (!scroll_list_to_position(position())) {
            hide_mouse();
            restore_mouse_shape(redraw_list_editor());
        }
        break;
    case 4:
        interpret_byte_code();
        break;
    case 7:
    case 8:
        toggle_list_marker(marker_repaint);
        break;
    case 10:
        follow_transport();
        break;
    case editor_click:
        dispatch_click();
        break;
    case matrix_key:
        list_page_scroll((short)(st_word(st_scan_word) + (st_word(st_event_keys_word) != 0)));
        break;
    case redraw_layout:
    case 18:
    case 19:
        if (action != 19)
            st_put_word(st_header_redraw_word, redraw_toolbar);
        update_event_list_bounds();
        break;
    case 17:
        toggle_list_marker(marker_restore);
        toggle_list_marker(marker_blink);
        toggle_list_marker(marker_reset);
        break;
    default:
        break;
    }
    // NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
}
