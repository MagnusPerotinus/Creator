/* Move, duplicate and resize a pattern while tracking its XOR outline. */
#include "arrange_graphics.h"

/* drag_cursor and sizing_cursor are graf_mouse shapes (4 FLAT_HAND, 3 POINT_HAND); tick_item is the
   main tree object that shows the dragged position (or the delete label), tick_format its field format. */
enum { drag_cursor = 4, sizing_cursor = 3, scroll_step = 16, tick_item = 0x67, tick_format = 0x3c,
       corner_width = 16, delete_width = 13 };

/* 0x11B4EC auto_scroll_arrange_drag */
void auto_scroll_arrange_drag(void)
{
    if (mouse_y() >= st_word(st_area_y_word) && mouse_y() <= area_bottom())
        return;
    short step = mouse_y() < st_word(st_area_y_word) ? -scroll_step : scroll_step;
    hide_mouse();
    update_arrange_drag_frame(erase_frame);
    restore_mouse_shape(scroll_event_list(step));
}

/* Dropping a pattern right of the Arrange area deletes it. */
static bool over_delete_area(void)
{
    short edge = (short)(st_word(st_area_x_word) + st_word(st_area_width_word) + ruler_margin);
    return mouse_x() > edge;
}

static void start_outline(void)
{
    update_arrange_drag_frame(reset_frame);
    st_put_word(st_arrange_drag_width_word, st_word(st_arrange_drag_width_word) - st_word(st_arrange_drag_x_word));
    st_put_word(st_arrange_drag_height_word, st_word(st_arrange_drag_height_word) - st_word(st_arrange_drag_y_word));
}

/* Shift held: drop a copy. Otherwise move the entry; with Alternate also move the later
   entries of the column by the same distance. Then re-sort and let the play routine relocate. */
static void apply_drop(unsigned char *entry, long start, long tick, short column)
{
    short original = entry_column(entry);
    if (read_shift_state() & shift_keys) {
        void *copy = duplicate_arrange_entry(tick, (signed char)*entry, column);
        st_set_cursor(st_address(copy));
    } else {
        be_write32(entry, (be_read32(entry) & ~(uint32_t)tick_mask) | (uint32_t)tick);
        entry[record_size - 1] = (unsigned char)((entry[record_size - 1] & status_mask) | column);
        if (st_word(st_event_keys_word) == alternate_key)
            shift_column_events(tick - start, column, entry + record_size);
    }
    hide_mouse();
    graf_mouse(0, NULL);
    update_arrange_drag_frame(erase_frame);
    svc_1E(arrange_events());
    redraw_arrange_column(column == original ? column : all_columns);
    set_decoded(st_relocate_ptr, relocation_mask);
}

/* 0x11C0CA drag_arrange_entry: a press in the box's lower right corner resizes it, a held press
   drags the outline, snapped to the grid, until the button is released. */
void drag_arrange_entry(void)
{
    unsigned char *entry = cursor_entry_address();
    short grab = (short)(mouse_y() - st_word(st_arrange_drag_y_word));
    short previous_column = entry_column(entry);
    long start = packed_tick(entry);
    read_arrange_entry();
    if (mouse_y() > (short)(st_word(st_arrange_drag_height_word) - st_word(st_font_height_word)) &&
        mouse_x() > (short)(st_word(st_arrange_drag_width_word) - corner_width)) {
        resize_arrange_entry(start);
        return;
    }
    if (!mouse_button_held(drag_cursor))
        return;

    start_outline();
    long previous_tick = 0;
    short column = previous_column;
    do {
        auto_scroll_arrange_drag();
        st_put_word(st_mouse_y_word, mouse_y() - grab);
        long offset = arrange_next_relative_position(entry);
        long tick = snap_tick(arrange_tick_at_mouse() - offset, 1, 0) + offset;
        column = arrange_column_at_mouse();
        if (over_delete_area()) {
            draw_object_text_padded(delete_width, tick_item, atari_mem + st_delete_label_text,
                                    st_cell_pointer(st_main_tree_ptr));
            update_arrange_drag_frame(erase_frame);
            previous_column = 0;
        } else if (tick != previous_tick || column != previous_column) {
            st_put_word(st_arrange_drag_x_word, arrange_column_x(column));
            st_put_word(st_arrange_drag_y_word, arrange_position_to_y(tick));
            hide_mouse();
            update_arrange_drag_frame(move_frame);
            short result = draw_object_parameter_field(tick - first_bar - offset, tick_format, tick_item,
                                                       st_cell_pointer(st_main_tree_ptr));
            restore_mouse_shape(result);
            previous_column = column;
            previous_tick = tick;
        }
    } while (read_mouse());

    if (over_delete_area()) {
        delete_arrange_event();
        hide_mouse();
        restore_mouse_shape(graf_mouse(0, NULL));
    } else {
        apply_drop(entry, start, previous_tick, column);
    }
}

/* 0x11C2F8 resize_arrange_entry: drag the box's bottom edge; on release the later entries of the
   column move so the next one starts at the new end. */
void resize_arrange_entry(long original_tick)
{
    unsigned char *entry = cursor_entry_address();
    short grab = (short)(mouse_y() - st_word(st_arrange_drag_height_word));
    short column = entry_column(entry);
    long start = packed_tick(entry);
    if (!mouse_button_held(sizing_cursor))
        return;

    start_outline();
    long previous = original_tick;
    long end = start;
    do {
        st_put_word(st_mouse_y_word, mouse_y() - grab);
        end = snap_tick(arrange_tick_at_mouse(), 1, 0);
        if (end < start)
            end = start;
        if (end != previous) {
            st_put_word(st_arrange_drag_height_word, arrange_position_to_y(end) - 1 - st_word(st_arrange_drag_y_word));
            hide_mouse();
            update_arrange_drag_frame(move_frame);
            st_put_long(st_pattern_length_long, end - start);
            st_put_word(st_boxed_text_word, 1);
            restore_mouse_shape(draw_pattern_length());
            previous = end;
        }
    } while (read_mouse());

    if (end > start) {
        long next = next_arrange_event_in_column(entry);
        shift_column_events(end - next, column, entry + record_size);
    } else {
        form_alert(1, (char *)atari_mem + st_resize_alert_text);
    }
    hide_mouse();
    update_arrange_drag_frame(erase_frame);
    svc_1E(arrange_events());
    redraw_arrange_column(column);
    set_decoded(st_relocate_ptr, relocation_mask);
    hide_mouse();
    restore_mouse_shape(graf_mouse(0, NULL));
}

static void toggle_previous(void)
{
    xor_arrange_drag_frame(st_word(st_old_drag_x_word), st_word(st_old_drag_y_word),
                           st_word(st_old_drag_width_word), st_word(st_old_drag_height_word));
}

/* 0x11C440 update_arrange_drag_frame: the outline is drawn in XOR, so drawing the old rectangle
   again erases it; frame_hidden in the old x marks that none is on screen. */
void update_arrange_drag_frame(short action)
{
    if ((action == erase_frame || action == move_frame) && st_word(st_old_drag_x_word) != frame_hidden)
        toggle_previous();
    if (action == erase_frame || action == reset_frame) {
        st_put_word(st_old_drag_x_word, frame_hidden);
    } else if (action == move_frame || action == show_frame) {
        st_put_word(st_old_drag_x_word, st_word(st_arrange_drag_x_word));
        st_put_word(st_old_drag_y_word, st_word(st_arrange_drag_y_word));
        st_put_word(st_old_drag_width_word, st_word(st_arrange_drag_width_word));
        st_put_word(st_old_drag_height_word, st_word(st_arrange_drag_height_word));
        toggle_previous();
    }
}

/* 0x11C4BC xor_arrange_drag_frame */
void xor_arrange_drag_frame(short left, short top, short width, short height)
{
    clip_arrange_area();
    draw_field_frame_xor(left, top, width, height);
    redraw_work_area();
}
