/* Translate between song ticks, pattern time and the four Arrange columns. */
#include "arrange_commands.h"

/* first_column_slot: play slot 1 plays track 1 of column 0; column c's tracks start at slot 1 + 16 * c. */
enum { object_limit = 0x650, first_column_slot = 1, error_left = 200, error_top = 100 };

/* 0x10B2E6 find_arrange_offset_for_pattern: in Arrange mode, for the last entry of the pattern that
   starts by `tick_limit`, its position from bar 1 minus its entry offset; else 0. */
long find_arrange_offset_for_pattern(short pattern_index, long tick_limit)
{
    if (!song_header_get(arrange_setting))
        return 0;
    uint32_t saved = st_cursor_value();
    save_restore_filter_flags(1, 1);
    st_put_word(st_special_filter_word, 0);
    seek_first_event_and_test_empty(arrange_object);
    long offset = 0;
    while (position() <= tick_limit) {
        if (decoded(st_note_ptr) == pattern_index && (decoded(st_status_ptr) & status_mask) == pattern_status &&
            !decoded(st_flags_ptr)) {
            long start = position();
            st_set_cursor(st_cursor_value() + record_size);
            offset = start - first_bar - decode_arrange_event();
            st_set_cursor(st_cursor_value() - record_size);
        }
        if (check_panic_key())
            break;
    }
    save_restore_filter_flags(0, 0);
    st_set_cursor(saved);
    return offset;
}

/* 0x10B39C recorded_track_arrange_offset */
long recorded_track_arrange_offset(short object, long tick_limit)
{
    short pattern = (short)((short)(object - tracks_per_pattern) / tracks_per_pattern);
    if (st_word(st_selected_track_word) >= tracks_per_pattern && pattern > 1)
        --pattern;
    return find_arrange_offset_for_pattern(pattern, tick_limit);
}

/* 0x10B3E8 arrange_column_slot: the first play slot of the column that plays the pattern (0: none). */
short arrange_column_slot(short pattern_index)
{
    if (!song_header_get(arrange_setting))
        return first_column_slot;
    const unsigned char *slots = st_cell_pointer(st_slot_object_ptr);
    long object = object_number(0, pattern_index);
    if ((long)be_read32(slots) == object)
        return first_column_slot;
    for (short column = 0; column < columns; ++column) {
        short slot = (short)(first_column_slot + column * tracks_per_pattern);
        if ((long)be_read32(slots + slot * object_slot_bytes) == object)
            return slot;
    }
    return 0;
}

/* 0x11CA38 pattern_object_limit */
short pattern_object_limit(short pattern_index)
{
    short limit = object_number((short)(st_word(st_last_row_word) + 1), pattern_index);
    return limit > object_limit ? object_limit : limit;
}

/* 0x111EF0 arrange_pattern_coupled_while_stopped */
short arrange_pattern_coupled_while_stopped(void)
{
    return (short)(!decoded(st_external_sync_ptr) && !decoded(st_recording_ptr) && st_word(st_coupled_word));
}

/* 0x127A1E prepare_arrange_pattern_offset */
void prepare_arrange_pattern_offset(void *offset_out)
{
    read_arrange_entry();
    long offset = st_long(st_entry_offset_long);
    be_write32(offset_out, (uint32_t)offset);
    st_put_long(st_tick_offset_long, position() - offset - first_bar);
    publish_arrange_tick_offset();
    find_pattern_length();
}

/* 0x112352 find_pattern_length */
void find_pattern_length(void)
{
    uint32_t saved = st_cursor_value();
    long start = position();
    st_put_long(st_arrange_edit_long, start);
    bool found = seek_channel_event((short)(decoded(st_status_ptr) & channel_mask)) != 0;
    st_put_long(st_pattern_length_long, found ? position() - start : tick_mask);
    /* Restore only the cursor. The decoded fields still describe the next entry. */
    st_set_cursor(saved);
}

/* 0x112B1C check_arrange_event */
short check_arrange_event(void)
{
    st_run_cursor(st_decode_callback);
    if (!decoded(st_flags_ptr) && (decoded(st_status_ptr) & status_mask) == pattern_status)
        return 0;
    draw_text_fast(error_left, error_top, atari_mem + st_pattern_error_text);
    return 1;
}
