/* Step input consumes the recorder's six-byte records in object 1.
   Insertion can relocate that object, so retain a relative offset. */
#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

enum {
    record_object = 1,          /* object holding the record buffer */
    reset_interval = 50,        /* polls between record buffer resets while no editor is open */
    reset_buffer = 0x8000,      /* st_buffer_request_ptr value that asks the loader to reset the buffer */
    decode_attempts = 200       /* records skipped while looking for a non-neutral port */
};

/* 0x1110E0 cursor_at_end */
short cursor_at_end(void)
{
    st_run_cursor(st_decode_callback);
    return (short)(position() >= tick_mask && !decoded(st_flags_ptr));
}

/* 0x115AB4 cursor_position_checked */
long cursor_position_checked(void)
{
    uint32_t saved = st_cursor_value();
    if (packed_tick(st_pointer(saved)) >= tick_mask)
        return tick_mask;
    short filter = st_word(st_skip_extensions_word);
    st_put_word(st_skip_extensions_word, 1);
    bool stopped = check_panic_key() != 0;
    st_put_word(st_skip_extensions_word, filter);
    st_set_cursor(saved);
    return stopped ? tick_mask : position();
}

/* 0x10D528 step_input_grid_ticks */
long step_input_grid_ticks(long length)
{
    if (decoded(st_double_rate_ptr))
        ++length;
    long grid = st_long(st_matrix_grid_long);
    /* The original table at 0x10D558 stores note lengths one tick
       short. Binary durations can need a second tick on a wider grid. */
    static const unsigned binary[] = {16, 32, 64, 128, 256, 512};
    static const unsigned regular[] = {24, 48, 96, 192};
    unsigned duration = (uint16_t)length + 1U;
    for (unsigned index = 0; index < sizeof binary / sizeof *binary; ++index) {
        if (duration == binary[index]) {
            ++length;
            return grid * 2 <= length * 3 ? length : length + 1;
        }
    }
    for (unsigned index = 0; index < sizeof regular / sizeof *regular; ++index) {
        if (duration == regular[index])
            return length + 1;
    }
    if (grid <= 0)
        return length + 1;
    if (length < grid)
        return grid;
    return length - length % grid + grid;
}

/* Count held notes; only the first note of a chord moves the step cursor on by
   the previous note's grid length plus any rest steps. */
static void advance_step(void)
{
    int held = (short)(st_word(st_saved_end_word) + 1);
    st_put_word(st_saved_end_word, held);
    if (held != 1)
        return;

    long advance = 0;
    if (st_word(st_step_pending_word))
        st_put_word(st_step_pending_word, 0);
    else
        advance = step_input_grid_ticks(st_long(st_previous_length_long));
    st_put_long(st_previous_length_long, st_long(st_step_length_long));
    short rest = st_word(st_step_count_word);
    long tick = st_long(st_cursor_tick_long);
    st_put_long(st_cursor_tick_long, tick ? tick + advance + rest : (short)(first_bar + rest));
    st_put_word(st_step_count_word, 0);
}

/* Without insert mode the step note replaces the values of the event under the
   cursor; with it a new note is inserted at the step tick (or the sync reference
   position). Returns true when the track changed. */
static bool apply_step(void)
{
    short status = decoded(st_status_ptr);
    short pitch = decoded(st_note_ptr);
    short velocity = decoded(st_velocity_ptr);
    if (!st_word(st_step_insert_word)) {
        set_cursor_event_value(status, pitch, velocity);
        return false;
    }
    set_decoded(st_inserting_ptr, 1);
    long tick = st_long(st_cursor_tick_long);
    if (song_header_get(sync_mode) > 1 && (decoded(st_sync_flags_ptr) & sync_reference))
        tick = sync_position();
    bool inserted = tick && insert_step_note(tick, status, pitch, velocity);
    set_decoded(st_inserting_ptr, 0);
    return inserted;
}

static void follow_step(void)
{
    if (position() < tick_mask || decoded(st_flags_ptr)) {
        for (int count = 0; count < follow_limit; ++count) {
            long next = cursor_position_checked();
            st_put_long(st_follow_tick_long, next);
            if (next > st_long(st_cursor_tick_long))
                break;
            check_panic_key();
        }
    }
    redraw_editor();
}

static long recorder_end(void)
{
    return (long)be_read32(st_cell_pointer(st_events_end_ptr));
}

/* Apply every record written since the last poll, then redraw the editor if
   anything changed. */
static void consume_steps(void)
{
    if (recorder_end() < st_long(st_step_target_long)) {
        remember_events_end();
        return;
    }
    uint32_t saved = st_cursor_value();
    bool changed = false;
    while (recorder_end() > st_long(st_step_target_long)) {
        st_set_cursor((uint32_t)st_long(st_step_target_long));
        for (int attempt = 0; attempt < decode_attempts; ++attempt) {
            st_run_cursor(st_decode_callback);
            if (decoded(st_port_ptr) == neutral_port)
                break;
        }
        if (starts_note())
            advance_step();
        if (ends_note())
            st_put_word(st_saved_end_word, 0);
        st_set_cursor(saved);
        long offset = st_long(st_step_target_long) - svc_15(object_header, record_object);
        if (apply_step())
            changed = true;
        st_put_long(st_step_target_long, svc_15(object_header, record_object) + offset + record_size);
    }
    decode_at(saved);
    if (changed)
        follow_step();
}

/* 0x10D5C4 step_input_poll */
void step_input_poll(void)
{
    if (decoded(st_external_sync_ptr) || decoded(st_recording_ptr))
        return;
    /* Editor 1 with step input on consumes records; otherwise the buffer is
       reset immediately, or every reset_interval polls with no editor open. */
    if (st_word(st_editor_open_word) == 1) {
        if (st_word(st_step_enabled_word) || st_word(st_step_insert_word)) {
            consume_steps();
            return;
        }
    } else {
        short polls = st_word(st_step_poll_word);
        if (polls < reset_interval) {
            st_put_word(st_step_poll_word, polls + 1);
            return;
        }
        st_put_word(st_step_poll_word, 0);
    }
    set_decoded(st_buffer_request_ptr, reset_buffer);
}
