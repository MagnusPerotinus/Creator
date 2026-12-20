/* Window layout, column clipping and traversal shared by drawing and picking. */
#include "arrange_graphics.h"
#include <string.h>

/* max_zoom: last index of the grid_ticks scale table; custom_line: vsl_type 7, the user-defined line
   style restored after drawing; paired_warning: arrange_redraw_word value that shows the 32-track
   warning (arrange_row_callback sets bit 1 for an entry in an odd column). */
enum { area_width = 184, visible_lines = 13, max_zoom = 9, paired_warning = 3,
       all_seen = 0xff, custom_line = 7 };

/* 0x11B2E4 init_arrange_area */
void init_arrange_area(void)
{
    if (st_word(st_area_y_word))
        return;
    short top = (short)(st_word(st_arrange_y_word) - st_word(st_baseline_word));
    st_put_word(st_area_x_word, st_word(st_arrange_x_word));
    st_put_word(st_area_y_word, top);
    st_put_word(st_area_width_word, area_width);
    st_put_word(st_area_height_word, visible_lines * st_word(st_font_height_word));
    st_put_long(st_arrange_origin_long, (short)(top - first_bar / scale()));
}

/* 0x11B32E change_arrange_zoom */
void change_arrange_zoom(short direction)
{
    int index = (signed char)atari_mem[st_arrange_zoom_byte];
    if (!st_word(st_arrange_view_word) || !direction)
        return;
    index += direction > 0 ? 1 : -1;
    if (index < 0 || index > max_zoom)
        return;
    short top = st_word(st_area_y_word);
    long anchor = pc_lmul(top - st_long(st_arrange_origin_long), scale());
    atari_mem[st_arrange_zoom_byte] = (unsigned char)index;
    st_put_word(st_arrange_scale_word, be_read16(atari_mem + st_grid_ticks_word + index * 2));
    st_put_long(st_arrange_origin_long, top - pc_ldiv(anchor + scale() / 2, scale()));
    redraw_arrange_window();
}

/* 0x11B538 redraw_arrange_rect */
void redraw_arrange_rect(short left, short top, short width, short height)
{
    set_clip_rect(left, top, width, height);
    for_each_arrange_row(1, draw_arrange_row);
    redraw_work_area();
}

/* 0x11B55A redraw_arrange_window */
short redraw_arrange_window(void)
{
    if (!st_word(st_arrange_view_word))
        return 0;
    init_arrange_area();
    hide_mouse();
    clear_arrange_list_area();
    update_column_patterns();
    redraw_arrange_rect(st_word(st_area_x_word), st_word(st_area_y_word),
                        st_word(st_area_width_word), st_word(st_area_height_word));
    short pending = st_word(st_scroll_pending_word);
    short result = restore_mouse_shape(pending ? pending : show_cursor_arrange_entry());
    if (st_word(st_arrange_redraw_word) == paired_warning) {
        result = form_alert(1, (char *)atari_mem + st_paired_warning_text);
        st_put_word(st_arrange_redraw_word, 0);
    }
    return result;
}

/* 0x11B5E2 redraw_arrange_column */
void redraw_arrange_column(short column)
{
    st_put_word(st_redraw_column_word, column);
    redraw_arrange_window();
    st_put_word(st_redraw_column_word, all_columns);
}

/* 0x11B5F6 redraw_arrange_view */
void redraw_arrange_view(void)
{
    init_arrange_area();
    clip_arrange_area();
    for_each_arrange_row(0, draw_arrange_row);
    redraw_work_area();
    restore_mouse_shape(show_cursor_arrange_entry());
}

static void set_row_callback(arrange_row_hook *callback)
{
    st_write_pointer(atari_mem + st_arrange_row_hook, (const void *)(uintptr_t)callback);
}

/* 0x11B63C redraw_arrange_row */
void redraw_arrange_row(void *entry)
{
    init_arrange_area();
    clip_arrange_area();
    vsl_type(st_word(st_vdi_word), 1);
    set_font_small();
    hide_mouse();
    set_row_callback(draw_arrange_row);
    /* A single-row update leaves the spaces above the row intact. */
    memset(atari_mem + st_column_seen_byte, all_seen, columns);
    arrange_row_callback(entry);
    set_font_normal();
    short result = redraw_work_area();
    if (entry == cursor_entry_address()) {
        st_write_pointer(atari_mem + st_row_entries_ptr, entry);
        result = show_cursor_arrange_entry();
    }
    restore_mouse_shape(result);
    vsl_type(st_word(st_vdi_word), custom_line);
}

static bool in_redraw(short column)
{
    short target = st_word(st_redraw_column_word);
    return target == all_columns || target == column;
}

static void clear_empty_columns(void)
{
    short top = st_word(st_area_y_word);
    short height = st_word(st_area_height_word);
    for (short column = 0; column < columns; column += paired_tracks() ? 2 : 1) {
        short left = arrange_column_x(column);
        if (st_word(st_redraw_column_word) == all_columns)
            clear_rectangle((short)(left + lane_width()), top, divider_width, height);
        if (!atari_mem[st_column_seen_byte + column] && in_redraw(column))
            clear_rectangle(left, top, (short)(lane_width() + divider_width), height);
    }
}

/* 0x11B722 for_each_arrange_row: call the row hook for each entry in the redrawn column(s) until
   one returns nonzero; with `repaint` also draw the ruler and clear columns without entries. */
void for_each_arrange_row(short repaint, arrange_row_hook *row_callback)
{
    unsigned char *head = arrange_events();
    memset(atari_mem + st_column_seen_byte, 0, columns);
    st_put_word(st_visible_rows_word, 0);
    st_put_word(st_cursor_row_word, 0);
    st_put_long(st_row_entries_ptr, (long)st_cursor_value());
    set_row_callback(row_callback);
    hide_mouse();
    scroll_arrange_view(erase_frame, 0);
    if (repaint && st_word(st_redraw_column_word) == all_columns)
        draw_arrange_bar_ruler();
    vsl_type(st_word(st_vdi_word), 1);
    set_font_small();
    for (; (be_read32(head) & tick_mask) < end_of_rows; head = following_entry(head)) {
        if (in_redraw(entry_column(head)) && arrange_row_callback(head))
            break;
    }
    if (repaint)
        clear_empty_columns();
    restore_mouse_shape(vsl_type(st_word(st_vdi_word), custom_line));
    set_font_normal();
}

/* 0x11BA18 arrange_row_callback */
short arrange_row_callback(void *entry)
{
    short top = arrange_position_to_y((long)(be_read32(entry) & tick_mask));
    short bottom = arrange_position_to_y(next_arrange_event_in_column(entry));
    if (bottom < st_word(st_area_y_word))
        return 0;
    if (top > area_bottom())
        return 1; /* Remaining entries start below the window. */
    short column = entry_column(entry);
    if (paired_tracks() && (column & 1))
        st_put_word(st_arrange_redraw_word, st_word(st_arrange_redraw_word) | 2);
    /* The search leaves the next entry's offset in the column state. */
    short tail = (short)pc_ldiv(st_long(st_column_state_long), scale());
    short offset = (short)pc_ldiv(arrange_next_relative_position(entry), scale());
    arrange_row_hook *callback = (arrange_row_hook *)(uintptr_t)st_cell_pointer(st_arrange_row_hook);
    callback(arrange_column_x(column), top, lane_width(), entry, bottom, offset, tail);
    return 0;
}
