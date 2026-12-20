/* Time signatures and cursor filtering used by Transform and the editors. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "transform_rule.h"

enum {
    signature_track = 15,    /* object number of the signature list */
    signature_note = 55,     /* data 1 of a signature event */
    last_tick = 0xffff0,     /* a search from the list end starts here instead */
    numerator_offset = 28,   /* song header: default signature numerator */
    unit_offset = 30,        /* song header: default signature unit (index into st_loop_ticks_word) */
    special_filter = 8,      /* st_editor_filters_word entry for statuses below 0x80 */
    unit_byte = record_size - 1,
    status_shift = 4,
    extension_columns = 6,
    increment = 8,           /* modifier bit (Alternate): count the value up from row to row */
    repeat_mask = 3,         /* modifier bits (either Shift): fill all matching events, not just the next */
    output_filter_dialog = 7,
    output_filter_fields = 8,
    output_screen = 4
};

/* 0x109E10 find_signature_event_at_tick */
short find_signature_event_at_tick(long target_tick)
{
    if (!object_has_data(signature_track))
        return 0;
    unsigned char *first = st_pointer((uint32_t)svc_15(header_size, signature_track));
    if ((be_read32(first) & tick_mask) == tick_mask)
        return 0;
    if (target_tick >= tick_mask)
        target_tick = last_tick;

    /* The initial signature occupies two records. Later changes apply at
       their own tick. Skip extensions, whose high bit makes them negative. */
    unsigned char *event = first + 2 * record_size;
    while ((event[0] & continuation) || (long)(be_read32(event) & tick_mask) <= target_tick)
        event += record_size;
    while (event > first) {
        event -= record_size;
        if (event[0] == signature_note) {
            st_write_pointer(atari_mem + st_signature_ptr, event);
            return 1;
        }
    }
    return 0;
}

/* 0x10A282 signature_at_position */
void signature_at_position(long tick)
{
    int numerator = 0;
    int unit = 0;
    if (st_word(st_signature_changes_word) && find_signature_event_at_tick(tick)) {
        const unsigned char *event = st_cell_pointer(st_signature_ptr);
        st_put_long(st_signature_origin_long, (long)(be_read32(event) & tick_mask));
        st_put_word(st_signature_offset_word, be_read16(event + record_size + 4));
        numerator = event[4] >> 1;
        unit = event[unit_byte] & channel_mask;
    } else {
        st_put_word(st_signature_offset_word, -st_word(st_bar_quotient_word));
        st_put_long(st_signature_origin_long, st_long(st_bar_remainder_long));
        numerator = (short)song_header_get(numerator_offset);
        unit = (short)song_header_get(unit_offset);
    }
    st_put_word(st_signature_numerator_word, numerator);
    st_put_word(st_signature_unit_word, unit);
    int ticks = (short)be_read16(atari_mem + st_loop_ticks_word + unit * 2);
    st_put_long(st_bar_ticks_long, (short)(numerator * ticks));
}

/* 0x1061C2 position_to_bar */
void position_to_bar(long tick)
{
    signature_at_position(tick);
    long elapsed = tick - st_long(st_signature_origin_long);
    long length = st_long(st_bar_ticks_long);
    short bar = (short)pc_ldiv(elapsed, length);
    st_put_word(st_current_bar_word, bar);
    st_put_long(st_within_bar_long, elapsed - pc_lmul(length, bar));
}

/* Whether the decoded event passes the editor's channel and status filters. Note offs (also note on with
   velocity 0) use the 0x80 entry of st_editor_filters_word. */
static bool visible_event(void)
{
    int status = decoded(st_status_ptr);
    short channel = st_word(st_attribute_filter_word);
    if (channel && channel - 1 != (status & channel_mask))
        return false;
    if (decoded(st_flags_ptr))
        return !st_word(st_skip_extensions_word);
    int group = ends_note() ? note_off : (status & status_mask);
    int index = group < note_off ? special_filter : (group - note_off) >> status_shift;
    return !be_read16(atari_mem + st_editor_filters_word + index * 2);
}

/* Every forward step doubles as the editor's periodic break check. */
static bool interrupted(void)
{
    enum { poll_interval = 30000, after_key = -20000, console_device = 2 };
    short count = st_word(st_edit_interrupt_word);
    st_put_word(st_edit_interrupt_word, count + 1);
    if (count <= poll_interval)
        return false;
    if (!Bconstat(console_device)) {
        st_put_word(st_edit_interrupt_word, 0);
        return false;
    }
    st_put_word(st_edit_interrupt_word, after_key);
    if ((int32_t)be_read32(st_cell_pointer(st_limit_ptr)) <= (int32_t)st_cursor_value()) {
        decode_at(be_read32(st_cell_pointer(st_events_end_ptr)));
        form_alert(1, (const char *)atari_mem + st_panic_text);
        return true;
    }
    short choice = alert_from_text(1, atari_mem + st_abort_prompt_byte);
    st_run_cursor(st_decode_callback);
    if (choice == 2)
        return true;
    show_busy_mouse();
    return false;
}

/* 0x1252F2 check_panic_key */
short check_panic_key(void)
{
    do {
        if (interrupted())
            return 1;
        decode_at(st_cursor_value() + record_size);
        if (position() >= tick_mask && !decoded(st_flags_ptr)) {
            previous_filtered_event();
            st_run_cursor(st_decode_callback);
            return 1;
        }
    } while (!visible_event());
    return 0;
}

/* 0x125440 previous_filtered_event */
short previous_filtered_event(void)
{
    uint32_t first = (uint32_t)st_long(st_object_events_ptr);
    while (st_cursor_value() >= first + record_size) {
        decode_at(st_cursor_value() - record_size);
        if (visible_event())
            return 0;
    }
    decode_at(first);
    return 1;
}

/* 0x106FEA scan_matching_event_column */
/* Copy the value in the cursor's extension column into the same extension line of the following events
   with the same status group and data 1. The pass starts at the cursor's own event, so without Shift
   (two writes) only the next match changes. */
void scan_matching_event_column(short modifiers)
{
    short column = st_word(st_event_column_word);
    if (column < 0 || column >= extension_columns)
        return;

    short saved = st_word(st_skip_extensions_word);
    st_put_word(st_skip_extensions_word, 0);
    st_put_word(st_filter_seven_word, 0);
    uint32_t cursor = st_cursor_value();
    unsigned char *field = st_cell_pointer(st_status_ptr) + column * 2;
    uint16_t value = be_read16(field);
    int distance = 0;
    do {
        if (previous_filtered_event()) {
            decode_at(cursor);
            return;
        }
        ++distance;
    } while (decoded(st_flags_ptr));

    int group = decoded(st_status_ptr) & status_mask;
    short pitch = decoded(st_note_ptr);
    int offset = 0;
    int remaining = 2;
    while (remaining && !check_panic_key()) {
        if (decoded(st_flags_ptr)) {
            if (offset >= 0 && ++offset == distance) {
                offset = -1;
                be_write16(field, value);
                st_run_cursor(st_encode_callback);
                if (modifiers & increment)
                    ++value;
                if (!(modifiers & repeat_mask))
                    --remaining;
            }
        } else if ((decoded(st_status_ptr) & status_mask) == group) {
            offset = decoded(st_note_ptr) == pitch ? 0 : -1;
        }
    }
    if (modifiers & repeat_mask)
        st_set_cursor(cursor);
    st_put_word(st_skip_extensions_word, saved);
}

/* 0x100444 edit_output_filter */
long edit_output_filter(void)
{
    short object = current_object_number();
    if (!st_word(st_screen_flags_word))
        st_put_word(st_screen_flags_word, output_screen);
    unsigned char *header = st_pointer((uint32_t)svc_15(0, object));
    run_dialog_default(output_filter_dialog, 0, 0, atari_mem + st_output_fields_words, header, output_filter_fields);
    unsigned char *flags = st_pointer((uint32_t)svc_15(1, object));
    /* Header byte 1: bit 0 follows bit 1 as the dialog left it; bit 1 is returned. */
    *flags = (unsigned char)((*flags & ~1) | ((*flags & 2) >> 1));
    return *flags & 2;
}
