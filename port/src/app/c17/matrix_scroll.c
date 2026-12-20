/* Time range, scrolling and the XOR playhead in the note matrix. */
#include "matrix.h"

enum {
    leading_margin = 17,
    trailing_margin = 32,
    scroll_limit = 0xffeff,
    fast_zoom = 5,
    word_bits = 16,
    left_locator = 0x388,    /* song header longs, as locator_setting and header_setting */
    right_locator = 0x3b0,
    full_redraw = 600,
    max_zoom_table_index = 10
};

/* 0x12BC9E compute_matrix_time_range */
void compute_matrix_time_range(long tick)
{
    int zoom = st_word(st_zoom_index_word);
    if (zoom < 0 || zoom > max_zoom_table_index)
        zoom = 0;
    short scale = atari_mem[st_zoom_byte + zoom];
    st_put_word(st_matrix_scale_word, scale);
    tick = matrix_tick(tick);
    st_put_long(st_matrix_start_long, tick);
    snap_position_to_grid((long)st_address(atari_mem + st_matrix_start_long), 0, -1, matrix_origin());

    /* A short pane may cover less than a bar. Advance by whole beats
       from the snapped bar until the requested tick fits. */
    short height = (short)(st_word(st_grid_bottom_word) - st_word(st_grid_top_word));
    long span = height > 0 ? pc_lmul(height, scale) : 0;
    long start = matrix_start();
    short beat = decoded(st_click_ticks_ptr);
    if (beat > 0 && tick > start + span) {
        long steps = (tick - start - span + beat - 1) / beat;
        long last = (last_matrix_tick - start) / beat;
        start += (steps > last ? last : steps) * beat;
    }
    st_put_long(st_matrix_start_long, start);
    st_put_long(st_matrix_end_long, start + span);
}

/* 0x12BB48 ensure_matrix_position_visible */
short ensure_matrix_position_visible(long tick_position)
{
    if (st_word(st_scroll_lock_word))
        return 0;
    long tick = matrix_tick(tick_position);
    if (tick + leading_margin >= matrix_start() && tick + trailing_margin < matrix_end())
        return 0;
    compute_matrix_time_range(tick);
    refresh_grid();
    redraw_matrix_note_view();
    return 1;
}

static short invert_line(void)
{
    short handle = st_word(st_vdi_word);
    vswr_mode(handle, xor_mode);
    v_pline(handle, 2, atari_mem + st_line_x1_word);
    return vswr_mode(handle, replace_mode);
}

/* 0x12BBA2 update_matrix_cursor_line
   erase_line removes the XOR playhead, shift_line moves its stored y by delta (after a scroll), and
   show_line draws it at the tick high:low. */
void update_matrix_cursor_line(short action, short high, short low, short delta)
{
    bool visible = st_word(st_matrix_line_word) != 0;
    if (action == erase_line) {
        if (visible) {
            st_put_word(st_matrix_line_word, 0);
            invert_line();
        }
        return;
    }
    if (action == shift_line) {
        st_put_word(st_line_y1_word, st_word(st_line_y1_word) + delta);
        st_put_word(st_line_y2_word, st_word(st_line_y2_word) + delta);
        return;
    }
    if (matrix_scale() <= 0)
        return;
    long tick = (long)(((uint32_t)(uint16_t)high << word_bits) | (uint16_t)low);
    short top = st_word(st_grid_top_word);
    short line_y = (short)(top + (short)pc_ldiv(tick - matrix_start(), matrix_scale()));
    if (line_y <= top || line_y >= st_word(st_grid_bottom_word) || (visible && line_y == st_word(st_line_y1_word)))
        return;
    hide_mouse();
    update_matrix_cursor_line(erase_line, 0, 0, 0);
    short left = st_word(st_grid_left_word);
    int right = left + st_word(st_pitch_count_word) * char_width;
    matrix_rectangle(atari_mem + st_line_x1_word, left + 1, line_y, right, line_y);
    st_put_word(st_matrix_line_word, 1);
    restore_mouse_shape(invert_line());
}

static short draw_strip(long tick, short first, short columns, short left, short top, short bottom, short bars)
{
    return draw_note_bar_view(st_long(st_object_events_ptr), tick, first, columns, matrix_scale(), left, top,
                              top == st_word(st_grid_top_word) ? full_redraw : 0, bottom, bars);
}

/* 0x12BD2C redraw_matrix_note_column */
void redraw_matrix_note_column(short column)
{
    int index = column - st_word(st_first_pitch_word);
    if (index < 0 || index >= st_word(st_pitch_count_word))
        return;
    hide_mouse();
    update_matrix_cursor_line(erase_line, 0, 0, 0);
    short left = (short)(st_word(st_grid_left_word) + index * char_width);
    restore_mouse_shape(draw_strip(matrix_start(), column, 1, left, st_word(st_grid_top_word),
                                   st_word(st_grid_bottom_word), 0));
}

/* 0x12BDA6 redraw_matrix_note_view */
void redraw_matrix_note_view(void)
{
    if (st_word(st_matrix_inhibit_word)) {
        redraw_matrix_note_column(st_word(st_prior_note_word));
        return;
    }
    st_put_word(st_matrix_line_word, 0);
    short left = st_word(st_grid_left_word);
    short columns = st_word(st_editor_chars_word);
    if (st_word(st_area_right_word) < (short)(left + columns * char_width)) {
        columns = (short)((st_word(st_area_right_word) - left) >> 3);
        if (columns < 2)
            columns = 2;
    }
    st_put_word(st_pitch_count_word, columns);
    hide_mouse();
    restore_mouse_shape(draw_strip(matrix_start(), st_word(st_first_pitch_word), columns, left,
                                   st_word(st_grid_top_word), st_word(st_grid_bottom_word), 1));
}

/* 0x12B9EC scroll_matrix_note_view */
void scroll_matrix_note_view(short direction)
{
    short height = st_word(st_font_height_word);
    long distance = (short)(height * matrix_scale());
    long start = matrix_start() + (direction ? distance : -distance);
    if (height <= 0 || distance <= 0 || (direction ? start > scroll_limit : start < 0))
        return;
    void *left = st_cell_pointer(st_matrix_left_long);
    void *right = st_cell_pointer(st_matrix_right_long);
    long bottom = st_long(st_matrix_bottom_long);
    long tick = direction ? matrix_end() : start;
    short top = st_word(st_grid_top_word);
    hide_mouse();
    if (direction) {
        top = (short)(st_word(st_grid_bottom_word) - height);
        scroll_text_rows_up(height, left, right, bottom);
    } else {
        scroll_text_rows_down(height, left, right, bottom);
    }
    st_put_long(st_matrix_start_long, start);
    st_put_long(st_matrix_end_long, matrix_end() + (direction ? distance : -distance));
    restore_mouse_shape(draw_strip(tick, st_word(st_first_pitch_word), st_word(st_pitch_count_word),
                                   st_word(st_grid_left_word), top, (short)(top + height), 1));
}

/* 0x12BABC update_matrix_editor
   Follows playback: at zoom index 5 and up, or in key mode when both locators lie inside the visible
   range, only the XOR playhead line moves; otherwise the view scrolls once the position passes its
   middle. */
void update_matrix_editor(long tick)
{
    ensure_matrix_position_visible(tick);
    long offset = st_long(st_tick_offset_long);
    if (st_word(st_zoom_index_word) >= fast_zoom ||
        (song_header_get(key_setting) && song_header_get(right_locator) <= offset + matrix_end() &&
         offset + matrix_start() - leading_margin <= song_header_get(left_locator))) {
        update_matrix_cursor_line(show_line, (short)((uint32_t)tick >> word_bits), (short)tick, 0);
    } else if (tick > matrix_end() - ((matrix_end() - matrix_start()) >> 1)) {
        scroll_matrix_note_view(1);
    }
}
