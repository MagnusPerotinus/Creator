/* The decoded fields and the packed cursor can refer to different
   records. Some searches deliberately leave a one-event lookahead. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    channel_mask = 15,
    sysex = 0xf0,
    pseudo = 0x70,
    special_record = 0x12    /* pseudo event 18: its continuation records are not a text line */
};

/* 0x10A3F2 seek_matching_decoded_event */
/* Find the decoded event again in `object` after the list changed: the event with the same position,
   status and data, else the last one at that position, else the first one after it. */
void seek_matching_decoded_event(short object)
{
    long tick = position();
    short status = decoded(st_status_ptr);
    short pitch = decoded(st_note_ptr);
    short velocity = decoded(st_velocity_ptr);
    if (seek_first_event_and_test_empty(object))
        return;

    bool same_tick = false;
    do {
        if (position() > tick) {
            if (same_tick)
                previous_filtered_event();
            return;
        }
        if (position() == tick) {
            if (status == decoded(st_status_ptr) && pitch == decoded(st_note_ptr)
                && velocity == decoded(st_velocity_ptr))
                return;
            same_tick = true;
        }
    } while (!check_panic_key());
}

/* 0x10A56E seek_event_after */
short seek_event_after(long tick)
{
    st_run_cursor(st_decode_callback);
    if (decoded(st_flags_ptr) && check_panic_key())
        return 0;
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return 0;
    if (tick < position())
        st_set_cursor((uint32_t)st_long(st_object_events_ptr));

    /* Return the preceding address but keep the following tick decoded. */
    for (;;) {
        uint32_t previous = st_cursor_value();
        do {
            if (check_panic_key()) {
                st_set_cursor(previous);
                return 1;
            }
        } while (decoded(st_flags_ptr));
        if (position() > tick) {
            st_set_cursor(previous);
            return 1;
        }
    }
}

/* 0x10A5FA seek_channel_event */
short seek_channel_event(short channel)
{
    while (!check_panic_key()) {
        if (!decoded(st_flags_ptr) && (decoded(st_status_ptr) & channel_mask) == channel)
            return 1;
    }
    return 0;
}

/* 0x10FE5A normalize_editor_cursor */
void normalize_editor_cursor(void)
{
    if (!previous_filtered_event()) {
        check_panic_key();
        return;
    }
    st_run_cursor(st_decode_callback);
    if (position() < tick_mask || decoded(st_flags_ptr)) {
        check_panic_key();
        previous_filtered_event();
    }
}

/* 0x125290 cursor_back_one */
short cursor_back_one(void)
{
    uint32_t first = (uint32_t)st_long(st_object_events_ptr);
    if (st_cursor_value() <= first)
        return 1;
    decode_at(st_cursor_value() - record_size);
    return 0;
}

/* 0x12525C cursor_to_event_head */
short cursor_to_event_head(void)
{
    uint32_t first = (uint32_t)st_long(st_object_events_ptr);
    uint32_t cursor = st_cursor_value();
    while (*st_pointer(cursor) & continuation) {
        if (cursor < first + record_size) {
            st_set_cursor(first);
            return 1;
        }
        cursor -= record_size;
    }
    st_set_cursor(cursor);
    return 0;
}

/* 0x1251B0 is_continuation_event */
short is_continuation_event(void)
{
    /* A multi-record line is anchored two records after the head.
       SysEx and pseudo-event 18 have their own layout. */
    uint32_t first = (uint32_t)st_long(st_object_events_ptr);
    uint32_t cursor = st_cursor_value();
    if (cursor < first + 2 * record_size)
        return 0;
    const unsigned char *head = st_pointer(cursor - 2 * record_size);
    int status = head[1] & status_mask;
    if ((head[0] & continuation) || status == sysex || (status == pseudo && head[0] == special_record))
        return 0;
    return (short)((head[record_size] & continuation) != 0);
}

/* 0x125216 back_up_editor_event_cursor */
short back_up_editor_event_cursor(void)
{
    uint32_t saved = st_cursor_value();
    if (!cursor_to_event_head()) {
        uint32_t anchor = st_cursor_value() + 2 * record_size;
        if (anchor <= saved) {
            st_set_cursor(anchor);
            if (is_continuation_event()) {
                st_run_cursor(st_decode_callback);
                return 1;
            }
        }
    }
    st_set_cursor(saved);
    return 0;
}

/* 0x1251F2 advance_to_last_extension */
long advance_to_last_extension(void)
{
    /* The return word belongs to the next head. Leave the address on
       the last extension so the next forward step reaches that head. */
    uint32_t cursor = st_cursor_value();
    uint16_t head = be_read16(st_pointer(cursor));
    while ((int16_t)head < 0) {
        st_set_cursor(cursor);
        cursor += record_size;
        head = be_read16(st_pointer(cursor));
    }
    return head;
}
