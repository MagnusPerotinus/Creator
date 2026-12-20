/* An object edit borrows the loader cursor and the event filters.
   A final refresh may need to find the old tick in a relocated track. */
#include "song_panel.h"

enum {
    begin_edit = 1, return_to_editor = 2, allow_empty = 0x100, preliminary_call = 0x200,
    service_base = 0x500, service_bias = 0xfb, result_shift = 8, reload_editor = 0x45
};

static bool has_event(void)
{
    return position() < tick_mask || decoded(st_flags_ptr);
}

static short begin_object(short phase, short filter, short object)
{
    st_put_long(st_edit_saved_offset_long, st_long(st_tick_offset_long));
    if (!object_has_data(object))
        return 1;
    st_run_cursor(st_decode_callback);
    st_put_long(st_edit_saved_tick_long, position());
    st_put_long(st_edit_saved_cursor_long, (long)st_cursor_value());
    st_put_long(st_edit_saved_events_ptr, st_long(st_object_events_ptr));
    save_restore_filter_flags(1, filter);
    decode_at((uint32_t)svc_15(object_header, object));
    if (has_event() || (phase & allow_empty)) {
        st_put_long(st_object_events_ptr, (long)st_cursor_value());
        show_busy_mouse();
        return 0;
    }
    decode_at((uint32_t)st_long(st_edit_saved_cursor_long));
    save_restore_filter_flags(0, 0);
    return 1;
}

/* Values from bar one upwards select the alternate loader service. */
static short edit_service(short phase, short filter, short object)
{
    short service = (short)(2 * filter + 1);
    long offset = (short)((object - first_bar) * 2);
    if (phase & preliminary_call) {
        uint32_t product = (uint32_t)pc_lmul(st_word(st_phase_factor_word), st_long(st_phase_multiplier_long));
        long first = clab_trap8(service, (long)(product - service_base), offset);
        st_put_word(st_phase_first_result_word, (short)first);
        phase = (short)(phase - preliminary_call);
    }
    uint32_t product = (uint32_t)pc_lmul(phase, st_long(st_phase_multiplier_long));
    long result = clab_trap8(service, (long)(product + service_bias), offset);
    st_put_word(st_phase_second_result_word, (short)result);
    return (short)(((uint32_t)result >> result_shift) & UINT8_MAX);
}

static short decode_result(void)
{
    st_cursor_fn decode = st_cursor_routine((uint32_t)st_long(st_decode_callback));
    return (short)decode();
}

static short finish_object(short phase)
{
    save_restore_filter_flags(0, 0);
    st_put_long(st_tick_offset_long, st_long(st_edit_saved_offset_long));
    publish_arrange_tick_offset();
    show_arrow_mouse();
    st_put_long(st_object_events_ptr, st_long(st_edit_saved_events_ptr));
    st_set_cursor((uint32_t)st_long(st_edit_saved_cursor_long));
    if (phase == return_to_editor && st_word(st_editor_open_word) == 1) {
        long events = svc_15(object_header, st_word(st_working_object_word));
        st_put_long(st_object_events_ptr, events);
        decode_at((uint32_t)events);
        if (has_event()) {
            short found = seek_event_position(st_long(st_edit_saved_tick_long), st_cell_pointer(st_object_events_ptr));
            if (found)
                return found;
            st_set_cursor((uint32_t)st_long(st_object_events_ptr));
            st_put_word(st_cursor_row_word, 1);
            return decode_result();
        }
    }
    short result = decode_result();
    if (st_word(st_editor_open_word) != 1)
        result = refresh_object_and_redraw();
    return restore_mouse_shape(result);
}

/* 0x10B44C object_edit_phase
   Phase 1 (low byte) saves the cursor, events pointer and filters and sets the
   cursor on the object's first event; it returns non-zero when the object is
   empty (unless allow_empty is set). Any other phase restores the saved state,
   and phase 2 (return_to_editor) puts the editor back on its old tick. */
short object_edit_phase(short phase, short filter, short object)
{
    if ((phase & UINT8_MAX) != begin_edit)
        return finish_object(phase);
    if (object >= first_bar)
        return edit_service(phase, filter, object);
    return begin_object(phase, filter, object);
}

/* 0x1113AA refresh_object_and_redraw */
short refresh_object_and_redraw(void)
{
    if (!refresh_current_object_events())
        return 0;
    if (st_word(st_editor_open_word) == 1) {
        refresh_working_object_in_editor(st_word(st_working_object_word), reload_editor);
        redraw_editor();
    } else {
        st_put_word(st_record_finish_word, 1);
        if (st_word(st_screen_flags_word) == 1)
            st_put_word(st_screen_flags_word, 3);
    }
    return 1;
}

/* 0x10B710 finish_embedded_track_extraction */
short finish_embedded_track_extraction(short object, short mode)
{
    short result = extract_embedded_track(object, mode);
    set_decoded(st_move_depth_ptr, 0);
    if (result < 0)
        object_edit_phase(return_to_editor, 0, object);
    return result;
}

/* 0x10D4FE compact_edited_track */
short compact_edited_track(void)
{
    st_run_cursor(st_decode_callback);
    if (!compact_and_count(st_word(st_working_object_word)))
        return 0;
    seek_matching_decoded_event(st_word(st_working_object_word));
    return redraw_editor();
}

/* 0x110936 encode_note_and_preview */
void encode_note_and_preview(void)
{
    short note = decoded(st_note_ptr);
    short velocity = decoded(st_velocity_ptr);
    st_run_cursor(st_decode_callback);
    set_decoded(st_note_ptr, note);
    set_decoded(st_velocity_ptr, velocity);
    st_run_cursor(st_encode_callback);
    set_decoded(st_preview_request_ptr, 1);
}

/* 0x1138F0 locate_object_end_after_marker */
void locate_object_end_after_marker(short object, void *address)
{
    uint32_t cursor = st_cursor_value();
    void *first = st_pointer((uint32_t)svc_15(object_header, object));
    seek_event_position(tick_mask, first);
    be_write32(address, st_cursor_value() + record_size);
    decode_at(cursor);
}

/* 0x115AA4 renew_object_and_end_song_move */
void renew_object_and_end_song_move(short result, short mode)
{
    renew_song_and_refresh_cursor(result, mode, 0);
    set_decoded(st_move_depth_ptr, 0);
}
