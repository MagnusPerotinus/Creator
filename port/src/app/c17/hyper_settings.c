/* Each definition has its own row table in song object 7. A descriptor
   contains the status/channel, selector, grid, flags, timing and name. */
#include "hyper_edit.h"
#include <string.h>

enum {
    definition_count = 8,
    initial_duration = 16,   /* note length of a new row, in ticks */
    controller_height = 16,
    controller_style = 12,
    field_limit_offset = 6,  /* field record maximum; with maximum 1 wait for the button release */
    word_bits = 16,
    quantize_parameter = 8,  /* track parameter number */
    /* Definition setting numbers (hit code - setting_base) */
    redraw_setting = 7,
    score_setting = 8,
    final_setting = 9,
    remap_action = 6,        /* row dialog exit object: remap the row's events to the edited settings */
    definition_bytes = 8,
    default_zoom = 3,
    default_grid = 4,
    default_height = 8,
    default_style = 0x4c,
    disabled_row = 0x60,     /* status byte of an unused row */
    first_drum = 36,         /* GM bass drum: the default drum rows are notes 36-51 */
    controller = 0xb0,
    pressure = 0xd0,
    pitch_bend = 0xe0,
    volume = 7,              /* controller numbers */
    modulation = 1,
    linked = 1,              /* row byte 3 bit: events may not share a time with the other linked rows */
    last_position = 0xffff0,
    offscreen = -999,        /* row bottom far off screen for clear_linked_list_rows_at_tick */
    dialog_number = 25,      /* resource tree of the row definition dialog */
    dialog_fields = 6,
    dialog_offset = 13,
    setting_value_format = 9,
    /* Row field numbers (hit code - row_field_base) */
    shift_field = 2,
    status_field = 4,
    right_button = 2,
    resize_cursor = 4
};

/* 0x1186EC init_list_definitions */
void init_list_definitions(void)
{
    /* Work backwards. The first existing definition protects the earlier
       ones, including any custom drum map. */
    for (int index = definition_count - 1; index >= 0; --index) {
        st_put_word(st_definition_index_word, index);
        locate_list_definition_and_rows();
        unsigned char *settings = definition();
        if (settings[2])
            return;
        settings[1] = default_zoom;
        settings[2] = default_height;
        settings[4] = default_style;
        unsigned char *row = row_table();
        for (int slot = 0; slot < hyper_rows; ++slot, row += row_bytes) {
            memcpy(row + row_name, atari_mem + st_default_name_text, row_bytes - row_name);
            row[0] = disabled_row;
            row[row_grid] = default_grid;
            row[row_length + 1] = initial_duration;
        }
    }

    /* A fresh song starts with a drum map and a second controller map. */
    st_put_word(st_definition_index_word, -1);
    unsigned char *row = row_table();
    for (int slot = 0; slot < hyper_rows; ++slot, row += row_bytes) {
        row[0] = note_on;
        row[1] = (unsigned char)(first_drum + slot);
    }
    row[0] = controller;
    row[1] = volume;
    row[row_bytes] = controller;
    row[row_bytes + 1] = modulation;
    row[2 * row_bytes] = pressure;
    row[3 * row_bytes] = pitch_bend;
    unsigned char *second = definition() + definition_bytes;
    second[2] = controller_height;
    second[4] = controller_style;
}

/* 0x11A77C redraw_list_after_width_change */
void redraw_list_after_width_change(void)
{
    hide_mouse();
    draw_list_header_text();
    st_put_word(st_header_redraw_word, 1);
    restore_mouse_shape(redraw_list_editor());
}

/* 0x11A79A toggle_list_width */
void toggle_list_width(void)
{
    if (!st_word(st_hyper_enabled_word))
        return;
    short width = st_word(st_list_header_word);
    if (width == full_header) {
        st_put_word(st_list_header_word, st_word(st_previous_width_word));
    } else {
        st_put_word(st_previous_width_word, width);
        st_put_word(st_list_header_word, full_header);
    }
    redraw_list_after_width_change();
}

/* 0x11A7C2 drag_list_column_divider */
void drag_list_column_divider(void)
{
    if (!mouse_button_held(resize_cursor))
        return;
    while (st_word(st_mouse_buttons_word)) {
        short pixel = (short)(st_word(st_mouse_x_word) - st_word(st_list_x_word) - scroll_width);
        short column = index_in_table(pixel, title_columns, 0, atari_mem + st_columns_x_word);
        if (column > 0) {
            short width = (short)(table_word(st_columns_x_word, column) + 1);
            if (width != st_word(st_list_header_word)) {
                st_put_word(st_list_header_word, width);
                redraw_list_after_width_change();
            }
        }
        read_mouse();
    }
    graf_mouse(0, NULL);
    if (st_word(st_list_state_word))
        notify_active_score_task();
}

/* 0x11A84E notify_active_score_task */
void notify_active_score_task(void)
{
    if (st_word(st_score_active_word))
        svc_2E(1); /* message 1 to the score task */
}

/* 0x11A868 edit_list_setting */
long edit_list_setting(short step, short left, short top, void *field, void *data, short allow_drag)
{
    long old = read_field_value(field, data);
    short saved = st_word(st_field_drag_word);
    long descriptor = (long)st_address(field);
    st_put_word(st_field_drag_word, allow_drag);
    long value = change_field_value(old, step, descriptor, left, top, 0, 0, 0, 0, 0);
    st_put_word(st_field_drag_word, saved);
    write_field_value(descriptor, (long)st_address(data), (short)((uint32_t)value >> word_bits), (short)value, 0, 0);
    if (be_read16((unsigned char *)field + field_limit_offset) == 1)
        wait_mouse_release();
    return old;
}

/* 0x11A8D2 open_list_definition_dialog */
void open_list_definition_dialog(void *row, short mouse_step)
{
    edit_list_definition(row, mouse_step);
}

static void swap_rows(short bottom, void *row, short other_bottom, void *other)
{
    unsigned char saved[row_bytes];
    memcpy(saved, row, sizeof saved);
    memcpy(row, other, sizeof saved);
    memcpy(other, saved, sizeof saved);
    draw_list_row_settings(bottom, row);
    draw_list_row_events(bottom, NULL, row);
    draw_list_row_settings(other_bottom, other);
    draw_list_row_events(other_bottom, NULL, other);
    wait_mouse_release();
}

/* 0x11A8DA list_row_header_click */
/* Drag a row by its name: dropped outside the rows it clears the row's events (after an alert); dropped on
   another row with Shift or the right button the two rows swap, otherwise its events are remapped to that
   row (remap_list_row_events). */
void list_row_header_click(short bottom, void *row)
{
    long tick = packed_tick(st_pointer(st_cursor_value()));
    short height = st_word(st_list_row_word);
    short top = (short)(bottom - height + st_word(st_font_height_word) - 1);
    if (!drag_list_item(st_word(st_list_x_word), top, st_word(st_list_width_word),
                        atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word, (short)(height - 1)))
        return;

    short index = list_row_at_mouse();
    void *other = NULL;
    if (index < 0) {
        if (alert_from_text(2, atari_mem + st_clear_key_byte) == 1)
            return;
        clear_list_row_events(row);
        compact_and_count(decoded(st_preview_object_ptr));
        other = rebase_list_row_after_layout(row);
    } else {
        if (index + definition()[0] >= hyper_rows)
            return;
        other = list_row_definition(index);
        if (row == other)
            return;
        short target = row_bottom(index);
        if ((st_word(st_event_keys_word) & shift_keys) || (st_word(st_mouse_buttons_word) & right_button)) {
            swap_rows(bottom, row, target, other);
            return;
        }
        remap_list_row_events(1, row, other);
        bottom = target;
    }
    if (tick > 0)
        seek_event_position(tick, st_cell_pointer(st_object_events_ptr));
    draw_list_row_events(bottom, NULL, other);
    draw_editor_view(0);
    notify_active_score_task();
}

static void change_row_field(short field, short bottom, unsigned char *row, short step)
{
    short baseline = (short)(bottom - 2);
    st_put_word(st_parameter_format_word, row[0] >> 4);
    long old = edit_list_setting(step, field_x(st_columns_x_word, field), baseline, row_field(field), row, 0);
    st_put_word(st_parameter_format_word, row[0] >> 4);
    if (field == status_field)
        draw_parameter_field(row[1], setting_value_format, field_x(st_settings_value_word, 0), baseline, 0, 0);
    if (field == shift_field && !st_word(st_event_keys_word)) {
        long offset = read_field_value(row_field(shift_field), row);
        shift_list_row_events(offset - (short)old, row);
        st_put_word(st_list_drag_word, 3);
    }
    draw_list_row_events(bottom, NULL, row);
}

static void change_definition(short field, short step)
{
    bool shared = st_word(st_list_state_word) != 0;
    void *data = field ? definition() : atari_mem + st_definition_index_word;
    if (!field || field == 2)
        st_put_word(st_header_redraw_word, 1);
    edit_list_setting(step, field_x(st_settings_x_word, field), title_y(), setting_field(field), data, 0);
    if (field > 4 && field != redraw_setting) {
        compute_list_layout();
        if (field == score_setting)
            notify_active_score_task();
        return;
    }
    if (field == 2) {
        short rows = st_word(st_list_visible_word);
        compute_list_layout();
        if (rows == st_word(st_list_visible_word))
            return;
    }
    redraw_list_editor();
    if (field <= 1 && (shared || st_word(st_list_state_word)))
        notify_active_score_task();
}

/* 0x11AA38 list_editor_click */
void list_editor_click(short column, short row_index, short mouse_step)
{
    /* The hit tester encodes scrollbar, row fields and toolbar separately.
       A toolbar hit has row 9999 and must never index the row table. */
    if (column < scrollbar_code) {
        if (row_index < 0 || row_index >= hyper_rows) {
            list_ruler_click(column);
        } else if (row_index + definition()[0] < hyper_rows) {
            void *row = list_row_definition(row_index);
            short bottom = row_bottom(row_index);
            if (st_word(st_event_keys_word) & control_key)
                drag_list_row(bottom, row);
            else
                list_grid_click(column, row_index, bottom, row);
        }
        return;
    }
    if (row_index < 0)
        return;
    if (column >= setting_base) {
        if (column - setting_base <= final_setting)
            change_definition((short)(column - setting_base), mouse_step);
    } else if (column == scrollbar_code || column > divider_code) {
        drag_list_scrollbar();
    } else if (column == divider_code) {
        drag_list_column_divider();
    } else if (row_index + definition()[0] < hyper_rows) {
        short field = (short)(column - row_field_base);
        void *row = list_row_definition(row_index);
        if (field > 0 && field <= title_columns)
            change_row_field(field, row_bottom(row_index), row, mouse_step);
        else if (!field && st_word(st_mouse_buttons_word) == right_button)
            open_list_definition_dialog(row, mouse_step);
        else if (!field)
            list_row_header_click(row_bottom(row_index), row);
    }
}

/* 0x11AF4A enforce_linked_row_exclusion */
void enforce_linked_row_exclusion(void *row, short mouse_step)
{
    if (!(((unsigned char *)row)[row_link] & linked))
        return;
    short half = list_row_half_grid(row);
    unsigned char *event = st_cell_pointer(st_object_events_ptr);
    /* D4 retains the click step on entry. Even an empty scan can request
       compaction. The original tests D4 at 0x11AF92. */
    int removed = mouse_step;
    while ((event = next_event_for_list_row(last_position, event, row)) != NULL) {
        removed |= clear_linked_list_rows_at_tick(offscreen, packed_tick(event), half, row);
        event += record_size;
    }
    if (removed) {
        st_run_cursor(st_decode_callback);
        compact_and_count(decoded(st_preview_object_ptr));
        seek_matching_decoded_event(decoded(st_preview_object_ptr));
        rebase_list_row_after_layout(row);
    }
}

/* 0x11B212 edit_list_definition */
void edit_list_definition(void *row, short mouse_step)
{
    unsigned char edited[row_bytes] = {0};
    memcpy(edited, row, row_bytes);
    short track = track_parameter_get(quantize_parameter, decoded(st_preview_object_ptr));
    short index = st_word(st_definition_index_word);
    short top = (short)(st_word(st_arrange_y_word) + dialog_offset);
    short action = run_dialog_at(dialog_number, 0, 1, atari_mem + st_row_dialog_words, edited,
                                 st_word(st_grid_left_word), top, dialog_fields);
    switch (action) {
    case 1:
        enforce_linked_row_exclusion(row, mouse_step);
        break;
    case 2:
        apply_list_track_quantize((signed char)track, edited);
        break;
    case 4:
        /* A2 becomes the old table base before the definition is restored.
           The final copy therefore lands in its first row (0x11B298). */
        memcpy(row, edited, row_bytes);
        row = row_table();
        st_put_word(st_definition_index_word, index);
        compute_list_layout();
        remap_all_list_rows(row, row_table());
        break;
    case remap_action:
        remap_list_row_events(0, row, edited);
        break;
    default:
        break;
    }
    memcpy(row, edited, row_bytes);
}
