/* GEM mouse sampling, hit tests and drag actions on the editor page. */
#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

/* The *_cursor values are graf_mouse shapes (4 FLAT_HAND, 3 POINT_HAND, 5 THIN_CROSS); object_size,
   width_offset and height_offset describe a GEM OBJECT (ob_width, ob_height). header_base, settings_base
   and header_divider are the codes list_column_at_mouse returns for Hyper Edit list header parts. */
enum {
    hold_limit = 500,
    resize_cursor = 4,
    score_cursor = 3,
    modified_cursor = 5,
    gem_depth = 8,
    object_size = 24,
    width_offset = 20,
    height_offset = 22,
    mouse_setting = 0x375,          /* song header byte: bit 2 set = the right button also steps up */
    grid_setting = 0x20,            /* song header: index into the grid_ticks table */
    row_margin = 5,
    poly_pressure = 0xa0,
    divider_height = 9,
    list_margin = 5,
    header_base = 8000,
    settings_base = 9000,
    header_divider = 8099,
    settings_offset = 24,
    settings_count = 9,
    header_count = 8,
    min_list_height = 48,
    max_list_height = 200,
    max_drag_rows = 16
};

/* 0x100386 mouse_button_held: true when the button stays down for 500 samples, then the mouse takes
   `shape`. both_buttons in the button word means either button counts. */
short mouse_button_held(short shape)
{
    int mask = st_word(st_mouse_buttons_word) == both_buttons ? 3 : 1;
    for (int sample = 0; sample <= hold_limit; ++sample) {
        read_mouse();
        if (!(st_word(st_mouse_buttons_word) & mask))
            return 0;
    }
    if (shape >= 0)
        restore_mouse_shape(graf_mouse(shape, NULL));
    return 1;
}

/* 0x1031CA wait_mouse_release */
void wait_mouse_release(void)
{
    while (st_word(st_mouse_buttons_word))
        read_mouse();
}

/* 0x1031DC drag_editor_button */
short drag_editor_button(short item_index, void *object_tree)
{
    unsigned char left[2] = {0}, top[2] = {0};
    objc_offset(object_tree, item_index, left, top);
    unsigned char *item = (unsigned char *)object_tree + object_size * item_index;
    return drag_list_item((short)be_read16(left), (short)(st_word(st_baseline_word) + be_read16(top)),
                          (short)be_read16(item + width_offset), atari_mem + st_mouse_x_word,
                          atari_mem + st_mouse_y_word, (short)be_read16(item + height_offset));
}

/* 0x10353A mouse_value_step: left button +1, right button -1, both buttons ten times the last step. */
short mouse_value_step(void)
{
    int buttons = (st_word(st_mouse_buttons_word) & 3) | (song_header_get(mouse_setting) & 4);
    if ((buttons & 3) == 3)
        return (short)(st_word(st_mouse_step_word) * large_step);
    short step = buttons == 2 ? -1 : 1;
    st_put_word(st_mouse_step_word, step);
    return step;
}

/* 0x112AE0 mouse_row_from_baseline */
short mouse_row_from_baseline(short baseline)
{
    int adjustment = st_word(st_resolution_word) == high_resolution ? 3 : 2;
    short height = st_word(st_font_height_word);
    short distance = (short)(st_word(st_mouse_y_word) - baseline + height - adjustment);
    return height > 0 ? (short)(distance / height) : 0;
}

/* 0x125010 arrange_row_at_mouse: decode the event on the row under the mouse (returns 1). Otherwise
   the position becomes the cursor tick plus two grid steps (minus above the list; bar 1 without a
   cursor tick) and 0 is returned. */
short arrange_row_at_mouse(void)
{
    short grid = (short)song_header_get(grid_setting);
    int delta = 2 * (short)be_read16(atari_mem + st_grid_ticks_word + 2 * grid);
    st_put_word(st_mouse_y_word, st_word(st_mouse_y_word) + st_word(st_baseline_word));
    short distance = (short)(st_word(st_mouse_y_word) - row_baseline(-1) - row_margin);
    short height = st_word(st_font_height_word);
    int row = height > 0 ? distance / height : 0;
    long tick = st_long(st_cursor_tick_long);
    set_position(tick ? tick + delta : first_bar);
    short current = st_word(st_cursor_row_word);
    short last = st_word(st_visible_rows_word);
    if (row > last) {
        if (current < st_word(st_half_rows_word))
            st_put_word(st_cursor_row_word, current + 1);
    } else if (row < 0) {
        if (tick)
            set_position(tick - delta);
    } else if ((int32_t)row_address(row) > 0) {
        decode_at(row_address(row));
        st_put_word(st_cursor_row_word, row);
        return 1;
    } else {
        /* Empty rows use the default polyphonic pressure status. */
        set_decoded(st_status_ptr, poly_pressure);
        if ((current < row && row < last) || (current > row && row > 0))
            st_put_word(st_cursor_row_word, row);
    }
    return 0;
}

/* 0x11060C mouse_in_matrix_area */
short mouse_in_matrix_area(void)
{
    short left = st_word(st_mouse_x_word);
    return (short)(!st_word(st_score_active_word) && st_word(st_matrix_enabled_word)
                   && st_word(st_editor_top_word) < st_word(st_mouse_y_word)
                   && st_word(st_grid_left_word) <= left && left < st_word(st_editor_right_word));
}

/* 0x110648 mouse_in_list_area */
short mouse_in_list_area(void)
{
    short left = st_word(st_mouse_x_word);
    short top = st_word(st_mouse_y_word);
    return (short)(st_word(st_hyper_enabled_word) && st_word(st_list_y_word) <= top
                   && top <= (short)(st_word(st_list_bottom_word) + list_margin)
                   && (short)(st_word(st_list_x_word) - 1) <= left && left < st_word(st_list_right_word));
}

/* 0x11AC56 list_row_at_mouse: Hyper Edit row under the mouse; -2 outside the list, list_header on
   the header line, -1 on the toolbar. */
short list_row_at_mouse(void)
{
    short left = st_word(st_mouse_x_word);
    short top = st_word(st_mouse_y_word);
    short origin = st_word(st_list_y_word);
    if (top < origin || left < (short)(st_word(st_list_x_word) - 1)
        || left > st_word(st_list_right_word) || top > st_word(st_list_bottom_word))
        return -2;
    if (top <= (short)(origin + st_word(st_font_height_word)))
        return list_header;
    short start = (short)(origin + st_word(st_toolbar_height_word));
    short height = st_word(st_list_row_word);
    if (top < start || height <= 0)
        return -1;
    return (short)((short)(top - start) / height);
}

/* 0x11ACE0 list_column_at_mouse */
short list_column_at_mouse(short row)
{
    short offset = (short)(st_word(st_mouse_x_word) - st_word(st_list_x_word));
    if (row == list_header)
        return index_in_table((short)(offset + settings_offset), settings_count, settings_base,
                              atari_mem + st_settings_x_word);
    short width = st_word(st_list_header_word);
    if (offset == (short)(width - 1))
        offset = width;
    if (offset >= width)
        return (short)(offset - width);
    if (offset > (short)(width - char_width))
        return header_divider;
    return index_in_table(offset, header_count, header_base, atari_mem + st_columns_x_word);
}

static void click_event_row(void)
{
    set_decoded(st_step_mode_ptr, 1);
    short row = mouse_row_from_baseline(st_word(st_arrange_y_word));
    bool extension = (*st_pointer(st_cursor_value()) & continuation) != 0;
    short offset = (short)(st_word(st_mouse_x_word) - st_word(st_arrange_x_word));
    short column = 0;
    for (short index = 0; index < column_count; ++index) {
        if (column_edge(extension, index) < offset)
            column = index;
    }
    if (row != st_word(st_cursor_row_word) || column != st_word(st_event_column_word)) {
        select_event_row(column, row);
    } else if (offset < 0) {
        open_object_in_editor(-1);
        drag_note_bar();
    } else {
        edit_event_field(mouse_value_step());
    }
    update_preview_request();
}

/* Drag the line below the event list (its row count) or below the Hyper Edit list (its height). */
static void drag_divider(bool list)
{
    short held = mouse_button_held(resize_cursor);
    if (!held)
        return;
    wind_update(3);   /* BEG_MCTRL ... END_MCTRL around graf_dragbox */
    short left = list ? st_word(st_list_x_word) : (short)(st_word(st_arrange_x_word) - editor_margin);
    short width = list ? st_word(st_list_width_word) : (short)(st_word(st_editor_chars_word) * char_width);
    short top = list ? st_word(st_list_bottom_word) : row_baseline(st_word(st_visible_rows_word) + 1);
    short origin = list ? (short)(st_word(st_list_y_word) + min_list_height) : st_word(st_arrange_y_word);
    short font = st_word(st_font_height_word);
    short height = list ? max_list_height : (short)(font * max_drag_rows);
    graf_dragbox(width, 2, left, top, left, origin, width, height, atari_mem + st_mouse_x_word,
                 atari_mem + st_mouse_y_word);
    hide_mouse();
    graf_mouse(0, NULL);
    wind_update(2);
    if (list) {
        st_put_word(st_requested_height_word, st_word(st_mouse_y_word) - st_word(st_list_y_word));
        compute_editor_layout();
        notify_editors(redraw_layout);
        notify_editors(1);
    } else if (font > 0) {
        short distance = (short)(st_word(st_mouse_y_word) - st_word(st_arrange_y_word) + 3);
        set_event_list_rows((short)(distance / font), 0);
    }
    restore_mouse_shape(held);
}

static void click_toolbar(void)
{
    for (;;) {
        short item = objc_find((void *)st_cell_pointer(st_editor_tree_ptr), 1, gem_depth,
                               st_word(st_mouse_x_word), st_word(st_mouse_y_word));
        handle_editor_row_action(item, mouse_value_step());
        if (st_word(st_page_mouse_word) || item == -1)
            break;
        read_mouse();
        if (!st_word(st_mouse_buttons_word))
            break;
    }
}

/* 0x11029E event_editor_click: route a click to the event list, the score, a divider, the Hyper Edit
   list, the matrix, the transport area above the list or the toolbar. */
void event_editor_click(void)
{
    st_put_word(st_click_state_word, 0);
    set_decoded(st_preview_length_ptr, default_preview);
    short left = st_word(st_mouse_x_word);
    short top = st_word(st_mouse_y_word);
    short bottom = st_word(st_editor_bottom_word);
    bool in_width = left > (short)(st_word(st_arrange_x_word) - editor_margin)
                    && left < st_word(st_editor_right_word);
    if (in_width && top < bottom && top > row_baseline(-1)) {
        click_event_row();
        remember_events_end();
        return;
    }

    st_put_word(st_cached_word, 0);
    bool primary = st_word(st_mouse_buttons_word) == 1;
    if (st_word(st_score_active_word) && top > (short)(st_word(st_editor_top_word) + row_margin)
        && left < st_word(st_area_right_word) && !decoded(st_external_sync_ptr)) {
        restore_mouse_shape(open_object_in_editor(-1));
        graf_mouse(st_word(st_event_keys_word) & control_key ? modified_cursor : score_cursor, NULL);
        notify_editors(editor_click);
        graf_mouse(0, NULL);
        handle_softlink_command();
    } else if (in_width && primary && top > (short)(bottom - 3) && top < (short)(bottom + divider_height)) {
        drag_divider(false);
        return;
    } else {
        if (mouse_in_list_area()) {
            if (primary && top > (short)(st_word(st_list_bottom_word) - list_margin)) {
                drag_divider(true);
                return;
            }
            if (top < st_word(st_list_bottom_word)) {
                open_object_in_editor(-1);
                dispatch_list_editor_update(editor_click);
                return;
            }
        }
        if (mouse_in_matrix_area()) {
            notify_editors(editor_click);
            return;
        }
        if (st_word(st_clicks_word) > 1)
            return;
        if (top < row_baseline(-2))
            transport_click_loop();
        else
            click_toolbar();
    }
    remember_events_end();
}
