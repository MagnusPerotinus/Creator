/* Entry insertion, list drags and deletion in the packed Arrange object. */
#include "arrange_commands.h"

enum {
    initial_stack = 0x28c1c,
    remove_entry = -1,
    last_duplicate_tick = 0xff000,
    maximum_shift = 350000,
    last_drag_tick = 0xffff0,
    name_bytes = 14,
    deleted_head = 0x7f000000       /* byte 0 = 0x7F: marked as deleted, as svc_23 does; svc_22 drops it */
};

/* 0x10D4EE compact_arrange_object */
void compact_arrange_object(void)
{
    st_put_word(st_working_object_word, arrange_object);
    compact_edited_track();
}

/* Open a gap of one entry (svc_21) at `address` and fill it: pattern event with zero transpose,
   offset 0 and the default name. */
static bool insert_pattern(uint32_t address, long relative, short pattern, short column)
{
    uint32_t saved = st_cursor_value();
    long snapped = snap_tick(relative, 1, 1);
    if (svc_21(st_pointer(address), st_pointer(address + entry_bytes)) & 1) {
        /* The export fell through after the alert, overwriting an existing
           entry even though the loader had refused to open a gap. */
        form_alert(1, (char *)atari_mem + st_add_failed_text);
        return false;
    }
    adjust_editor_event_counts(entry_records);
    st_set_cursor(address);
    set_decoded(st_flags_ptr, 0);
    set_position(snapped + first_bar);
    set_decoded(st_status_ptr, pattern_status | column);
    set_decoded(st_note_ptr, pattern);
    set_decoded(st_velocity_ptr, zero_transpose);
    st_run_cursor(st_encode_callback);
    st_set_cursor(address + record_size);
    store_arrange_position(0);
    st_set_cursor(address);
    write_arrange_name_records(atari_mem + st_default_entry_text);
    st_set_cursor(saved);
    return true;
}

/* 0x1112D4 add_new_pattern: a new, empty Arrange object (svc_17) holding one entry, pattern 1 in
   column 0 at bar 1. */
void add_new_pattern(void)
{
    svc_17(arrange_object);
    st_put_word(st_channels_second_word, 0);
    st_put_word(st_channels_first_word, 0);
    long first = svc_15(object_header, arrange_object);
    if (!insert_pattern((uint32_t)first, 0, 1, 0))
        return;
    first = svc_15(object_header, arrange_object);
    st_put_long(st_object_events_ptr, first);
    st_set_cursor((uint32_t)first);
    st_write_pointer(atari_mem + st_initial_stack_ptr, atari_mem + initial_stack);
    st_put_word(st_visible_rows_word, arrange_rows);
    st_put_word(st_cursor_row_word, 0);
}

/* 0x111788 add_pattern_entry */
void add_pattern_entry(long insertion_address, long relative_tick, short pattern, short column)
{
    insert_pattern((uint32_t)insertion_address, relative_tick, pattern, column);
}

/* 0x1116F0 insert_arrange_entry */
void insert_arrange_entry(void)
{
    if (check_arrange_event() || check_edit_allowed())
        return;
    uint32_t cursor = st_cursor_value();
    short next = (short)((decoded(st_status_ptr) + 1) & column_mask);   /* the new entry goes in the next column */
    set_decoded(st_relocate_ptr, edit_lock);   /* 0x4A038 = 1: hold the play routine while memory moves */
    bool inserted = insert_pattern(cursor, position() - first_bar, decoded(st_note_ptr), next);
    st_set_cursor(cursor);
    if (inserted)
        svc_1E(arrange_events());
    set_decoded(st_relocate_ptr, relocation_mask);
    hide_mouse();
    restore_mouse_shape(redraw_editor());
}

/* 0x11C034 duplicate_arrange_entry: add a copy of the pattern at the snapped tick; when an entry
   already starts there in the same column, an alert asks first (button 1 cancels). */
void *duplicate_arrange_entry(long target_tick, short pattern, short column)
{
    unsigned char *entry = arrange_events();
    if (target_tick > last_duplicate_tick)
        return entry;
    long tick = snap_tick(target_tick, 1, 0);
    while ((long)(be_read32(entry) & tick_mask) < tick)
        entry = following_entry(entry);
    if ((be_read32(entry) & tick_mask) != (uint32_t)tick || column != (signed char)entry[record_size - 1] ||
        form_alert(1, (char *)atari_mem + st_duplicate_text) != 1)
        add_pattern_entry((long)st_address(entry), tick - first_bar, pattern, column);
    return entry;
}

/* 0x11BFFE delete_arrange_event */
void delete_arrange_event(void)
{
    if ((short)count_events() <= entry_records) {
        alert_from_text(3, atari_mem + st_last_graphic_entry_byte);
        return;
    }
    svc_23();
    compact_arrange_object();
    adjust_editor_event_counts(-entry_records);
}

static void finish_edit(uint32_t cursor)
{
    svc_1E(arrange_events());
    decode_at(cursor);
    set_decoded(st_relocate_ptr, relocation_mask);
}

/* Delete the cursor entry and pull the later entries of its column up by the pattern's length. */
static void remove_pattern(uint32_t cursor, long start, long length, short column)
{
    if (count_events() <= entry_records) {
        alert_from_text(3, atari_mem + st_last_entry_byte);
        return;
    }
    set_decoded(st_relocate_ptr, edit_lock);
    svc_20(st_pointer(cursor), st_pointer(cursor + entry_bytes));
    adjust_editor_event_counts(-entry_records);
    decode_at(cursor);
    if (position() > last_position && !decoded(st_flags_ptr)) {
        previous_filtered_event();
        set_decoded(st_relocate_ptr, relocation_mask);
        return;
    }
    bool done = false;
    while (position() < start + length && !done)
        done = check_panic_key() != 0;
    if (!done)
        shift_column_events(-length, column, st_pointer(st_cursor_value()));
    finish_edit(cursor);
}

static long drop_tick(short row, bool append, long *shift)
{
    int current = st_word(st_cursor_row_word);
    long span = st_long(st_bar_ticks_long) * default_bars;
    if ((int32_t)row_address(row) > 0) {
        decode_at(row_address(row));
        return position() + (append || row == current ? span : 0);
    }
    /* A blank row before the source means bar one. Below the list,
       append four bars after the last populated row. */
    *shift = 0;
    if (row <= current)
        return first_bar;
    while (row > current && (int32_t)row_address(row) < 1)
        --row;
    decode_at(row_address(row));
    return position() + span;
}

/* List view drag: insert a copy of the cursor entry at the row under the mouse (one or two rows
   below the list append it) and push the later entries of the column back by its length. */
static void copy_to_row(short column, long length)
{
    if (check_edit_allowed())
        return;
    int mouse_y = st_word(st_mouse_y_word) + st_word(st_baseline_word) - 2;
    st_put_word(st_mouse_y_word, mouse_y);
    short distance = (short)(mouse_y - st_word(st_arrange_y_word));
    short row = (short)(distance / st_word(st_font_height_word));
    short last = st_word(st_visible_rows_word);
    bool append = row == last + 1 || row == last + 2;
    if (append)
        row = last;
    if (row < 0 || row > last)
        return;

    uint32_t source = row_address(st_word(st_cursor_row_word));
    unsigned char name[name_bytes] = {0};
    st_set_cursor(source);
    read_arrange_entry_name(name);
    st_set_cursor(source);
    read_arrange_entry();
    signature_at_position(st_long(st_entry_time_long) + first_bar);
    long target = drop_tick(row, append, &length);
    decode_at(source);
    set_position(target > last_position ? last_drag_tick : target);
    st_put_word(st_cursor_row_word, row);
    set_decoded(st_relocate_ptr, edit_lock);
    if (!insert_pattern(source, position() - first_bar, decoded(st_note_ptr), column)) {
        set_decoded(st_relocate_ptr, relocation_mask);
        return;
    }
    write_arrange_name_records(name);
    svc_1E(arrange_events());
    uint32_t inserted = st_cursor_value();
    if (!check_panic_key())
        shift_column_events(length, column, st_pointer(st_cursor_value()));
    finish_edit(inserted);
}

/* 0x1113F2 delete_or_move_arrange_entry */
void delete_or_move_arrange_entry(short action)
{
    uint32_t cursor = st_cursor_value();
    if (check_arrange_event())
        return;
    read_arrange_entry();
    find_pattern_length();
    long length = st_long(st_pattern_length_long);
    st_run_cursor(st_decode_callback);
    short column = (short)(decoded(st_status_ptr) & column_mask);
    if (length > maximum_shift || length < 0)
        length = 0;
    if (action == remove_entry)
        remove_pattern(cursor, position(), length, column);
    else
        copy_to_row(column, length);
}

/* 0x1116D6 delete_arrange_entry_command */
void delete_arrange_entry_command(void)
{
    delete_or_move_arrange_entry(remove_entry);
    hide_mouse();
    restore_mouse_shape(redraw_editor());
}

/* A valid entry: a pattern event (status 0x3x, not a continuation), then exactly three
   continuation records. */
static bool valid_entry(const unsigned char *head)
{
    if ((be_read32(head) & UINT32_C(0x80f00000)) != UINT32_C(0x00300000))
        return false;
    for (int index = 1; index < entry_records; ++index)
        if (!(head[index * record_size] & continuation))
            return false;
    return !(head[entry_bytes] & continuation);
}

/* 0x11383A check_arrange_data: mode 0 only checks and offers a repair (alert button 2); mode 1
   deletes the broken entries. Skipped under external sync. */
void check_arrange_data(short mode)
{
    unsigned char *entry = st_pointer((uint32_t)svc_15(object_header, arrange_object));
    if (decoded(st_external_sync_ptr))
        return;
    bool invalid = false;
    for (; packed_tick(entry) < tick_mask; entry = following_entry(entry)) {
        if (!valid_entry(entry)) {
            invalid = true;
            if (mode)
                be_write32(entry, deleted_head);
        }
    }
    if (mode) {
        svc_22(arrange_object);
    } else if (invalid && form_alert(2, (char *)atari_mem + st_bad_arrange_text) == 2) {
        check_arrange_data(1);
        redraw_editor();
    }
}
