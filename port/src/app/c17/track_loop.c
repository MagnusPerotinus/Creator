/* A loop is a marker event, not just a header field. The header records
   the number of units, zero for none, or -1 for a fractional length. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    first_bar = 0x1e00,
    last_position = 0xffff0,
    loop_field = 18,            /* track header word: loop length in units, -1 fractional */
    unit_field = 30,            /* song header word: index into the loop tick table */
    loop_status = 0x40,         /* status of the loop marker event (note 0) */
    filter_count = 9,           /* editor filter words saved and restored */
    relocate_once = 0x100,
    short_scan = 100,           /* records searched for a marker when the header shows no loop */
    full_scan = 32000
};

/* 0x1261BE save_restore_filter_flags
   save == 1 stores the editor filters and sets them all to value; any other
   save restores them. */
void save_restore_filter_flags(short save, short value)
{
    unsigned char *active = atari_mem + st_editor_filters_word;
    unsigned char *saved = atari_mem + st_saved_filters_word;
    if (save == 1) {
        for (int index = 0; index < filter_count; ++index) {
            be_write16(saved + index * 2, be_read16(active + index * 2));
            be_write16(active + index * 2, (uint16_t)value);
        }
        st_put_word(st_saved_extensions_word, st_word(st_skip_extensions_word));
        st_put_word(st_saved_attribute_word, st_word(st_attribute_filter_word));
        st_put_word(st_skip_extensions_word, value);
        st_put_word(st_attribute_filter_word, 0);
    } else {
        for (int index = 0; index < filter_count; ++index)
            be_write16(active + index * 2, be_read16(saved + index * 2));
        st_put_word(st_skip_extensions_word, st_word(st_saved_extensions_word));
        st_put_word(st_attribute_filter_word, st_word(st_saved_attribute_word));
    }
}

static short loop_unit(void)
{
    short index = (short)song_header_get(unit_field);
    return (short)be_read16(atari_mem + st_loop_ticks_word + index * 2);
}

static bool is_loop(void)
{
    return decoded(st_status_ptr) == loop_status && !decoded(st_note_ptr);
}

/* 0x1098B4 recompute_track_loop_parameter */
void recompute_track_loop_parameter(short object)
{
    if (object_edit_phase(1, 1, object))
        return;

    st_put_word(st_special_filter_word, 0);
    int remaining = track_parameter_get(loop_field, object) ? full_scan : short_scan;
    short length = 0;
    /* The original tests the current record before decrementing the limit. */
    while (remaining-- >= 0) {
        if (is_loop() && !decoded(st_flags_ptr)) {
            long ticks = position() - first_bar;
            short unit = loop_unit();
            length = (short)pc_ldiv(ticks, unit);
            if (pc_lmul(length, unit) != ticks)
                length = -1;
            break;
        }
        decode_at(st_cursor_value() + record_size);
        if (position() == tick_mask && !decoded(st_flags_ptr))
            break;
    }
    track_parameter_set(loop_field, object, length);
    object_edit_phase(2, 0, object);
}

/* 0x109AC4 set_loop_length
   Move the loop marker to length units after bar 1, inserting one if needed;
   length 0 marks it deleted. Returns 0 when a marker was written. */
short set_loop_length(short length)
{
    uint32_t first = st_cursor_value();
    bool found = is_loop();
    while (!found && !check_panic_key())
        found = is_loop();
    if (!length) {
        if (found)
            svc_23();
        return 1;
    }

    long tick = first_bar + pc_lmul(length, loop_unit());
    set_position(tick);
    if (tick < 0 || tick > last_position)
        return 1;
    if (!found) {
        /* A failed insertion must not overwrite the first event. */
        if (svc_21(st_pointer(first), st_pointer(first + record_size)))
            return 1;
        st_set_cursor(first);
    }
    set_decoded(st_status_ptr, loop_status);
    set_decoded(st_note_ptr, 0);
    set_decoded(st_velocity_ptr, 0);
    set_decoded(st_port_ptr, 0);
    set_decoded(st_flags_ptr, 0);
    st_run_cursor(st_encode_callback);
    return 0;
}

/* 0x109A1C apply_loop_length_to_object */
void apply_loop_length_to_object(short object_index, short length)
{
    if (!object_has_data(object_index))
        return;
    long saved_events = st_long(st_object_events_ptr);
    uint32_t saved_cursor = st_cursor_value();
    save_restore_filter_flags(1, 1);
    st_put_word(st_special_filter_word, 0);
    if (!seek_first_event_and_test_empty(object_index)) {
        st_put_long(st_object_events_ptr, (long)st_cursor_value());
        if (!set_loop_length(length)) {
            svc_1E(st_cell_pointer(st_object_events_ptr));
        } else {
            set_decoded(st_relocate_ptr, relocate_once);
            svc_22(object_index);
        }
        st_put_word(st_refresh_pending_word, 1);
    }
    save_restore_filter_flags(0, 0);
    st_put_long(st_object_events_ptr, saved_events);
    st_set_cursor(saved_cursor);
    refresh_object_and_redraw();
}

/* 0x1099B4 reapply_track_loop_length */
void reapply_track_loop_length(short object)
{
    short length = track_parameter_get(loop_field, object);
    if (length)
        apply_loop_length_to_object(object, length);
}
