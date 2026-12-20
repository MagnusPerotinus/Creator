/* Arrangement list editing, row highlights and GEM object lists. */
#include "song_panel.h"

/* typed_pattern: a step of 30000 or more carries a typed pattern number (step - 30000). */
enum {
    drag_polls = 651, hold_right = 16, hold_left = 32, drop_right = 48, drop_left = 96,
    highlight_width = 184, rectangle_bytes = 8, bottom_offset = 6, error_point = 200,
    typed_pattern = 30000, time_column = 0, name_column = 1, pattern_column = 2
};

/* 0x103232 drag_list_item: when the left button stays down near the row for 651 polls, drag the row's
   outline (FLAT_HAND); returns 0 if dropped near its place, else 1, or 2 when the right button was
   also down. */
short drag_list_item(short left, short baseline, short width, void *out_x, void *out_y, short height)
{
    if (st_word(st_mouse_buttons_word) != 1)
        return 0;
    for (int poll = 0; poll < drag_polls; ++poll) {
        read_mouse();
        short mouse_x = st_word(st_mouse_x_word), mouse_y = st_word(st_mouse_y_word);
        if (st_word(st_mouse_buttons_word) != 1 || mouse_x >= (short)(left + width + hold_right)
            || mouse_x <= (short)(left - hold_left) || mouse_y <= (short)(baseline - 2 * st_word(st_font_height_word))
            || mouse_y >= (short)(baseline + height))
            return 0;
    }
    short buttons = st_word(st_mouse_buttons_word);
    restore_mouse_shape(graf_mouse(4, NULL));
    graf_dragbox(width, height, left, (short)(baseline - st_word(st_baseline_word)),
                 st_word(st_clip_left_word), st_word(st_clip_top_word), st_word(st_clip_width_word),
                 st_word(st_clip_height_word), out_x, out_y);
    read_mouse();
    show_arrow_mouse();
    st_put_word(st_mouse_x_word, be_read16(out_x));
    st_put_word(st_mouse_y_word, be_read16(out_y));
    short mouse_x = st_word(st_mouse_x_word), mouse_y = st_word(st_mouse_y_word);
    short font = st_word(st_font_height_word);
    if (mouse_x >= (short)(left + width - drop_right) || mouse_x <= (short)(left - drop_left)
        || mouse_y <= (short)(baseline - font) || mouse_y >= (short)(baseline + height - font))
        return buttons & 2 ? 2 : 1;
    return 0;
}

/* 0x12FC7E object_list_hide */
void object_list_hide(void *tree, void *items)
{
    for (const unsigned char *entry = items; be_read16(entry) != UINT16_MAX; entry += 2)
        object_hide((short)be_read16(entry), tree);
}

/* 0x12FCB0 object_list_change_state */
void object_list_change_state(short mask, void *tree, void *items)
{
    for (const unsigned char *entry = items; be_read16(entry) != UINT16_MAX; entry += 2)
        object_clear_state_bits((short)be_read16(entry), mask, tree);
}

/* 0x111BD6 invert_event_row */
short invert_event_row(void)
{
    short left = st_word(st_arrange_x_word);
    short top = (short)(row_baseline(st_word(st_cursor_row_word)) - st_word(st_baseline_word));
    unsigned char box[rectangle_bytes];
    be_write16(box, (uint16_t)left);
    be_write16(box + 2, (uint16_t)top);
    be_write16(box + 4, (uint16_t)(left + highlight_width - 1));
    be_write16(box + bottom_offset, (uint16_t)(top + st_word(st_font_height_word) - 1));
    short handle = st_word(st_vdi_word);
    vswr_mode(handle, 3);           /* XOR a solid box, then back to replace mode */
    vsf_interior(handle, 1);
    vr_recfl(handle, box);
    return vswr_mode(handle, 1);
}

/* Name column: a double click renames; a drag deletes the entry when dropped right of the list,
   otherwise copies it to the row where it was dropped. */
static short edit_name_or_drag(void)
{
    if (st_word(st_clicks_word) == 2) {
        edit_arrange_entry_name();
        return name_column;
    }
    short width = (short)(st_word(st_editor_chars_word) * char_width);
    if (!drag_list_item(st_word(st_arrange_x_word), row_baseline(st_word(st_cursor_row_word)), width, atari_mem + st_mouse_x_word,
                        atari_mem + st_mouse_y_word, st_word(st_font_height_word)))
        return draw_channel_flags();
    hide_mouse();
    short right = (short)(st_word(st_arrange_x_word) + st_word(st_editor_chars_word) * char_width);
    delete_or_move_arrange_entry(st_word(st_mouse_x_word) > right ? -1 : 1);
    hide_mouse();
    return redraw_editor();
}

static short edit_pattern_number(short value, short step)
{
    short edge = tick_interval(st_arrange_edges_word, st_word(st_event_column_word));
    short left = (short)(edge + st_word(st_arrange_x_word));
    long descriptor = (long)st_address(atari_mem + st_arrange_step_long);
    short pattern = (short)change_field_value(value, step, descriptor, left, row_baseline(st_word(st_cursor_row_word)), 0, 0, 0, 0, 0);
    set_decoded(st_note_ptr, pattern);
    st_run_cursor(st_encode_callback);
    if (arrange_pattern_coupled_while_stopped())
        select_pattern(pattern, 0);
    return 0;
}

/* Columns 2-5 are the four Arrange columns: clicking the entry's own column edits its pattern
   number, another column moves the entry there. */
static short edit_pattern_column(short status, short step)
{
    short column = st_word(st_event_column_word);
    if (decoded(st_paired_tracks_ptr)) {
        column = (short)(column & ~1);
        st_put_word(st_event_column_word, column);
    }
    short channel = (short)(column - pattern_column);
    if ((status & channel_mask) == channel)
        return edit_pattern_number(decoded(st_note_ptr), step);
    set_decoded(st_status_ptr, (status & status_mask) | channel);
    st_run_cursor(st_encode_callback);
    draw_cursor_event_line();
    return invert_event_row();
}

/* 0x111D16 edit_list_event_value */
void edit_list_event_value(short step)
{
    short offset = (short)(st_word(st_cursor_row_word) * object_slot_bytes);
    if ((long)be_read32(atari_mem + st_row_entries_ptr + offset) < 1)
        return;
    if (check_arrange_event()) {
        draw_text_fast(error_point, error_point, atari_mem + st_arrange_error_text);
        return;
    }
    read_arrange_entry();
    short status = decoded(st_status_ptr);
    hide_mouse();
    short result = st_word(st_event_column_word);
    if (step >= typed_pattern) {
        result = edit_pattern_number((short)(step - typed_pattern), 0);
    } else {
        /* Only the first three columns have handlers in the ST jump table. */
        switch (result) {
        case time_column:
            result = edit_arrange_entry_time(step);
            break;
        case name_column:
            restore_mouse_shape(edit_name_or_drag());
            return;
        case pattern_column:
            result = edit_pattern_column(status, step);
            break;
        default:
            if ((uint16_t)result >= column_count) {
                restore_mouse_shape(result);
                return;
            }
            break;
        }
    }
    st_put_word(st_refresh_pending_word, 1);
    restore_mouse_shape(result);
}

/* 0x123D34 show_arrow_mouse */
short show_arrow_mouse(void)
{
    hide_mouse();
    return graf_mouse(0, NULL);
}
