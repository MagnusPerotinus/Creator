/* Time-range operations and the event list slider share the loader's
   current event. The panic check also advances the editing cursor. */
#include "song_panel.h"

/* cut_insert_time_range operations; slider_steps: positions of the event list slider (0..1000). */
enum { keep_range = 1, close_gap = 2, insert_gap = 3, reverse_range = 4, slider_steps = 1001 };

/* Edits the event at the cursor for one operation; returns false once the range is done.
   The default case (close_gap and other operations) deletes events inside the range. */
static bool edit_event(short operation, long start, long end)
{
    long tick = position();
    switch (operation) {
    case insert_gap:
        return tick < start;
    case keep_range:
        if (tick < start || tick >= end)
            delete_note_and_off();
        else
            end_note_before(end);
        break;
    case reverse_range:
        if (tick < start || ends_note())
            break;
        if (tick > end)
            return false;
        move_event_with_note_off((long)((uint32_t)end + (uint32_t)start - (uint32_t)tick));
        break;
    default:
        if (tick >= end)
            return false;
        if (tick >= start)
            delete_note_and_off();
        else
            end_note_before(start);
        break;
    }
    return true;
}

/* 0x1093DC cut_insert_time_range
   Applies a time-range operation to an object; close_gap then moves later events back by the range
   length, insert_gap moves events from start on forward. Returns 1 when nothing was done. */
short cut_insert_time_range(short object, long start, long end, short operation)
{
    if (end < start || object_edit_phase(1, 0, object))
        return 1;
    st_put_word(st_skip_extensions_word, 1);
    bool interrupted = false;
    while (edit_event(operation, start, end)) {
        if (check_panic_key()) {
            interrupted = true;
            break;
        }
    }
    if (!interrupted && operation == close_gap)
        svc_26((long)((uint32_t)start - (uint32_t)end));
    if (!interrupted && operation == insert_gap)
        shift_events_by((long)((uint32_t)end - (uint32_t)start));
    set_decoded(st_relocate_ptr, edit_lock);
    svc_22(object);
    svc_1E(st_cell_pointer(st_object_events_ptr));
    set_decoded(st_relocate_ptr, relocation_mask);
    object_edit_phase(2, 0, object);
    return 0;
}

/* 0x10B1EE check_edit_allowed */
short check_edit_allowed(void)
{
    if (!decoded(st_external_sync_ptr) && !decoded(st_recording_ptr))
        return check_event_reserve();
    alert_from_text(1, atari_mem + st_key_gx_byte);
    return 1;
}

/* 0x11394E scroll_to_slider */
void scroll_to_slider(short slider)
{
    long count = count_events();
    if (count < 1) {
        restore_mouse_shape((short)count);
        return;
    }
    long index = pc_ldiv(pc_lmul(slider, count), slider_steps);
    st_set_cursor((uint32_t)st_long(st_object_events_ptr) + (uint32_t)index * record_size);
    normalize_editor_cursor();
    goto_event_position((long)st_cursor_value(), 0);
    set_decoded(st_step_mode_ptr, 1);
}

/* 0x114414 begin_song_move */
short begin_song_move(short mode)
{
    set_decoded(st_move_depth_ptr, 1);
    return mode;
}

/* 0x114420 renew_and_end_song_move */
void renew_and_end_song_move(short mode, short redraw)
{
    renew_song_and_wait_for_header(mode, redraw);
    set_decoded(st_move_depth_ptr, 0);
}

/* 0x11530A check_song_memory_limit */
short check_song_memory_limit(long required_end)
{
    if (required_end < (long)be_read32(st_cell_pointer(st_limit_ptr)))
        return 0;
    alert_from_text(1, atari_mem + st_key_bn_byte);
    return 1;
}

/* 0x12DB54 write_delta_time
   Writes the standard MIDI file delta time of the current event, counted from first_bar. */
void write_delta_time(void)
{
    long tick = position();
    long relative = tick < first_bar ? 0 : tick - first_bar;
    write_variable_length((long)((uint32_t)relative - (uint32_t)st_long(st_midi_output_long)));
    st_put_long(st_midi_output_long, relative);
}
