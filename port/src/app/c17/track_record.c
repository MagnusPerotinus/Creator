/* Record and overdub setup, note pairing and post-recording cleanup. */
#include "song_panel.h"

/* Objects up to signature_track (15) are special; pattern tracks start at 16.
   original_grid: quantize index of a freshly recorded track. arrange_margin: one
   quarter (192 ticks). punch_mode: st_record_state_word value. new_recording,
   overdub_mode: values written to st_external_sync_ptr, which also holds the
   record mode. */
enum {
    sync_track = 5, system_track = 6, signature_track = 15, channel_field = 3, channel_bits = 31,
    quantize_field = 4, scale_field = 8, original_grid = 10, arrange_margin = 192,
    punch_mode = 2, new_recording = 1, overdub_mode = 2
};

/* 0x106E6E duplicate_unpaired_notes
   Duplicate every note-on that has no note-off (used after cycle recording). */
void duplicate_unpaired_notes(short object)
{
    set_decoded(st_end_notes_ptr, object);
    if (object_edit_phase(1, 1, object))
        return;
    st_put_word(st_skip_attack_word, 0);
    do {
        if (starts_note()) {
            uint32_t cursor = st_cursor_value();
            if (!svc_1D()) {
                st_set_cursor(cursor);
                duplicate_cursor_event();
            }
            st_set_cursor(cursor);
        }
    } while (!check_panic_key());
    svc_1E(st_cell_pointer(st_object_events_ptr));
    object_edit_phase(2, 0, object);
}

/* 0x107824 prepare_record_track */
void prepare_record_track(short mode, short object)
{
    copy_object_header(object, 1);
    copy_object_header(object, 0);
    st_put_word(st_redraw_tracks_word, 1);
    if (!mode || !st_word(st_record_state_word)) {
        st_put_word(st_record_state_word, 0);
        set_decoded(st_record_select_ptr, 0);
        set_decoded(st_punched_in_ptr, 0);
        set_decoded(st_recording_ptr, 0);
        set_decoded(st_external_sync_ptr, 0);
        return;
    }
    if (!object_has_data(object)) {
        set_decoded(st_external_sync_ptr, new_recording);
    } else if (st_word(st_record_state_word) == punch_mode) {
        publish_current_track_object();
        set_decoded(st_svc11_2e_ptr, track_parameter_get(channel_field, object) & channel_bits);
        update_transport_display_state();
        set_decoded(st_punched_in_ptr, 0);
        set_decoded(st_recording_ptr, 1);
        set_decoded(st_external_sync_ptr, 0);
    } else {
        set_decoded(st_external_sync_ptr, overdub_mode);
    }
    update_transport_display_state();
}

/* 0x109E84 update_signature_object */
short update_signature_object(short action)
{
    if (object_edit_phase(1, 1, signature_track))
        return rebuild_signature_changes(0, action);
    short changed = rebuild_signature_changes(1, action);
    object_edit_phase(2, 0, signature_track);
    return changed;
}

/* 0x10A656 shift_object_events */
void shift_object_events(short object, long delta)
{
    uint32_t cursor = st_cursor_value();
    if (!seek_first_event_and_test_empty(object)) {
        save_restore_filter_flags(1, 0);
        st_put_word(st_skip_extensions_word, 1);
        svc_26(delta);
        save_restore_filter_flags(0, 0);
    }
    decode_at(cursor);
}

/* Shift a recorded track back by its arrangement offset, looked up near its
   first event or one bar later. */
static void align_recording(short object)
{
    long first = object_first_position(object);
    long offset = recorded_track_arrange_offset(object, first + arrange_margin);
    if (!offset) {
        signature_at_position(first);
        offset = recorded_track_arrange_offset(object, st_long(st_bar_ticks_long) + first);
    }
    if (offset)
        shift_object_events(object, (long)(0u - (uint32_t)offset));
}

/* 0x10A472 tidy_recorded_track
   Post-recording cleanup: snap, data reduction, cycle note pairing, alignment,
   quantize and loop length, each as set up by the user. */
void tidy_recorded_track(short object)
{
    if (object == system_track || object == sync_track)
        return;
    if (st_word(st_snap_bar_word))
        snap_early_events_to_bar_one(object);
    if (st_word(st_data_reduction_word))
        delete_double_events(object);
    st_put_word(st_edit_interrupt_word, 0);
    if (song_header_get(cycle_offset))
        duplicate_unpaired_notes(object);
    st_put_word(st_edit_interrupt_word, 0);
    if (object > signature_track)
        align_recording(object);
    short grid = track_parameter_get(quantize_field, object);
    if (grid != original_grid)
        set_track_quantize(object, original_grid, grid);
    st_put_word(st_edit_interrupt_word, 0);
    short scale = track_parameter_get(scale_field, object);
    if (scale)
        apply_track_quantize(object, scale, 0, 0);
    st_put_word(st_edit_interrupt_word, 0);
    reapply_track_loop_length(object);
}

/* 0x10C1C4 apply_current_track_parameter */
void apply_current_track_parameter(void)
{
    short object = current_object_number();
    track_parameter_set(scale_field, object, st_word(st_track_grid_word));
    if (!object_has_data(object))
        copy_object_header(object, 1);
    apply_track_quantize(object, st_word(st_track_grid_word), 0, 0);
    st_put_word(st_redraw_tracks_word, 1);
}
