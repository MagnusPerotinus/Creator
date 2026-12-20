/* Creator's event list uses 16-byte row descriptors. The first byte
   selects the status and channel. The second selects a note or control. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    channel_byte = record_size - 1,
    channel_mask = 15,
    row_count = 16,
    row_size = 16,
    pseudo = 0x70,
    controller = 0xb0,
    bend = 0xe0,
    sysex = 0xf0,
    high_value_bit = 8,
    high_value = 128,
    last_position = 0xffff0,
    last_start = 0xff800,
    first_bar = 7680,
    initial_distance = 0xffffff,
    field_byte_shift = 24,
    field_value_shift = 15,
    field_channel_shift = 8
};

/* 0x118838 backtrack_to_list_position */
void *backtrack_to_list_position(long tick, void *event)
{
    unsigned char *cursor = event;
    unsigned char *first = st_cell_pointer(st_object_events_ptr);
    while (cursor > first) {
        unsigned char *previous = cursor - record_size;
        if (packed_tick(previous) < (tick & tick_mask))
            break;
        cursor = previous;
    }
    return cursor;
}

/* 0x11885A find_event_at_or_after */
void *find_event_at_or_after(long target_tick, void *first_event)
{
    unsigned char *event = first_at_or_after(target_tick, first_event);
    return packed_tick(event) >= tick_mask ? NULL : event;
}

/* 0x118886 find_event_at_position */
void *find_event_at_position(long tick, void *first)
{
    tick &= tick_mask;
    if (tick > last_position)
        tick = last_position;
    unsigned char *event = first_at_or_after(tick, first);
    if (packed_tick(event) >= tick_mask && event != first) {
        do {
            event -= record_size;
        } while (event != first && (*event & continuation));
    }
    return event;
}

/* True when an event belongs to a list row: same status, same channel unless all channels are listed or
   it is SysEx, and except for program, pressure and bend the same selector byte (0 matches any
   with wildcard). Note offs (note on with velocity 0) never match. */
static bool matches_row(const unsigned char *event, const unsigned char *row, bool wildcard)
{
    int status = event[1] & status_mask;
    if ((event[0] & continuation) || status != (row[0] & status_mask))
        return false;
    if (status != sysex && !st_word(st_list_enabled_word)
        && ((event[channel_byte] ^ row[0]) & channel_mask))
        return false;
    if (status > controller && status != sysex)
        return true;
    if (row[1] != event[0] && !(wildcard && !row[1]))
        return false;
    return status != note_on || (event[4] >> 1) != 0;
}

/* The value shown for an event: byte 0 for program and pressure, else bits 7-1 of byte 4; pseudo
   event 1 adds bit 3 of the channel byte as bit 7 and halves the result. */
static int row_value(const unsigned char *event, const unsigned char *row)
{
    int status = event[1] & status_mask;
    if (status > controller && status < bend)
        return event[0];
    int value = event[4] >> 1;
    if (status == pseudo && row[1] == 1) {
        if (event[channel_byte] & high_value_bit)
            value += high_value;
        return value >> 1;
    }
    return value;
}

/* 0x1188CC next_event_for_list_row */
void *next_event_for_list_row(long limit, void *event, void *row)
{
    if (limit > last_position)
        limit = last_position;
    for (unsigned char *cursor = event; packed_tick(cursor) < limit; cursor += record_size) {
        if (!matches_row(cursor, row, true))
            continue;
        st_put_word(st_event_value_word, row_value(cursor, row));
        long pixel = pc_ldiv(packed_tick(cursor) - st_long(st_list_start_long), st_word(st_pixel_ticks_word));
        st_put_word(st_event_x_word, st_word(st_list_header_word) + st_word(st_list_x_word) + (short)pixel);
        return cursor;
    }
    return NULL;
}

/* 0x118A02 event_field_as_long */
long event_field_as_long(long field)
{
    const unsigned char *event = st_pointer(st_cursor_value());
    /* The field interpreter expects aligned bits. The 24-bit left shift
       in the 68000 code keeps the low byte of the first packed long. */
    switch ((short)field) {
    case 0:
        return (long)((uint32_t)event[3] << field_byte_shift);
    case 1:
        return (long)event[4] << field_value_shift;
    case 2:
        return (long)(event[channel_byte] & channel_mask) << field_channel_shift;
    case 3:
        return event[0] & reserved_note;
    default:
        return field;
    }
}

/* 0x118AFA find_list_row_for_event */
short find_list_row_for_event(short first, short limit, void *event)
{
    long tick = packed_tick(event);
    if (tick < 0 || tick >= tick_mask - 1 || first >= limit)
        return -1;
    const unsigned char *row = st_cell_pointer(st_list_table_long) + (short)(first * row_size);
    /* Only forward scanning treats a zero selector as a wildcard. */
    for (short index = first; index < limit; ++index, row += row_size) {
        if (matches_row(event, row, false))
            return index;
    }
    return -1;
}

/* 0x118A4E assign_event_to_list_row */
void assign_event_to_list_row(short row)
{
    unsigned char *event = st_pointer(st_cursor_value());
    if (find_list_row_for_event(0, row_count, event) >= 0) {
        alert_from_text(1, atari_mem + st_row_taken_byte);
        return;
    }
    if (row >= 0)
        row = (short)(row + *st_cell_pointer(st_list_definition_ptr));
    unsigned char *entry = st_cell_pointer(st_list_table_long);
    for (short index = 0; index < row_count; ++index, entry += row_size) {
        if (index == row || (row < 0 && entry[0] < pseudo)) {
            entry[0] = (unsigned char)((event[1] & status_mask) | (event[channel_byte] & channel_mask));
            entry[1] = event[0];
            hide_mouse();
            restore_mouse_shape(redraw_list_editor());
            return;
        }
    }
    alert_from_text(1, atari_mem + st_rows_full_byte);
}

/* 0x119FD8 nearest_event_in_list_row */
void *nearest_event_in_list_row(long limit, long target_tick, void *event, void *row)
{
    long best = initial_distance;
    unsigned char *nearest = NULL;
    unsigned char *match = NULL;
    while ((match = next_event_for_list_row(limit, event, row)) != NULL) {
        long distance = packed_tick(match) - target_tick;
        if (!distance)
            return match;
        if (distance < 0)
            distance = -distance;
        if (distance > best)
            break;
        best = distance;
        nearest = match;
        event = match + record_size;
    }
    /* Restore the chosen event's value and x coordinate after lookahead. */
    return nearest ? next_event_for_list_row(limit, nearest, row) : NULL;
}

/* 0x11AFC8 next_listed_event */
short next_listed_event(void)
{
    if (!st_word(st_list_active_word))
        return check_panic_key();
    void *next = next_event_for_list_row(last_position, st_pointer(st_cursor_value() + record_size),
                                         st_cell_pointer(st_list_row_ptr));
    if (!next)
        return 1;
    decode_at(st_address(next));
    return 0;
}

/* 0x11AF20 update_event_list_bounds */
void update_event_list_bounds(void)
{
    int left = st_word(st_list_x_word);
    int top = st_word(st_list_y_word);
    st_put_word(st_list_left_word, left);
    st_put_word(st_list_top_word, top);
    st_put_word(st_list_right_word, left + st_word(st_list_width_word));
    st_put_word(st_list_bottom_word, top + st_word(st_list_height_word));
}

/* 0x103674 snap_position_to_grid
   Rounds the big-endian position at address down (or with nearest, to the nearest) bar start of the
   signature in force there. Mode 1: the value counts from the first bar; mode -1: it is shifted by
   offset. Returns non-zero when the value changed. */
short snap_position_to_grid(long address, short nearest, short mode, long offset)
{
    unsigned char *field = st_pointer((uint32_t)address);
    long original = (long)be_read32(field);
    long tick = original;
    if (mode == 1)
        tick += first_bar;
    if (mode == -1)
        tick += offset;
    signature_at_position(tick > last_position ? last_position : tick);
    long origin = st_long(st_signature_origin_long);
    long length = st_long(st_bar_ticks_long);
    tick -= origin;
    if (nearest)
        tick += pc_ldiv(length, 2);
    tick = origin + pc_lmul(pc_ldiv(tick, length), length);
    if (mode == -1)
        tick -= offset;
    if (tick < 0)
        tick = 0;
    if (mode == 1)
        tick -= first_bar;
    be_write32(field, (uint32_t)tick);
    return (short)(original != tick);
}

/* 0x119A2C set_list_start_position */
void set_list_start_position(long tick)
{
    if (tick < 0)
        tick = 0;
    if (tick > tick_mask - 2)
        tick = first_bar;
    if (tick > last_start)
        tick = last_start;
    st_put_long(st_list_start_long, tick);
    snap_position_to_grid((long)st_address(atari_mem + st_list_start_long), 0, -1,
                          (long)be_read32(st_cell_pointer(st_editor_origin_ptr)));
}
