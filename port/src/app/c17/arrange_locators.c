/* Stored locators include pre-roll. The right edge is inclusive. */
#include "arrange_commands.h"

/* locator_slots stored locator pairs follow the current ones in the song header; invalid_slot is
   the error code put in the loader status word; a length >= open_length counts as an open end. */
enum { locator_slots = 9, invalid_slot = 0x1f, open_length = 0xbb800 };

static long pre_roll(void)
{
    return (long)be_read32(st_cell_pointer(st_pre_roll_ptr));
}

/* 0x1234CC header_position_get */
long header_position_get(short setting)
{
    return pre_roll() + song_header_get(setting) - first_bar;
}

/* 0x1234E2 header_position_set */
void header_position_set(short setting, long tick)
{
    song_header_set(setting, tick - pre_roll() + first_bar);
}

/* 0x11EB80 set_locators */
void set_locators(long left, long right)
{
    header_position_set(locator_setting, snap_tick(left, 0, 1));
    header_position_set(header_setting, snap_tick(right, 0, 1) - 1);
    redraw_locators_and_apply_transport();
}

/* 0x11EBD2 redraw_locators_and_apply_transport */
void redraw_locators_and_apply_transport(void)
{
    if (!st_word(st_editor_open_word))
        draw_locators();
    apply_song_transport_settings();
}

/* 0x11EBE8 store_recall_locators */
void store_recall_locators(short store, short index)
{
    if (index < 0 || index >= locator_slots) {
        set_decoded(st_loader_status_ptr, invalid_slot);
        return;
    }
    short left = (short)(locator_setting + (index + 1) * object_slot_bytes);
    short right = (short)(header_setting + (index + 1) * object_slot_bytes);
    if (store) {
        song_header_set(left, song_header_get(locator_setting));
        song_header_set(right, song_header_get(header_setting));
        return;
    }
    long begin = song_header_get(left);
    set_song_position(pre_roll() + begin);
    st_put_long(st_stored_locator_long, begin);
    song_header_set(locator_setting, begin);
    st_put_long(st_entry_header_long, song_header_get(right));
    song_header_set(header_setting, st_long(st_entry_header_long));
    redraw_locators_and_apply_transport();
}

/* 0x115D0C sync_locators_to_editor_cursor: while the editor plays in step mode, put the locators
   around the bar at the cursor event (at least one bar past the song position). */
void sync_locators_to_editor_cursor(void)
{
    if (st_word(st_editor_open_word) != 1 || !decoded(st_run_ptr) || !decoded(st_step_mode_ptr) ||
        decoded(st_external_sync_ptr))
        return;
    long tick = packed_tick(st_pointer(st_cursor_value()));
    if (tick < 0)
        return;
    long start = st_long(st_tick_offset_long) + tick;
    if (start >= tick_mask)
        return;
    signature_at_position(start);
    long bar = st_long(st_bar_ticks_long);
    long end = start + bar;
    if (end < song_position())
        end = song_position() + bar;
    set_locators(start - first_bar, end - first_bar);
}

/* 0x1121C4 locators_to_arrange_entry */
void locators_to_arrange_entry(short locate)
{
    uint32_t saved = st_cursor_value();
    if (check_arrange_event())
        return;
    if (locate)
        set_song_position(position());
    long tick = position();
    long begin = tick - first_bar;
    find_pattern_length();
    long length = st_long(st_pattern_length_long);
    if (length >= open_length) {
        signature_at_position(tick);
        length = st_long(st_bar_ticks_long) * default_bars;
    }
    set_locators(begin, begin + length);
    decode_at(saved);
}
