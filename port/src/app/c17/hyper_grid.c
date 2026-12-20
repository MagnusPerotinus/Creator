/* Editing Hyper Edit cells. The selected row stays fixed through a drag.
   The mouse samples choose the time cell and the height of its bar. */
#include "hyper_edit.h"

enum {
    channel_mask = 15,
    channel_byte = record_size - 1,
    first_status = 0x70,     /* rows with a lower status (unused rows are 0x60) cannot be edited */
    left_button = 1,         /* st_mouse_buttons_word bits */
    right_button = 2,
    /* Definition flags (byte 5) */
    protect_empty = 1,       /* new events only with Shift or Alternate held */
    fixed_velocity = 2,      /* notes get the default velocity instead of the bar height */
    last_mouse_tick = 0xffc00,
    maximum_length = 999,
    velocity_steps = 128,
    transport_button = 0x3d, /* main page pause button (pause_button in main_buttons.h) */
    vertical_dead_zone = 9999, /* read_mouse_scaled: no limit on vertical movement */
    /* goto_event_position modes */
    move_cursor = 0x100,
    reload_cursor = 0x101
};

/* 0x1187E0 read_mouse_scaled */
/* Read the mouse, but let the reported position move at most `horizontal`/`vertical` pixels from the last
   reported one, so a fast drag still passes every grid cell. horizontal <= 0 just records the position. */
short read_mouse_scaled(short horizontal, short vertical)
{
    read_mouse();
    short pixel = st_word(st_mouse_x_word);
    short vertical_pixel = st_word(st_mouse_y_word);
    if (horizontal > 0) {
        short dx_pixels = (short)(pixel - st_word(st_scaled_x_word));
        pixel = (short)(pixel - apply_mouse_dead_zone(horizontal, dx_pixels));
        short dy_pixels = (short)(vertical_pixel - st_word(st_scaled_y_word));
        vertical_pixel = (short)(vertical_pixel - apply_mouse_dead_zone(vertical, dy_pixels));
        st_put_word(st_mouse_x_word, pixel);
        st_put_word(st_mouse_y_word, vertical_pixel);
    }
    st_put_word(st_scaled_x_word, pixel);
    st_put_word(st_scaled_y_word, vertical_pixel);
    return st_word(st_mouse_buttons_word);
}

/* 0x119D9E list_ruler_click */
void list_ruler_click(short column)
{
    select_internal_sync();
    long delta = (short)(column * st_word(st_pixel_ticks_word));
    set_song_position(delta + st_long(st_tick_offset_long) + st_long(st_list_start_long));
    bool stopped = !decoded(st_run_ptr);
    if (stopped)
        main_button_command(transport_button);
    set_decoded(st_step_mode_ptr, 0);
    show_busy_mouse();
    do {
        update_screen();
        read_mouse();
    } while (st_word(st_mouse_buttons_word));
    show_arrow_mouse();
    if (stopped)
        main_button_command(transport_button);
    restore_sync_mode();
}

/* 0x11A036 preview_list_event_if_enabled */
void preview_list_event_if_enabled(void *event_data)
{
    unsigned char *event = event_data;
    if (st_word(st_preview_enabled_word))
        request_midi_event_preview((short)(event[1] & status_mask), (short)(event[channel_byte] & channel_mask),
                                   (signed char)event[0], (char)(event[4] >> 1));
}

struct grid_drag {
    unsigned char *row;
    unsigned char *first;
    unsigned char *event;
    long tick, snapped, limit;
    short index, bottom, left, radius, scale;
    short last_value;
    bool inserted, removed, refresh;
};

static unsigned char *find_cell(struct grid_drag *drag, short column)
{
    long start = st_long(st_list_start_long);
    long tick = start + (short)(column * drag->scale);
    if (tick > last_mouse_tick)
        tick = last_mouse_tick;
    drag->tick = tick;
    int delay = (signed char)drag->row[row_delay];
    long shifted = tick + drag->radius - delay;
    short step = (short)(2 * drag->radius);
    drag->snapped = shifted - pc_lmod(shifted, step) + delay;
    long from = drag->snapped - drag->radius;
    drag->limit = from + step;
    void *first = find_event_at_or_after(from < start ? start : from, drag->first);
    return first ? nearest_event_in_list_row(drag->limit, tick, first, drag->row) : NULL;
}

static bool insert_cell(struct grid_drag *drag)
{
    unsigned char *row = drag->row;
    if ((definition()[definition_flags] & protect_empty)
        && !(st_word(st_event_keys_word) & (shift_keys | alternate_key)))
        return false;
    /* A note row with no pitch is a wildcard for reading only. */
    if (!row[1] && (row[0] & status_mask) == note_on)
        return false;
    drag->tick = drag->snapped;
    long offset = drag->snapped - st_long(st_list_start_long);
    if (offset < 0)
        return false;
    st_put_word(st_event_x_word, drag->left + (short)pc_ldiv(offset, drag->scale));
    if (st_word(st_event_x_word) >= st_word(st_list_right_word))
        return false;
    short length = (short)be_read16(row + row_length);
    if (length > maximum_length) {
        length = maximum_length;
        be_write16(row + row_length, maximum_length);
    }
    drag->event = insert_list_grid_event(row[0], row[1], drag->snapped, drag->first, length);
    /* Growing the event block can move object 7. */
    drag->row = rebase_list_row_after_layout(row);
    if (!drag->event)
        return false;
    drag->inserted = true;
    drag->last_value = -1;
    set_list_event_value(status_default_value(drag->row[0]), drag->event);
    return true;
}

static void change_height(struct grid_drag *drag, bool added)
{
    if (!added && (st_word(st_event_keys_word) & alternate_key))
        return;
    if ((be_read16(drag->event) & packed_type_mask) == note_on && (definition()[definition_flags] & fixed_velocity)) {
        set_list_event_value(status_default_value(note_on), drag->event);
        return;
    }
    short height = st_word(st_bar_height_word);
    if (height <= 0)
        return;
    short amount = (short)((drag->bottom - st_word(st_mouse_y_word) + 2) * velocity_steps);
    set_list_event_value((short)(amount / height), drag->event);
    short value = st_word(st_event_value_word);
    set_status_default_value(drag->row[0], value);
    if (added)
        return;

    /* All events sharing this pixel receive the edited value. */
    long tick = packed_tick(drag->event);
    unsigned char *other = backtrack_to_list_position(tick, drag->event);
    while ((other = next_event_for_list_row(tick + drag->scale, other, drag->row)) != NULL) {
        if (other != drag->event) {
            drag->refresh = true;
            set_list_event_value(value, other);
        }
        other += record_size;
    }
}

static short paint_cell(struct grid_drag *drag, bool added)
{
    change_height(drag, added);
    if (drag->last_value != st_word(st_event_value_word))
        preview_list_event_if_enabled(drag->event);
    drag->last_value = st_word(st_event_value_word);
    short result = draw_list_row_bar(drag->bottom, 1, drag->left, drag->row, drag->left, no_grid);
    if (drag->event == st_pointer(st_cursor_value())) {
        st_run_cursor(st_decode_callback);
        result = draw_cursor_event_value(1);
    } else {
        drag->refresh = true;
    }
    if (added) {
        svc_1E(drag->first);
        result = clear_linked_list_rows_at_tick(drag->bottom, drag->tick, drag->radius, drag->row);
        if (result)
            drag->removed = true;
    }
    return result;
}

static void edit_cell(struct grid_drag *drag, short column)
{
    drag->event = find_cell(drag, column);
    short buttons = st_word(st_mouse_buttons_word);
    bool added = false;
    if (!drag->event) {
        if (buttons != left_button || !insert_cell(drag))
            return;
        added = true;
    }
    if (st_word(st_event_x_word) >= st_word(st_list_right_word))
        return;
    hide_mouse();
    short result = 0;
    if (buttons == right_button) {
        if (!(st_word(st_event_keys_word) & alternate_key) || drag->snapped == packed_tick(drag->event)) {
            mark_list_event_and_note_off_deleted(drag->event);
            result = draw_list_row_bar(drag->bottom, 0, drag->left, drag->row, drag->left, no_grid);
            drag->removed = true;
        }
    } else {
        result = paint_cell(drag, added);
    }
    restore_mouse_shape(result);
}

static void finish_grid_edit(struct grid_drag *drag)
{
    if (drag->inserted)
        svc_1E(st_cell_pointer(st_object_events_ptr));
    if (drag->removed) {
        st_run_cursor(st_decode_callback);
        compact_and_count(decoded(st_preview_object_ptr));
        seek_matching_decoded_event(decoded(st_preview_object_ptr));
        drag->row = rebase_list_row_after_layout(drag->row);
    }
    if (drag->inserted || drag->removed) {
        void *first = st_cell_pointer(st_object_events_ptr);
        drag->event = nearest_event_in_list_row(drag->limit, drag->tick, first, drag->row);
        if (!drag->event)
            drag->event = find_event_at_position(drag->snapped, first);
        count_events();
        st_put_word(st_grid_action_word, 2);
        goto_event_position((long)st_address(drag->event), reload_cursor);
    } else {
        bool moved = drag->event && goto_event_position((long)st_address(drag->event), move_cursor);
        if (drag->refresh && !moved)
            draw_editor_view(0);
        else
            draw_cursor_event_value(1);
    }

    if (!drag->event)
        return;
    short first = definition()[0];
    short limit = (short)(first + st_word(st_list_visible_word));
    if (limit > hyper_rows)
        limit = hyper_rows;
    short index = first;
    while ((index = find_list_row_for_event(index, limit, drag->event)) >= 0) {
        if (index - first != drag->index)
            redraw_list_row_events((short)(index - first));
        ++index;
    }
}

/* 0x11A1A0 list_grid_click */
void list_grid_click(short column, short row_index, short bottom, void *row)
{
    (void)column; /* Creator samples the mouse again after selecting a row. */
    struct grid_drag drag = {.row = row, .index = row_index, .bottom = bottom, .left = grid_left(),
                             .last_value = -1, .scale = st_word(st_pixel_ticks_word)};
    if (drag.row[0] < first_status || drag.scale <= 0 || st_word(st_bar_height_word) <= 0)
        return;
    drag.radius = list_row_half_grid(row);
    short pixels = (short)((short)(2 * drag.radius) / drag.scale);
    drag.first = find_event_at_position(st_long(st_list_start_long), st_cell_pointer(st_object_events_ptr));
    restore_mouse_shape(read_mouse_scaled(-1, 0));
    do {
        if (list_row_at_mouse() >= 0) {
            short pixel = list_column_at_mouse(row_index);
            if (pixel < row_field_base)
                edit_cell(&drag, pixel);
        }
        read_mouse_scaled(pixels > 0 ? pixels : 1, vertical_dead_zone);
    } while (st_word(st_mouse_buttons_word));
    finish_grid_edit(&drag);
}
