/* GEM selection, filter buttons and the editor's toolbar commands. */
#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

/* xor_mode/replace_mode: vswr_mode MD_XOR and MD_REPLACE; checked/disabled: GEM ob_state bits.
   The *_button and *_option values are objects of the editor tree, the *_key values the scan codes
   (high byte) they stand for: Return 0x1C, A 0x1E and the ISO key 0x60. */
enum {
    xor_mode = 3,
    replace_mode = 1,
    arrange_blank_offset = 8,
    gem_depth = 8,
    checked = 4,
    disabled = 8,
    extension_button = 0x11,
    filter_changed = 999,
    pseudo_filter = 8,              /* filter index of the pseudo events, status 0x70 */
    status_step = 16,               /* filter index n stands for status 0x80 + 16 * n */
    pseudo = 0x70,
    cursor_button = 0x14,
    down_button,
    up_button,
    follow_button,
    play_option = 0x19,
    enable_step_option = 0x1b,
    key_option = 0x1d,
    grid_button = 0x1f,
    tick_button,
    remove_button,
    return_button,
    matrix_button = 0x24,
    snap_option,
    matrix_a_button = 0x28,
    matrix_option = 0x2a,
    matrix_extra_button = 0x2c,
    return_key = 0x1c00,
    matrix_a_key = 0x1e00,
    matrix_extra_key = 0x6000,
    refresh_after_undo = 0x40,
    edit_finished = 0xb00           /* word to 0x4A038: byte 0x0B, the play routine relocates */
};

/* 0x10D468 update_preview_request */
void update_preview_request(void)
{
    if (st_word(st_preview_enabled_word))
        set_decoded(st_preview_request_ptr, decoded(st_step_mode_ptr) | !decoded(st_run_ptr));
}

/* 0x10E9F2 preview_and_invert_event_column */
short preview_and_invert_event_column(void)
{
    update_preview_request();
    return invert_event_column();
}

/* 0x10E9FE invert_event_column */
short invert_event_column(void)
{
    short column = st_word(st_event_column_word);
    if (column < 0 || column >= column_count)
        return 0;
    bool extension = st_word(st_layout_row_word) != 0;
    int left = st_word(st_arrange_x_word);
    int top = row_baseline(st_word(st_cursor_row_word)) - st_word(st_baseline_word);
    unsigned char rectangle[4 * sizeof(short)];
    be_write16(rectangle, (uint16_t)(left + column_edge(extension, column)));
    be_write16(rectangle + 2, (uint16_t)top);
    be_write16(rectangle + 4, (uint16_t)(left + column_edge(extension, column + 1)));
    be_write16(rectangle + 3 * sizeof(short), (uint16_t)(top + st_word(st_font_height_word) - 1));
    short handle = st_word(st_vdi_word);
    vswr_mode(handle, xor_mode);
    vr_recfl(handle, rectangle);
    return vswr_mode(handle, replace_mode);
}

/* 0x10EAC0 draw_cursor_event_line */
void draw_cursor_event_line(void)
{
    bool arrange = !st_word(st_editor_open_word);
    if (arrange)
        show_cursor_arrange_entry();
    short left = st_word(st_arrange_x_word);
    short baseline = row_baseline(st_word(st_cursor_row_word));
    if (position() < tick_mask || decoded(st_flags_ptr)) {
        draw_event_line(left, baseline);
    } else {
        int offset = arrange ? arrange_blank_offset : 0;
        draw_text_fast(left, baseline, st_read_pointer(atari_mem + st_blank_line_ptr + offset));
    }
}

/* 0x10EBEC select_event_column */
void select_event_column(short new_column)
{
    if (new_column == st_word(st_event_column_word))
        return;
    invert_editor_selection();
    st_put_word(st_event_column_word, new_column);
    restore_mouse_shape(invert_event_column());
}

/* 0x10DE5A object_change_state_bits */
void object_change_state_bits(short enabled, short item_index, short mask, void *object_tree)
{
    if (enabled)
        object_set_state_bits(item_index, mask, object_tree);
    else
        object_clear_state_bits(item_index, mask, object_tree);
}

/* 0x10DDF2 object_change_state_and_draw */
void object_change_state_and_draw(short enabled, short item, void *tree)
{
    int height = st_word(st_work_height_word);
    if (st_word(st_score_active_word) || st_word(st_hyper_enabled_word))
        height = st_word(st_editor_bottom_word) - st_word(st_work_y_word);
    object_change_state_bits(enabled, item, disabled, tree);
    objc_draw(tree, item, gem_depth, st_word(st_work_x_word), st_word(st_work_y_word),
              st_word(st_work_width_word), (short)(height + 3));
}

/* 0x10DDAC show_editor_option */
void show_editor_option(short enabled, short button_index, short menu_index)
{
    if (menu_index > 0)
        object_change_state_bits(enabled, menu_index, checked, st_cell_pointer(st_menu_tree_ptr));
    if (button_index >= 0)
        object_change_state_and_draw((short)!enabled, button_index, st_cell_pointer(st_editor_tree_ptr));
}

/* 0x10DD82 toggle_editor_option */
void toggle_editor_option(short button_index, short menu_index, void *option_word)
{
    short enabled = toggle_boolean_word((short)be_read16(option_word));
    be_write16(option_word, (uint16_t)enabled);
    show_editor_option(enabled, button_index, menu_index);
    wait_mouse_release();
}

static short filter_button(int index)
{
    return (short)be_read16(atari_mem + st_filter_ids_word + 2 * index);
}

/* 0x10DCF0 set_editor_filter_button */
void set_editor_filter_button(short filter_index, short new_state)
{
    short item = filter_button(filter_index);
    void *tree = st_cell_pointer(st_editor_tree_ptr);
    if (new_state < 0)
        new_state = (short)!object_state_test(item, disabled, tree);
    be_write16(atari_mem + st_editor_filters_word + 2 * filter_index, (uint16_t)new_state);
    if (filter_index == text_filter)
        st_put_word(st_text_filter_word, !new_state);
    if (filter_index == extension_filter)
        st_put_word(st_skip_extensions_word, new_state);
    object_change_state_and_draw(new_state, item, tree);
    /* Filtering either parent group also hides its continuations. */
    if (st_word(st_filter_seven_word) || st_word(st_special_filter_word)) {
        st_put_word(st_skip_extensions_word, 1);
        object_change_state_and_draw(1, extension_button, tree);
    }
}

/* 0x10DC2E handle_editor_filter_click: a click toggles the event type's filter; dragging the button
   into the list inserts a new event of that type (or a text event) there instead. */
short handle_editor_filter_click(short item_index)
{
    short index = 0;
    while (index <= extension_filter && filter_button(index) != item_index)
        ++index;
    if (index > extension_filter)
        return 0;
    if (index == extension_filter || !drag_editor_button(item_index, st_cell_pointer(st_editor_tree_ptr))
        || st_word(st_mouse_x_word) <= (short)(st_word(st_arrange_x_word) - editor_margin)) {
        set_editor_filter_button(index, -1);
        return filter_changed;
    }

    set_editor_filter_button(index, 0);
    if (index == text_filter) {
        short row = mouse_row_from_baseline(st_word(st_arrange_y_word));
        select_event_row(st_word(st_event_column_word), row);
        st_put_word(st_event_keys_word, 1);
        insert_text_event();
        return 0;
    }
    short status = index == pseudo_filter ? pseudo : (short)(note_off + index * status_step);
    return insert_event_from_editor_button(status);
}

/* One row up or down, or 30 rows (follow_limit) for a larger step; a negative step reverses. */
static void move_rows(bool forward, int step)
{
    if (step < 0) {
        forward = !forward;
        step = -step;
    }
    if (step > 1) {
        if (position() >= tick_mask && !decoded(st_flags_ptr))
            return;
        for (int count = 0; count < follow_limit; ++count) {
            if (forward)
                check_panic_key();
            else
                previous_filtered_event();
        }
        draw_editor_view(0);
    } else if (forward) {
        editor_cursor_down();
    } else {
        editor_cursor_up();
    }
    set_decoded(st_step_mode_ptr, 1);
}

/* Undo through the loader's key table (the Undo key's code); with both_buttons (Shift+Undo, see
   editor_keys.c) the whole object is reloaded into the editor. */
static void undo_editor_change(short step)
{
    if (st_word(st_object_state_word) != 1)
        return;
    st_run_cursor(st_decode_callback);
    svc_0C(undo_scan);
    short object = st_word(st_working_object_word);
    st_put_long(st_object_events_ptr, svc_15(object_header, object));
    if (step == both_buttons)
        refresh_working_object_in_editor(object, refresh_after_undo);
    else
        count_events();
    seek_matching_decoded_event(st_word(st_working_object_word));
    redraw_editor();
    set_decoded(st_relocate_ptr, edit_finished);
}

/* 0x112EFA handle_editor_row_action */
void handle_editor_row_action(short item, short step)
{
    switch (item) {
    case cursor_button:
        /* Right button scrubs, left button drags the cursor, until both are released. */
        do {
            if (st_word(st_mouse_buttons_word) == 2)
                scrub_from_editor_cursor();
            if (st_word(st_mouse_buttons_word) == 1)
                drag_editor_cursor();
            read_mouse();
        } while (st_word(st_mouse_buttons_word));
        break;
    case down_button:
    case up_button:
        move_rows(item == down_button, step);
        break;
    case follow_button:
        set_decoded(st_step_mode_ptr, 0);
        break;
    case play_option:
        toggle_editor_option(item, -1, st_cell_pointer(st_option_ptr));
        break;
    case preview_option:
        toggle_editor_option(item, -1, atari_mem + st_preview_enabled_word);
        break;
    case enable_step_option:
        toggle_editor_option(item, -1, atari_mem + st_step_enabled_word);
        break;
    case position_option:
        toggle_editor_option(item, -1, atari_mem + st_move_tail_word);
        open_object_in_editor(-1);
        break;
    case key_option:
        toggle_editor_option(item, -1, atari_mem + st_key_mode_word);
        song_header_set(key_setting, st_word(st_key_mode_word));
        apply_song_transport_settings();
        break;
    case step_option:
        toggle_editor_option(item, -1, atari_mem + st_step_insert_word);
        break;
    case grid_button:
    case tick_button:
        quantize_selected_event((short)(item == grid_button));
        break;
    case remove_button:
        remove_cursor_event(0);
        break;
    case return_button:
        st_put_word(st_scan_word, return_key);
        handle_editor_key_and_remember_end();
        break;
    case undo_button:
        undo_editor_change(step);
        break;
    case matrix_button:
        toggle_matrix_display();
        break;
    case snap_option:
        toggle_editor_option(item, -1, atari_mem + st_matrix_snap_word);
        break;
    case matrix_option:
        toggle_editor_option(item, -1, atari_mem + st_matrix_option_word);
        break;
    case matrix_a_button:
    case matrix_extra_button:
        st_put_word(st_scan_word, item == matrix_a_button ? matrix_a_key : matrix_extra_key);
        st_put_word(st_event_keys_word, step > 0);
        if (st_word(st_matrix_enabled_word))
            matrix_editor_click(matrix_key);
        break;
    default: {
        short result = handle_editor_filter_click(item);
        if (result == filter_changed)
            draw_editor_view(0);
        else if (result)
            redraw_editor();
        break;
    }
    }
}
