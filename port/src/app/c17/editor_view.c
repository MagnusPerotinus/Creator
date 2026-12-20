/* Build the row address table around the selected event. Drawing and
   scrolling still use the same screen services as the generated editor. */
#include "creator_c.h"
#include "services.h"
#include "editor_rows.h"

enum {
    max_screen_y = 0x3f00,        /* arrange y positions are clamped to +-this many pixels */
    scroll_limit = 0xffeff,       /* last tick the arrange view scrolls forward to */
    lower_margin = 16,            /* pixels at the bottom of the area that count as off screen */
    center_offset = 64,           /* the cursor event is placed this far below the area top */
    arrange_blank_offset = 8,     /* byte offset into the blank line text pointers at st_blank_line_ptr */
    score_request = 0x2e,         /* trap #8 service 0x2E: message to the score task (svc_2E) */
    main_rows = 6,
    decoded_extra = 6             /* byte offset of the decoded word at 0x49F9E from the decoded velocity */
};

/* 0x113940 adjust_editor_event_counts */
void adjust_editor_event_counts(long count_change)
{
    st_put_long(st_edited_count_long, st_long(st_edited_count_long) + count_change);
    st_put_long(st_editor_end_long, st_long(st_editor_end_long) + count_change);
}

/* 0x1135D0 refresh_editor_list_slider */
void refresh_editor_list_slider(void)
{
    update_list_slider(0);
}

/* 0x11B6E6 arrange_position_to_y */
short arrange_position_to_y(long tick_position)
{
    long pixel = pc_ldiv(tick_position, st_word(st_arrange_scale_word));
    long screen = st_long(st_arrange_origin_long) + pixel;
    if (screen > max_screen_y)
        return max_screen_y;
    return screen < -max_screen_y ? -max_screen_y : (short)screen;
}

/* 0x11C938 scroll_to_cursor_event */
short scroll_to_cursor_event(void)
{
    long tick = (long)(be_read32(st_pointer(st_cursor_value())) & tick_mask);
    short pixel = arrange_position_to_y(tick);
    short top = st_word(st_area_y_word);
    short last = (short)(top + st_word(st_area_height_word) - lower_margin);
    if (pixel >= top && pixel <= last)
        return 0;
    short target = (short)(top + center_offset);
    st_put_long(st_arrange_origin_long, target - pc_ldiv(tick, st_word(st_arrange_scale_word)));
    return 1;
}

/* 0x112B5A center_list_on_cursor */
void center_list_on_cursor(short action)
{
    if (st_word(st_arrange_view_word))
        scroll_to_cursor_event();
    bool first = st_cursor_value() == (uint32_t)st_long(st_object_events_ptr);
    st_put_word(st_cursor_row_word, first ? 0 : st_word(st_half_rows_word));
    draw_editor_view(action);
}

/* 0x11B3B6 scroll_event_list */
short scroll_event_list(short direction)
{
    init_arrange_area();
    bool forward = direction > 0;
    if (forward) {
        short bottom = (short)(st_word(st_area_height_word) + st_word(st_area_y_word));
        long tick = pc_lmul(bottom - st_long(st_arrange_origin_long), st_word(st_arrange_scale_word));
        if (tick > scroll_limit)
            return (short)tick;
    }
    scroll_arrange_view(0, 0);
    long origin = st_long(st_arrange_origin_long);
    short top = st_word(st_area_y_word);
    if (st_word(st_mouse_buttons_word) == 3) { /* both buttons held: scroll a whole page */
        short height = st_word(st_area_height_word);
        origin += forward ? (short)-height : height;
        st_put_long(st_arrange_origin_long, origin > top ? top : origin);
        return redraw_arrange_window();
    }
    hide_mouse();
    short line = st_word(st_font_height_word);
    if (!forward && origin > top)
        return restore_mouse_shape(top);
    st_put_long(st_arrange_origin_long, forward ? origin - line : origin + line);
    scroll_rows(forward);
    short exposed = forward ? (short)(st_word(st_area_height_word) + top - line - 1) : top;
    redraw_arrange_rect(st_word(st_area_x_word), exposed, st_word(st_area_width_word), (short)(line + 1));
    update_column_patterns();
    return restore_mouse_shape(0);
}

/* 0x125F2A draw_list_rows_below */
void draw_list_rows_below(void)
{
    uint32_t saved = st_cursor_value();
    short result = hide_mouse();
    for (int row = st_word(st_cursor_row_word) + 1; row <= st_word(st_visible_rows_word); ++row) {
        result = (short)(row * 4);
        if (!check_panic_key()) {
            draw_editor_row_with_background(st_word(st_arrange_x_word), row_baseline(row));
            set_row_address(row, st_cursor_value());
            if (st_word(st_line_state_word) == -1)
                result = (short)advance_to_last_extension();
        } else {
            draw_text_fast(st_word(st_arrange_x_word), row_baseline(row), st_cell_pointer(st_blank_line_ptr));
            set_row_address(row, 0);
        }
    }
    st_set_cursor(saved);
    if (st_word(st_editor_open_word) == 1)
        notify_editors(1);
    restore_mouse_shape(result);
}

/* Tell the other editors about the redraw. Action 0 only notifies them; with bit 2 set the score task
   and the matrix editor are refreshed instead of the usual editor notification. */
static void update_views(short action)
{
    if (!action) {
        notify_editors(0);
    } else {
        dispatch_list_editor_update(4);
        if (!(action & 2)) {
            notify_editors(1);
        } else {
            if (st_word(st_score_active_word))
                call_loader_when_song_allocated(score_request, 1);
            if (st_word(st_matrix_enabled_word))
                matrix_editor_click(1);
        }
    }
    draw_matrix_ruler();
}

static short draw_blank(int row, int offset)
{
    set_row_address(row, 0);
    void *text = st_read_pointer(atari_mem + st_blank_line_ptr + offset);
    return draw_text_fast(st_word(st_arrange_x_word), row_baseline(row), text);
}

static void remember_line(int row)
{
    set_row_address(row, st_cursor_value());
    if (st_word(st_line_state_word) == -1)
        advance_to_last_extension();
}

/* Draw the filtered events below the cursor row, then those above it walking backwards. Rows past
   the end of the list (or after a panic key) get a blank line and a zero row address. */
static void draw_neighbors(uint32_t selected, int blank)
{
    bool more = true;
    int row = st_word(st_cursor_row_word);
    for (int index = row + 1; index <= st_word(st_visible_rows_word); ++index) {
        if (more && !check_panic_key()) {
            draw_event_line(st_word(st_arrange_x_word), row_baseline(index));
            remember_line(index);
        } else {
            more = false;
            draw_blank(index, blank);
        }
    }
    st_set_cursor(selected);
    more = true;
    for (int index = row - 1; index >= 0; --index) {
        if (!previous_filtered_event() && more) {
            if (decoded(st_flags_ptr) && back_up_editor_event_cursor())
                st_run_cursor(st_decode_callback);
            draw_event_line(st_word(st_arrange_x_word), row_baseline(index));
            set_row_address(index, st_cursor_value());
        } else {
            more = false;
            draw_blank(index, blank);
        }
    }
}

/* 0x125C6E draw_editor_view */
short draw_editor_view(short action)
{
    /* The sixth decoded word at 0x49F9E survives a redraw of a normal
       event. Extensions instead use the word from the fresh decode. */
    unsigned char *extra = st_cell_pointer(st_velocity_ptr) + decoded_extra;
    uint16_t saved_extra = be_read16(extra);
    refresh_editor_list_slider();
    int blank = 0;
    if (st_word(st_editor_open_word) == 1) {
        update_views(action);
    } else if (st_word(st_arrange_view_word)) {
        return redraw_arrange_window();
    } else {
        blank = arrange_blank_offset;
    }

    uint32_t saved = st_cursor_value();
    hide_mouse();
    st_run_cursor(st_decode_callback);
    short result = 0;
    if (position() >= tick_mask && !decoded(st_flags_ptr)) {
        for (int row = 0; row <= st_word(st_visible_rows_word); ++row)
            result = draw_blank(row, blank);
    } else {
        draw_cursor_event_line();
        remember_line(st_word(st_cursor_row_word));
        draw_neighbors(saved, blank);
        decode_at(saved);
        update_layout_row();
        if (!decoded(st_flags_ptr))
            be_write16(extra, saved_extra);
        if (st_word(st_editor_open_word) == 1) {
            result = invert_event_column();
        } else {
            invert_event_row();
            st_put_word(st_main_drawn_word, !st_long(st_editor_view_long) && st_word(st_cursor_row_word) < main_rows);
            clear_arrange_list_area();
            refresh_column_patterns();
        }
    }
    return restore_mouse_shape(result);
}

/* 0x125C64 redraw_editor */
short redraw_editor(void)
{
    return draw_editor_view(1);
}
