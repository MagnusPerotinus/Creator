/* Move and resize notes in the loader's decoded event buffer. */
#include "creator_c.h"
#include "services.h"
#include "event_fields.h"

enum {
    first_bar = 0x1e00,         /* song position of the first bar */
    last_edit_tick = 0xffff0,   /* end marker tick */
    take_end = 0xffffe,
    loop_status = 0x40,         /* status nibble of the loop marker event */
    fallback_duration = 96,     /* length given to a note without a matching release */
    /* Song header offsets (song_header_get). */
    header_numerator = 0x1c,
    header_unit = 0x1e,
    header_grid = 0x20,
    active_bar_mode = 10,
    /* st_operation_word values: partial (capture/residual) quantize, and the length operations
       of quantize_cursor_note_length; below 12 the length is first rounded to the grid. */
    partial_quantize = 2,
    percent = 100,
    rounded_minimum = 11,
    minimum_length = 12,
    maximum_length = 13,
    fixed_length = 14,
    add_length = 15,
    subtract_length = 16
};

/* 0x1252B2 next_event
   Decodes the next record. At the end marker (an ordinary record at tick_mask) it stays on the
   current event and returns 1. */
short next_event(void)
{
    uint32_t previous = st_cursor_value();
    decode_at(previous + record_size);
    if (position() < tick_mask || decoded(st_flags_ptr))
        return 0;
    decode_at(previous);
    return 1;
}

/* 0x108756 append_event_extensions
   Copies the continuation records that follow the current event (svc_2B each). */
void append_event_extensions(void)
{
    uint32_t saved = st_cursor_value();
    if (!(*st_pointer(saved + record_size) & continuation))
        return;

    next_event();
    while (decoded(st_flags_ptr)) {
        svc_2B();
        if (next_event())
            break;
    }
    decode_at(saved);
}

/* 0x10865C set_note_length
   Copies the event at the cursor into the new event list; a note start also gets its release
   copied, moved to start + (current length + st_note_start_long), at most st_note_end_long. */
void set_note_length(void)
{
    if (ends_note())
        return;
    if (!starts_note()) {
        /* Do not copy the empty loop marker into the new event list. */
        if ((decoded(st_status_ptr) & status_mask) != loop_status || decoded(st_note_ptr) || decoded(st_velocity_ptr)) {
            svc_2B();
            append_event_extensions();
        }
        return;
    }

    svc_2B();
    long start = position();
    uint32_t saved = st_cursor_value();
    append_event_extensions();
    long release = 0;
    if (svc_1D()) {
        release = (long)((uint32_t)position() + be_read32(atari_mem + st_note_start_long));
    } else {
        release = start + fallback_duration;
        set_decoded(st_velocity_ptr, 0);
    }
    long maximum = (long)be_read32(atari_mem + st_note_end_long);
    if ((long)((uint32_t)release - (uint32_t)start) > maximum)
        release = (long)((uint32_t)start + (uint32_t)maximum);
    /* Unlike cursor movement, this path permits 0xffff1 through 0xffffe. */
    if (release > take_end)
        release = last_edit_tick;
    if (release < 0)
        release = 0;
    set_position(release);
    svc_2B();
    st_set_cursor(saved);
}

static long grid_tick(long tick, long spacing, long rounding)
{
    long adjusted = (long)((uint32_t)tick + (uint32_t)rounding);
    return pc_lmul(pc_ldiv(adjusted, spacing), spacing);
}

/* 0x10AE4E quantize_cursor_note_length
   Applies the st_operation_word length operation with grid_ticks to the note at the cursor. */
void quantize_cursor_note_length(long grid_ticks, long rounding_offset)
{
    if (decoded(st_flags_ptr) || !starts_note())
        return;

    uint32_t saved = st_cursor_value();
    long start = position();
    if (svc_1D()) {
        long duration = position() - start;
        short operation = st_word(st_operation_word);
        if (operation < minimum_length)
            duration = grid_tick(duration, grid_ticks, rounding_offset);

        switch (operation) {
        case rounded_minimum:
        case minimum_length:
            if (duration < grid_ticks)
                duration = grid_ticks;
            break;
        case maximum_length:
            if (duration > grid_ticks)
                duration = grid_ticks;
            break;
        case fixed_length:
            duration = grid_ticks;
            break;
        case add_length:
            duration += grid_ticks;
            break;
        case subtract_length:
            duration -= grid_ticks;
            break;
        default:
            break;
        }
        set_position(start + (duration < 1 ? 1 : duration));
        set_decoded(st_port_ptr, neutral_port);
        st_run_cursor(st_encode_callback);
    }
    st_set_cursor(saved);
}

/* 0x10ADB2 quantize_cursor_position
   Moves the event to the grid. Partial quantize skips events further than st_capture_word from
   the grid and leaves st_residual_word percent of the distance. */
long quantize_cursor_position(long grid_ticks, long rounding_offset, short shift_first)
{
    if (decoded(st_flags_ptr))
        return 0;
    if (shift_first)
        shift_note_by_offset();

    long target = grid_tick(position(), grid_ticks, rounding_offset);
    if (st_word(st_operation_word) == partial_quantize) {
        short distance = (short)(target - position());
        short magnitude = distance < 0 ? (short)-distance : distance;
        if (magnitude > st_word(st_capture_word)) {
            /* The initial shift may already have removed an old offset. */
            st_run_cursor(st_encode_callback);
            return 0;
        }
        /* MULS.W followed by EXT.L at 0x10AE28 uses the low word of
           the product as a signed dividend. Division truncates toward zero. */
        short product = (short)(distance * st_word(st_residual_word));
        target -= product / percent;
    }
    return move_event_keep_length(target);
}

static void quantize_selected_grid(long spacing)
{
    be_write16(atari_mem + st_operation_word, (uint16_t)st_word(st_selected_mode_word));
    be_write16(atari_mem + st_event_mode_word, 1);
    quantize_cursor_position(spacing, spacing / 2, 1);
    st_run_cursor(st_decode_callback);
}

/* 0x10AD36 quantize_cursor_to_header_grid */
void quantize_cursor_to_header_grid(void)
{
    short index = (short)song_header_get(header_grid);
    short spacing = (short)be_read16(atari_mem + st_grid_ticks_word + index * 2);
    quantize_selected_grid(spacing);
}

/* 0x10AD8A quantize_cursor_to_single_tick */
void quantize_cursor_to_single_tick(void)
{
    quantize_selected_grid(1);
}

/* 0x129D0C unquantize_note */
void unquantize_note(void *event)
{
    decode_at(st_address(event));
    shift_note_by_offset();
    st_run_cursor(st_encode_callback);
}

/* 0x129E32 shift_all_notes */
void shift_all_notes(void *event)
{
    unsigned char *note = NULL;
    while ((note = next_note_on(take_end, event)) != NULL) {
        unquantize_note(note);
        event = note + record_size;
    }
}

/* 0x109EC2 compute_bar_length
   Splits first_bar into whole bars of the header signature and a remainder. */
void compute_bar_length(void)
{
    long beats = song_header_get(header_numerator);
    long unit = song_header_get(header_unit);
    short ticks = (short)be_read16(atari_mem + st_loop_ticks_word + unit * 2);
    long bar = pc_lmul(beats, ticks);
    long remainder = pc_lmod(first_bar, bar);
    be_write32(atari_mem + st_bar_remainder_long, (uint32_t)remainder);
    be_write16(atari_mem + st_bar_quotient_word, (uint16_t)pc_ldiv(first_bar - remainder, bar));
    if (st_word(st_bar_mode_word))
        be_write16(atari_mem + st_bar_mode_word, active_bar_mode);
}

static long grid_group(short spacing)
{
    /* At 192 ticks per quarter, these are the triplet divisions. */
    enum { triplet_64th = 8, triplet_32nd = 16, triplet_16th = 32 };
    switch (spacing) {
    case triplet_64th:
    case triplet_32nd:
    case triplet_16th:
        return (short)(spacing * 3);
    default:
        return (short)(spacing * 2);
    }
}

/* 0x12A032 quantize_notes_to_grid_values
   Quantizes note starts before limit with a running offset (st_smoothed_word). Stores the number of distinct
   targets and a smoothness score; quantizes the notes only when apply is set. */
void *quantize_notes_to_grid_values(short apply, long limit, short grid, void *event,
                                    long first_tick, short capture)
{
    be_write32(atari_mem + st_note_count_long, 0);
    be_write32(atari_mem + st_note_score_long, 0);
    if (!event)
        return NULL;

    long group = grid_group(grid);
    short radius = (short)(grid >> 1);
    short previous = st_word(st_smoothed_word);
    long last_target = 0;
    uint32_t count = 0;
    uint32_t score = 0;
    unsigned char *note = NULL;
    while ((note = next_note_on(limit, event)) != NULL) {
        if (!count)
            count = 1;
        long tick = (long)(be_read32(note) & tick_mask);
        long anchor = grid_tick(tick, group, st_word(st_smoothed_word) + grid - 1);
        long distance = anchor - tick;
        /* An isolated attack close to a group boundary can reset the
           running offset. Do not pull a neighbouring attack with it. */
        if (distance > 0 && distance < capture && !find_next_note_in_window(anchor, radius, note))
            be_write16(atari_mem + st_smoothed_word, (uint16_t)distance);
        if (distance < 0 && -distance < capture && !find_previous_note_in_window(anchor, radius, note))
            be_write16(atari_mem + st_smoothed_word, (uint16_t)distance);

        long target = grid_tick(tick, grid, st_word(st_smoothed_word) + radius - 1);
        if (target != last_target) {
            last_target = target;
            if (target != first_tick && target != limit)
                ++count;
        }
        if (apply)
            quantize_note_and_matching_off(target, note);

        /* The score measures changes between successive corrections.
           The 68000 sign-extends each squared difference from a word. */
        short correction = (short)(target - tick);
        short change = (short)(correction - previous);
        score += (uint32_t)(short)(change * change);
        smooth_quantize_offset(correction);
        previous = correction;
        event = note + record_size;
    }
    be_write32(atari_mem + st_note_count_long, count);
    be_write32(atari_mem + st_note_score_long, score);
    return event;
}
