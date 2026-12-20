/* Arrange and the event editor reuse the same row pointers and filters. */
#include "editor_session.h"

/* main_list: main tree object of the Arrange list. */
enum { saved_rows = 27, filter_count = 9, main_list = 84, arrange_chars = 24 };

static void swap_word(int active, int other)
{
    uint16_t value = be_read16(atari_mem + active);
    be_write16(atari_mem + active, be_read16(atari_mem + other));
    be_write16(atari_mem + other, value);
}

/* 0x125560 swap_arrange_and_editor_layout: exchange the active list state (rows, filters, cursor,
   geometry) with the copy kept for the other page. */
void swap_arrange_and_editor_layout(void)
{
    for (int row = 0; row < saved_rows; ++row) {
        unsigned char *saved = atari_mem + st_other_entries_long + row * object_slot_bytes;
        uint32_t previous = row_address(row);
        set_row_address(row, be_read32(saved));
        be_write32(saved, previous);
    }
    for (int index = 0; index < filter_count; ++index)
        swap_word(st_editor_filters_word + index * 2, st_other_filters_word + index * 2);
    swap_word(st_skip_extensions_word, st_other_extensions_word);
    swap_word(st_attribute_filter_word, st_other_attribute_word);
    swap_word(st_editor_chars_word, st_other_width_word);
    swap_word(st_event_column_word, st_other_column_word);
    swap_word(st_layout_row_word, st_other_layout_word);

    uint32_t cursor = st_cursor_value();
    st_set_cursor((uint32_t)st_long(st_other_cursor_long));
    st_put_long(st_other_cursor_long, (long)cursor);
    long events = st_long(st_object_events_ptr);
    st_put_long(st_object_events_ptr, st_long(st_other_events_ptr));
    st_put_long(st_other_events_ptr, events);
    st_put_word(st_cached_word, 0);
    swap_word(st_visible_rows_word, st_other_rows_word);
    swap_word(st_cursor_row_word, st_other_row_word);
    swap_word(st_arrange_x_word, st_other_x_word);
    swap_word(st_arrange_y_word, st_other_y_word);
    swap_word(st_editor_right_word, st_other_right_word);
    compute_editor_row_bounds();
}

/* 0x10A326 remember_or_find_event */
short remember_or_find_event(short remember, short object)
{
    if (remember) {
        st_put_long(st_remember_cursor_long, (long)st_cursor_value());
        st_run_cursor(st_decode_callback);
        st_put_long(st_remember_tick_long, position());
        st_put_word(st_remember_status_word, decoded(st_status_ptr));
        st_put_word(st_remember_note_word, decoded(st_note_ptr));
        st_put_word(st_remember_velocity_word, decoded(st_velocity_ptr));
        return 1;
    }

    /* A track can move while the editor is open. Find its old record by
       value, then report whether the row needs repainting. */
    uint32_t start = (uint32_t)svc_15(object_header, object);
    decode_at(start);
    do {
        if (st_long(st_remember_tick_long) == position() &&
            st_word(st_remember_status_word) == decoded(st_status_ptr) &&
            st_word(st_remember_note_word) == decoded(st_note_ptr) &&
            st_word(st_remember_velocity_word) == decoded(st_velocity_ptr))
            return (short)((uint32_t)st_long(st_remember_cursor_long) != st_cursor_value());
    } while (!check_panic_key());
    st_set_cursor(start);
    return 1;
}

/* 0x10B282 current_arrange_tick_offset: in Arrange mode, the start of the cursor entry's pattern
   (entry position from bar 1 minus its offset); 0 otherwise. */
long current_arrange_tick_offset(void)
{
    if (!song_header_get(arrange_setting))
        return 0;
    if (st_word(st_editor_open_word))
        return st_long(st_tick_offset_long);

    uint32_t cursor = st_cursor_value();
    st_run_cursor(st_decode_callback);
    long tick = position();
    st_set_cursor(cursor + record_size);
    long offset = decode_arrange_event();
    st_set_cursor(cursor);
    return tick - first_bar - offset;
}

/* 0x10E09E publish_arrange_tick_offset */
void publish_arrange_tick_offset(void)
{
    uint32_t offset = (uint32_t)st_long(st_tick_offset_long);
    be_write32(st_cell_pointer(st_published_origin_ptr), offset);
    be_write32(st_cell_pointer(st_transport_origin_ptr), offset);
    be_write32(st_cell_pointer(st_editor_origin_ptr), st_word(st_global_position_word) ? offset : 0);
}

/* 0x111B32 position_editor_list */
void position_editor_list(void)
{
    list_coordinates(editor_tree(), list_item);
    st_put_word(st_visible_rows_word, single_pane_rows);
    compute_editor_layout();
    st_put_word(st_visible_rows_word, arrange_rows);
    list_coordinates(st_cell_pointer(st_main_tree_ptr), main_list);
    st_put_word(st_arrange_y_word, st_word(st_arrange_y_word) + st_word(st_baseline_word));
    st_put_word(st_editor_chars_word, arrange_chars);
    compute_editor_row_bounds();
    st_put_word(st_draw_channels_word, -1);
}
