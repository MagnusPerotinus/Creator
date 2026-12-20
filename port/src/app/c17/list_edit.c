/* List editing works directly on the packed records. A row is a
   16-byte descriptor, separate from the event it selects. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"
#include <string.h>

/* Row descriptor bytes as used here: 0 status and channel, 1 note, 2 grid index, 3 flags (bit 0 linked
   to the neighbouring rows). Statuses below pseudo (0x70) are not remapped. Default values are kept per
   status nibble 0x8-0xf; pseudo events (0x70) use the slot after them. */
enum {
    channel_byte = record_size - 1,
    high_value_bit = 8,
    port_bits = 0x100,
    preview_timeout = 1000,
    minimum_radius = 4,
    pseudo_slot = 8,
    channel_mask = 15,
    pseudo = 0x70,
    program = 0xc0,
    pressure = 0xd0,
    sysex = 0xf0,
    last_position = 0xffff0,
    row_size = 16,
    row_count = 16,
    linked = 1
};

static unsigned char *first_event(void)
{
    return st_cell_pointer(st_object_events_ptr);
}

/* 0x119E16 set_list_event_value */
void set_list_event_value(short value, void *event)
{
    unsigned char *data = event;
    if (value < 0)
        value = 0;
    if (value > maximum_velocity)
        value = maximum_velocity;

    /* The table at 0x119E40 excludes continuations from all four cases. */
    int type = be_read16(data) & packed_type_mask;
    if (type == note_on && !value)
        value = 1;
    st_put_word(st_event_value_word, value);
    if (type == program || type == pressure) {
        data[0] = (unsigned char)value;
        return;
    }
    /* Program and pressure keep the value in byte 0, everything else in bits 7-1 of byte 4. Pseudo event 1
       doubles its value and keeps the extra top bit in bit 3 of the channel byte. */
    if (type == pseudo && data[0] == 1) {
        data[channel_byte] = (unsigned char)((data[channel_byte] & ~high_value_bit) | ((value & velocity_center) >> 3));
        value *= 2;
    }
    data[4] = (unsigned char)((value << 1) | (data[4] & 1));
}

/* 0x119EAA subtract_list_value_offset */
void subtract_list_value_offset(char offset, void *address)
{
    unsigned char *value = address;
    *value = (unsigned char)(*value - offset);
    if (st_word(st_event_value_word) > maximum_velocity) {
        st_put_word(st_event_value_word, *value);
        st_put_word(st_event_x_word, st_word(st_list_x_word));
    }
}

/* 0x119EC6 mark_list_event_and_note_off_deleted */
void mark_list_event_and_note_off_deleted(void *event)
{
    unsigned char *data = event;
    bool attack = (data[1] & status_mask) == note_on && (data[4] >> 1);
    uint32_t saved = st_cursor_value();
    decode_at(st_address(event));
    /* Preserve the attack's velocity until the next compaction. */
    data[0] = reserved_note;
    data[1] &= channel_mask;
    if (attack && svc_1D() > 0)
        svc_23();
    decode_at(saved);
}

/* Fills a new record: position, note, status, and port bits 0x100 with the channel. */
static long put_grid_event(unsigned char *event, short status, short note, long tick)
{
    if (tick > last_position)
        tick = last_position;
    be_write32(event, (uint32_t)tick);
    event[0] = (unsigned char)(note & reserved_note);
    event[1] |= (unsigned char)(status & status_mask);
    be_write16(event + 4, (uint16_t)(port_bits | (status & channel_mask)));
    return tick;
}

/* 0x119F3E insert_list_grid_event */
void *insert_list_grid_event(short status, short note, long tick, void *first, long duration)
{
    unsigned char *event = find_event_at_position(tick, first);
    for (int wait = preview_timeout; wait >= 0 && decoded(st_preview_request_ptr); --wait) {
        /* Bounded wait for the loader's preview request. */
    }
    bool pair = (status & status_mask) == note_on;
    if (svc_21(event, event + (pair ? 2 : 1) * record_size))
        return NULL;
    tick = put_grid_event(event, status, note, tick);
    if (pair)
        put_grid_event(event + record_size, status, note, tick + (duration < 1 ? 1 : duration));
    return event;
}

/* 0x11A06C list_row_half_grid */
short list_row_half_grid(void *row)
{
    const signed char *descriptor = row;
    short ticks = (short)be_read16(atari_mem + st_grid_ticks_word + 2 * descriptor[2]);
    return ticks < 2 * minimum_radius ? minimum_radius : (short)(ticks / 2);
}

static unsigned char *default_value(short status)
{
    int slot = ((status & status_mask) >> 4) - pseudo_slot;
    return atari_mem + st_default_values_word + record_size * (slot < 0 ? pseudo_slot : slot);
}

/* 0x11A092 set_status_default_value */
void set_status_default_value(short status, short value)
{
    be_write16(default_value(status), (uint16_t)value);
}

/* 0x11A0CA status_default_value */
short status_default_value(short status)
{
    return (short)be_read16(default_value(status));
}

/* 0x11A0FC offset_list_row_values */
void offset_list_row_values(short offset, void *row)
{
    unsigned char *event = first_event();
    while ((event = next_event_for_list_row(last_position, event, row)) != NULL) {
        set_list_event_value((short)(st_word(st_event_value_word) + offset), event);
        event += record_size;
    }
}

/* 0x11A146 drag_list_row */
void drag_list_row(short top, void *row)
{
    short previous = st_word(st_mouse_y_word);
    do {
        if (previous != st_word(st_mouse_y_word)) {
            offset_list_row_values((short)(previous - st_word(st_mouse_y_word)), row);
            st_run_cursor(st_decode_callback);
            draw_cursor_event_value(1);
            redraw_list_row(top, row);
            st_put_word(st_list_drag_word, 1);
            previous = st_word(st_mouse_y_word);
        }
        read_mouse();
        read_shift_state();
    } while (st_word(st_event_keys_word));
}

/* 0x118FBA shift_list_row_events */
void shift_list_row_events(long delta, void *row)
{
    uint32_t saved = st_cursor_value();
    unsigned char *event = first_event();
    while ((event = next_event_for_list_row(last_position, event, row)) != NULL) {
        decode_at(st_address(event));
        move_event_with_note_off(position() + delta);
        event += record_size;
    }
    st_set_cursor(saved);
    svc_1E(first_event());
    st_run_cursor(st_decode_callback);
}

/* 0x11A6E2 clear_list_row_near_tick */
short clear_list_row_near_tick(short top, long tick, short radius, void *row)
{
    short half = list_row_half_grid(row);
    if (radius > half)
        radius = half;
    unsigned char *event = find_event_at_position(tick - radius, first_event());
    short left = (short)(st_word(st_list_header_word) + st_word(st_list_x_word));
    short start = (short)(st_word(st_list_row_word) + st_word(st_rows_top_word) + st_word(st_list_y_word));
    short removed = 0;
    while ((event = next_event_for_list_row(tick + radius, event, row)) != NULL) {
        mark_list_event_and_note_off_deleted(event);
        if (top >= start && top < st_word(st_list_bottom_word))
            draw_list_row_bar(top, 0, left, row, left, -1);
        removed = 1;
        event += record_size;
    }
    return removed;
}

/* 0x11A63C clear_linked_list_rows_at_tick
   Clears the same tick in the rows linked above and below this one, up to the first unlinked row. */
short clear_linked_list_rows_at_tick(short top, long tick, short radius, void *row)
{
    unsigned char *current = row;
    if (!(current[3] & linked))
        return 0;
    short value = st_word(st_event_value_word);
    short field_x = st_word(st_event_x_word);
    int index = (int)(st_address(row) - (uint32_t)st_long(st_list_table_long)) / row_size;
    short removed = 0;
    for (int step = -1; step <= 1; step += 2) {
        short baseline = top;
        unsigned char *other = current;
        for (int slot = index + step; slot >= 0 && slot < row_count; slot += step) {
            other += step * row_size;
            if (!(other[3] & linked))
                break;
            baseline = (short)(baseline + step * st_word(st_list_row_word));
            if (clear_list_row_near_tick(baseline, tick, radius, other))
                removed = 1;
        }
    }
    st_put_word(st_event_x_word, field_x);
    st_put_word(st_event_value_word, value);
    return removed;
}

/* 0x11B040 clear_list_row_events */
void clear_list_row_events(void *row)
{
    unsigned char *event = first_event();
    while ((event = next_event_for_list_row(last_position, event, row)) != NULL) {
        mark_list_event_and_note_off_deleted(event);
        event += record_size;
    }
}

/* 0x11B070 rewrite_list_event_status */
short rewrite_list_event_status(short status, short channel, short note, void *event, short copy)
{
    unsigned char *data = event;
    if (copy) {
        if (delete_event_block((long)st_address(data), 1))
            return 1;
        memcpy(data, data + record_size, record_size);
    }
    data[1] = (unsigned char)((data[1] & channel_mask) | status);
    if (channel >= 0)
        be_write16(data + 4, (uint16_t)((be_read16(data + 4) & ~channel_mask) | channel));
    data[0] = (unsigned char)note;
    return 0;
}

static bool remap_event(unsigned char *event, short status, short channel, short note, short copy)
{
    unsigned char *release = NULL;
    if (status == note_on && (be_read16(event) & packed_type_mask) == note_on) {
        decode_at(st_address(event));
        if (svc_1D() > 0) {
            release = st_pointer(st_cursor_value());
            if (rewrite_list_event_status((short)(release[1] & status_mask), channel, note, release, copy))
                return false;
        }
    }
    if (rewrite_list_event_status(status, channel, note, event, copy)) {
        /* If only the release fit, roll it back with its original intact. */
        if (release && copy)
            svc_20(release, release + record_size);
        return false;
    }
    set_list_event_value(st_word(st_event_value_word), event);
    return true;
}

/* 0x11B0C2 remap_list_row_events
   Gives the events of a row the status, channel and note of a new descriptor, or with copy a copy of
   them. The channel is kept when all channels are listed or for SysEx. */
void remap_list_row_events(short copy, void *old_row, void *new_row)
{
    const unsigned char *from = old_row;
    const unsigned char *target = new_row;
    if (from[0] < pseudo || target[0] < pseudo || !memcmp(from, target, 2))
        return;
    uint32_t saved = st_cursor_value();
    show_busy_mouse();
    short type = (short)(target[0] & status_mask);
    short channel = (short)(st_word(st_list_enabled_word) || type == sysex ? -1 : target[0] & channel_mask);
    unsigned char *event = first_event();
    while ((event = next_event_for_list_row(last_position, event, old_row)) != NULL) {
        if (!remap_event(event, type, channel, target[1], copy)) {
            alert_from_text(1, atari_mem + st_no_space_byte);
            break;
        }
        event += copy ? 2 * record_size : record_size;
    }
    show_arrow_mouse();
    decode_at(saved);
}

/* 0x11B1E2 remap_all_list_rows */
void remap_all_list_rows(void *old_rows, void *new_rows)
{
    if (old_rows == new_rows)
        return;
    for (int slot = 0; slot < row_count; ++slot) {
        remap_list_row_events(0, (unsigned char *)old_rows + slot * row_size,
                              (unsigned char *)new_rows + slot * row_size);
    }
}
