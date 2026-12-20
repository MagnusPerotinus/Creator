/* Creator uses negative grid numbers for built-in rhythms and positive
   numbers for the sixteen user grooves stored in the song header. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    first_bar = 0x1e00,      /* song position of bar 1 */
    quarter = 192,           /* note lengths in ticks */
    eighth = 96,
    sixteenth = 48,
    /* Built-in rhythms -1..-18: rows 1-13 of st_groove_data_words have three offsets, 14-17 eight; -18 swing */
    first_wide_grid = 14,
    swing_grid = 18,
    last_slot = 16,          /* user grooves 1-16 */
    first_object = 16,       /* first track object (pattern 0, track 0) */
    source_mask = 15,        /* groove source byte: track in bits 0-3, velocity mix in bits 4-7 */
    blend_mask = 0xf0,
    triplet = 64,
    narrow_width = 3,
    wide_width = 8,
    first_wide_word = (first_wide_grid - 1) * narrow_width,
    preview_center = 0x300,
    strength_shift = 5,
    tick_phase = 0x70,
    groove_field = 8,        /* track parameter; track parameter 4 is the quantize setting */
    last_track = 0x64f,      /* last track object (pattern 99, track 15) */
    /* Song header bytes per user groove slot (index + slot 1-16) */
    source_track = 0x32f,
    source_pattern = 0x33f,
    capture_ticks = 0x34f,
    timing_strength = 0x35f,
    range_bit = 0x1000,      /* in apply_track_quantize's object argument: only start..end */
    object_mask = 0xfff,
    loop_marker = 0x40,      /* status 0x40 with data 1 = 0: the reference loops from here */
    straight_grid = 10,      /* quantize settings 0-10 are plain grids (st_grid_ticks_word), above are grooves */
    max_mix = 15,
    percent = 100
};

static short grid_ticks(short index)
{
    return (short)be_read16(atari_mem + st_grid_ticks_word + index * 2);
}

static short reference_object(short slot)
{
    short track = (short)(song_header_get((short)(source_track + slot)) & source_mask);
    short pattern = (short)song_header_get((short)(source_pattern + slot));
    return object_number(track, pattern);
}

static void set_reference(short slot)
{
    st_put_word(st_grid_kind_word, 0);
    st_put_word(st_interval_word, (short)song_header_get((short)(capture_ticks + slot)));
    short object = reference_object(slot);
    /* The exported range check used two mutually exclusive comparisons.
       Never read past the directory or scan beyond an empty list. */
    bool found = object >= first_object && object <= last_track && !seek_first_event_and_test_empty(object);
    if (found) {
        st_put_long(st_reference_cursor_long, (long)st_cursor_value());
        found = starts_note() || !check_panic_key();
    }
    if (found) {
        int velocity = decoded(st_velocity_ptr) - velocity_center;
        st_put_long(st_previous_tick_long, position());
        st_put_long(st_next_tick_long, position());
        st_put_word(st_previous_velocity_word, velocity);
        st_put_word(st_next_velocity_word, velocity);
    } else {
        st_put_long(st_previous_tick_long, 0);
        st_put_long(st_next_tick_long, tick_mask - 1);
    }
    st_put_long(st_reference_cursor_long, (long)st_cursor_value());
    st_put_long(st_next_cursor_long, (long)st_cursor_value());
}

static void set_cycle(short kind)
{
    int rate = decoded(st_double_rate_ptr) ? 2 : 1;
    st_put_long(st_previous_tick_long, 0);
    st_put_long(st_next_tick_long, 0);
    st_put_word(st_grid_kind_word, kind);
    st_put_word(st_interval_word, eighth);
    st_put_word(st_cycle_step_word, 0);
    st_put_word(st_cycle_first_word, 0);
    st_put_word(st_cycle_ticks_word, rate * (kind == swing_grid ? eighth : quarter));

    unsigned char *out = atari_mem + st_cycle_offsets_word;
    if (kind == swing_grid) {
        /* Include every tick from the straight to the triplet division. */
        for (int tick = rate * sixteenth; tick <= rate * triplet; ++tick) {
            be_write16(out, (uint16_t)tick);
            out += 2;
        }
    } else {
        /* The first thirteen rows contain three words each, the next
           four contain eight. Negative entries terminate a short row. */
        int width = kind < first_wide_grid ? narrow_width : wide_width;
        int offset = kind < first_wide_grid ? (kind - 1) * narrow_width
                                           : first_wide_word + (kind - first_wide_grid) * wide_width;
        const unsigned char *row = atari_mem + st_groove_data_words + offset * 2;
        for (int index = 0; index < width; ++index) {
            be_write16(out, (uint16_t)(rate * (int16_t)be_read16(row + index * 2)));
            out += 2;
        }
    }
    be_write16(out, UINT16_MAX);
}

/* 0x10BAB0 set_up_quantize_grid */
void set_up_quantize_grid(short grid)
{
    st_put_long(st_cycle_base_long, 0);
    if (grid < 0 && grid >= -swing_grid)
        set_cycle((short)-grid);
    else
        set_reference(grid >= 1 && grid <= last_slot ? grid : 1);
}

/* 0x10BF5C advance_quantize_grid */
void advance_quantize_grid(long tick)
{
    long base = st_long(st_cycle_base_long);
    long cycle = st_word(st_cycle_ticks_word);
    short step = st_word(st_cycle_step_word);
    long next = st_long(st_next_tick_long);
    if (base + first_bar + 4 * quarter < tick) {
        base = tick - pc_lmod(tick, cycle) - first_bar;
        step = 1;
        st_put_long(st_previous_tick_long, base + st_word(st_cycle_first_word));
        next = base + st_word(st_cycle_offsets_word);
    }
    while (next < tick) {
        st_put_long(st_previous_tick_long, next);
        ++step;
        short offset = (short)be_read16(atari_mem + st_cycle_first_word + step * 2);
        if (offset < 0) {
            step = 0;
            base += cycle;
            offset = st_word(st_cycle_first_word);
        }
        next = base + offset;
    }
    st_put_word(st_cycle_step_word, step);
    st_put_long(st_cycle_base_long, base);
    st_put_long(st_next_tick_long, next);
}

static bool restart_loop(long tick)
{
    long end = position();
    long length = end - first_bar;
    if (length <= 0)
        return false;
    long base = st_long(st_cycle_base_long) + length;
    uint32_t first = (uint32_t)st_long(st_reference_cursor_long);
    st_put_long(st_next_cursor_long, (long)first);
    decode_at(first);
    if (end + base < tick) {
        long boundary = tick - pc_lmod(tick, length);
        st_put_long(st_previous_tick_long, boundary - 1);
        st_put_long(st_next_tick_long, boundary - 1);
        base = boundary - first_bar;
    }
    st_put_long(st_cycle_base_long, base);
    return true;
}

/* 0x10BFF8 advance_groove_reference */
void advance_groove_reference(long tick)
{
    uint32_t saved = st_cursor_value();
    st_set_cursor((uint32_t)st_long(st_next_cursor_long));
    while (st_long(st_next_tick_long) < tick) {
        decode_at(st_cursor_value() + record_size);
        int status = decoded(st_status_ptr) & status_mask;
        bool marker = status == loop_marker && !decoded(st_note_ptr);
        if ((position() >= tick_mask && !decoded(st_flags_ptr)) || (marker && !restart_loop(tick))) {
            st_put_long(st_next_tick_long, tick_mask);
            st_put_word(st_next_velocity_word, 0);
            break;
        }
        if (!starts_note())
            continue;
        st_put_long(st_next_cursor_long, (long)st_cursor_value());
        long next = st_long(st_cycle_base_long) + position();
        if (next != st_long(st_next_tick_long)) {
            st_put_long(st_previous_tick_long, st_long(st_next_tick_long));
            st_put_word(st_previous_velocity_word, st_word(st_next_velocity_word));
            st_put_word(st_next_velocity_word, decoded(st_velocity_ptr) - velocity_center);
            st_put_long(st_next_tick_long, next);
        }
    }
    decode_at(saved);
}

struct beat {
    long tick;
    long distance;
    short velocity;
};

static long distance_to(long first, long second)
{
    return first < second ? second - first : first - second;
}

/* Both editors choose the later point when the two distances are equal. */
static struct beat nearest_beat(long tick)
{
    if (st_long(st_next_tick_long) < tick) {
        if (st_word(st_grid_kind_word))
            advance_quantize_grid(tick);
        else
            advance_groove_reference(tick);
    }
    long previous = st_long(st_previous_tick_long);
    long next = st_long(st_next_tick_long);
    long before = distance_to(previous, tick);
    long after = distance_to(next, tick);
    if (before < after)
        return (struct beat){previous, before, st_word(st_previous_velocity_word)};
    return (struct beat){next, after, st_word(st_next_velocity_word)};
}

/* 0x129E84 quantize_notes_to_grid */
void *quantize_notes_to_grid(short mode, long limit_tick, short grid, void *event)
{
    set_up_quantize_grid(grid);
    st_put_long(st_note_count_long, 0);
    st_put_long(st_note_score_long, 0);
    if (!event)
        return NULL;

    long last = 0;
    short previous = st_word(st_smoothed_word);
    unsigned char *note = NULL;
    while ((note = next_note_on(limit_tick, event)) != NULL) {
        long tick = (long)(be_read32(note) & tick_mask);
        struct beat beat = nearest_beat(tick);
        if (beat.distance <= st_word(st_interval_word)) {
            if (mode)
                quantize_note_and_matching_off(beat.tick, note);
            if (beat.tick != last) {
                st_put_long(st_note_count_long, st_long(st_note_count_long) + 1);
                last = beat.tick;
            }
            short correction = (short)(beat.tick - tick);
            short change = (short)(correction - previous);
            smooth_quantize_offset(correction);
            st_put_long(st_note_score_long, st_long(st_note_score_long) + (short)(change * change));
            previous = correction;
        }
        event = note + record_size;
    }
    return event;
}

/* 0x12A1A2 quantize_range */
void *quantize_range(short apply, long limit, short grid, void *event, long first_tick, short capture)
{
    if (grid >= 0 && grid <= straight_grid)
        return quantize_notes_to_grid_values(apply, limit, grid_ticks(grid), event, first_tick, capture);
    if (grid > straight_grid)
        grid -= straight_grid;
    return quantize_notes_to_grid(apply, limit, grid, event);
}

static long adjust_attack(struct beat beat, short mix, short residual, bool move)
{
    if (mix) {
        short blend = (short)(mix * beat.velocity + (decoded(st_velocity_ptr) - velocity_center) * (max_mix - mix));
        set_decoded(st_velocity_ptr, velocity_center + blend / max_mix);
        st_run_cursor(st_encode_callback);
    }
    if (!move)
        return 0;
    /* As in the partial grid editor, keep the low word of the product. */
    short product = (short)((int32_t)(short)(beat.tick - position()) * residual);
    return move_event_keep_length(beat.tick - product / percent);
}

static long bounded(long value, long limit)
{
    if (value > limit)
        return limit;
    return value < -limit ? -limit : value;
}

/* 0x10BC72 apply_groove_to_track */
void apply_groove_to_track(short object, short grid, short capture, short strength,
                           short range, long start, long end, short velocity_mix)
{
    bool velocity_only = st_word(st_velocity_mode_word) != 0;
    st_put_word(st_velocity_mode_word, 0);
    if (!velocity_only)
        velocity_mix = 0;
    if (object_edit_phase(1, 1, object))
        return;

    st_put_word(st_skip_extensions_word, 1);
    st_put_word(st_skip_attack_word, 0);
    bool move = strength != 0 && !velocity_only;
    short scale = decoded(st_strength_ptr);
    st_put_word(st_operation_word, 1);
    st_put_word(st_event_mode_word, 1);
    uint32_t first = st_cursor_value();
    st_put_long(st_next_tick_long, 0);
    st_put_long(st_previous_tick_long, 0);
    st_put_word(st_next_velocity_word, 0);
    st_put_word(st_previous_velocity_word, 0);
    long limit = capture / 2;
    if (limit > sixteenth)
        limit = sixteenth;
    set_up_quantize_grid(grid);
    short swing = (short)bounded((short)(st_word(st_preview_value_word) - preview_center), 2);
    decode_at(first);
    st_put_long(st_cycle_base_long, 0);
    short residual = (short)(percent - ((short)((uint32_t)scale * 4U * (uint32_t)strength) >> strength_shift));

    long carry = 0;
    short done = starts_note() ? 0 : check_panic_key();
    for (; !done; done = next_listed_event()) {
        if (range && position() < start)
            continue;
        if (move) {
            shift_note_by_offset();
            st_run_cursor(st_encode_callback);
        }
        struct beat beat = nearest_beat(position() + carry);
        /* Track edits use an open capture window. Slot scoring includes
           the boundary. The release may be decoded after the move. */
        if (beat.distance < capture)
            carry += adjust_attack(beat, velocity_mix, residual, move);
        swing = (short)-swing;
        carry = bounded(carry / 2, limit) + swing * (position() & tick_phase);
        if (range && end <= position())
            break;
    }
    if ((short)svc_30(st_pointer(first)))
        set_decoded(st_end_notes_ptr, object);
    object_edit_phase(2, 0, object);
}

/* 0x10A9A6 set_track_quantize */
void set_track_quantize(short object, short previous, short setting)
{
    if (setting != straight_grid && track_parameter_get(groove_field, object)) {
        track_parameter_set(groove_field, object, 0);
        st_put_word(st_redraw_tracks_word, 2);
    }
    track_parameter_set(4, object, setting);
    short mode = previous == straight_grid && setting != straight_grid ? 3 : 2;
    if (setting != straight_grid)
        st_put_word(st_capture_grid_word, setting);
    if (setting <= straight_grid)
        quantize_events(object, mode, grid_ticks(setting), st_word(st_selected_mode_word));
    else
        quantize_in_slots(object, 0, (short)(setting - straight_grid - 1));
}

/* 0x10C20E apply_track_quantize */
void apply_track_quantize(short object_and_range_flag, short quantize_setting, long start_tick, long end_tick)
{
    short range = (short)(object_and_range_flag & range_bit);
    short object = object_and_range_flag;
    if (range) {
        object &= object_mask;
        if (!quantize_setting)
            return;
    } else {
        short previous = track_parameter_get(4, object);
        if (!quantize_setting) {
            set_track_quantize(object, previous, previous);
            return;
        }
        st_put_word(st_track_grid_word, quantize_setting);
        if (previous != straight_grid) {
            track_parameter_set(4, object, straight_grid);
            st_put_word(st_redraw_tracks_word, 2);
        }
    }

    short mix = 0;
    short capture = eighth;
    short strength = percent;
    if (quantize_setting > 0) {
        if (quantize_setting > last_slot)
            return;
        short source = reference_object(quantize_setting);
        if (source < first_object || source > last_track)
            return;
        mix = (short)((song_header_get((short)(source_track + quantize_setting)) & blend_mask) >> 4);
        capture = (short)song_header_get((short)(capture_ticks + quantize_setting));
        strength = (short)song_header_get((short)(timing_strength + quantize_setting));
    }
    apply_groove_to_track(object, quantize_setting, capture, strength, range, start_tick, end_tick, mix);
}
