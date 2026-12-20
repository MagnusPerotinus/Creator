/* A sync reference alternates a musical tick with a continuation
   holding the SMPTE position and the tempo for the following interval. */
#include "song_panel.h"

/* sync_format, reference_kind: track parameters of track five holding the frame
   format and how the reference was made (created = 99, or 100 when built from a
   tempo track). recreate: any non-zero use_events value. label_key: ST address of
   the status text shown while rebuilding. deleted: head word that marks a point
   for compact_object_marked. missing_head, missing_time, invalid_interval: loader
   status codes reported for a damaged reference. */
enum {
    sync_track = 5, track_name = 22, sync_format = 5, reference_kind = 6, created = 99,
    recreate = 999, label_key = 0x345e1, menu_status = 32000, unknown_limit = 0x3fffffff,
    pair_bytes = 12, tempo_offset_in_pair = 10, time_mask = 0x7fffffff, deleted = 0x7f00,
    initial_tempo = 12000, slow_tempo = 10000, max_steps = 17, scale = 50,
    missing_head = 45, missing_time = 46, invalid_interval = 47,
    rounding = 20, decoded_bytes = 10, remainder_offset = 8, position_end = 0xffff0
};

static long frame_at(const unsigned char *event)
{
    return (long)(be_read32(event) & time_mask);
}

/* 0x12B2C0 sync_reference_to_position */
long sync_reference_to_position(long reference, short mode)
{
    const unsigned char *event = st_pointer((uint32_t)svc_15(object_header, sync_track));
    if (mode) {
        unsigned char words[decoded_bytes] = {0};
        reference += rounding;
        decode_smpte_position(reference, words);
        reference -= (short)be_read16(words + remainder_offset);
    }
    while (packed_tick(event) < position_end && packed_tick(event + record_size) < position_end) {
        if (reference < frame_at(event + pair_bytes + record_size)) {
            long delta = reference - frame_at(event + record_size);
            short tempo = (short)be_read16(event + tempo_offset_in_pair);
            return scale_by_frame_rate(delta, tempo) + (long)(be_read32(event) & tick_mask);
        }
        event += pair_bytes;
    }
    form_alert(1, (const char *)atari_mem + st_outside_reference_text);
    return 0;
}

/* 0x12B19A compute_sync_reference_timing
   Walk the tick/time pairs from the cursor and store in each pair the tempo
   that joins it to the next one. */
void compute_sync_reference_timing(short reference_mode)
{
    long interval = reference_mode;
    long rate = tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr));
    long previous_tick = position();
    st_put_long(st_reference_tick_long, previous_tick - first_bar);
    if (next_event())
        return;
    unsigned char *previous = st_pointer(st_cursor_value());
    long time = frame_at(previous);
    st_put_long(st_reference_format_long, time);
    if (next_event())
        return;
    for (;;) {
        if (decoded(st_flags_ptr)) {
            set_decoded(st_loader_status_ptr, missing_head);
            return;
        }
        long tick = position();
        if (next_event())
            return;
        if (!decoded(st_flags_ptr)) {
            set_decoded(st_loader_status_ptr, missing_time);
            return;
        }
        unsigned char *current = st_pointer(st_cursor_value());
        long next_time = frame_at(current);
        long elapsed = next_time - time - 1;
        if (elapsed < 1) {
            set_decoded(st_loader_status_ptr, invalid_interval);
        } else {
            interval = pc_ldiv(pc_lmul(tick - previous_tick, rate * scale), elapsed);
            be_write16(previous + 4, (uint16_t)interval);
        }
        previous_tick = tick;
        previous = current;
        time = next_time;
        if (next_event())
            break;
    }
    be_write16(previous + 4, (uint16_t)interval);
    st_put_long(st_sync_reference_tempo_long, previous_tick - first_bar);
    st_put_long(st_sync_reference_interval_long, time);
}

/* 0x12B0E4 scan_sync_reference_intervals
   Thin out the points within each grid step (half a step at slow tempos): when
   the tempo does not rise or fall steadily across them, mark them deleted. */
void scan_sync_reference_intervals(short grid)
{
    short tempo = initial_tempo;
    for (;;) {
        short step = tempo <= slow_tempo ? (short)(grid >> 1) : grid;
        long start = position();
        unsigned char *first = st_pointer(st_cursor_value());
        const unsigned char *value = first + tempo_offset_in_pair;
        int direction = 0;
        int count = 0;
        for (int index = 0; index < max_steps; ++index) {
            if (next_event() || next_event())
                return;
            count = index;
            if (position() >= start + step)
                break;
            tempo = (short)be_read16(value);
            value += pair_bytes;
            short next = (short)be_read16(value);
            direction += (next > tempo) - (next < tempo);
        }
        if (direction > -2 && direction < 2) {
            for (int index = 1; index <= count; ++index)
                be_write16(first + index * pair_bytes, deleted);
        }
    }
}

/* Write reference points from start to end, following the tempo events of the
   current track when use_track is set, otherwise at one constant tempo. */
static void write_intervals(long start, long end, long tempo, long time, short rate, bool use_track)
{
    long next = use_track ? find_tempo_event(start) : 0;
    if (next) {
        do {
            long tick = position();
            if (start < tick)
                write_tempo_events(start, tick - 1, tempo, time);
            long limit = st_long(st_tempo_event_limit_long);
            if (limit > unknown_limit) {
                long scaled = pc_lmul(tick - start, rate);
                time += divide_four_decimals(scaled, pc_lmul(tempo, 2), 0);
            } else {
                time = limit;
            }
            start = tick;
            tempo = next;
            if (next_event())
                break;
            next = find_tempo_event(0);
        } while (next);
        if (end <= start)
            return;
    }
    write_tempo_events(start, end, tempo, time);
}

/* 0x12ADC2 create_sync_reference */
void create_sync_reference(long start, long end, long tempo, long time, short use_events, short object)
{
    bool use_track = use_events && !object_edit_phase(1, 0, object);
    short rate = tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr));
    set_decoded(st_move_depth_ptr, 1);
    refresh_record_header();
    write_intervals(start, end, tempo, time, rate, use_track);
    if (!svc_0B(sync_track)) {
        char *destination = (char *)st_pointer((uint32_t)svc_15(track_name, sync_track));
        pc_strcpy(destination, (const char *)atari_mem + st_created_text);
        track_parameter_set(sync_format, sync_track, decoded(st_frame_format_ptr));
        track_parameter_set(reference_kind, sync_track, (short)(created + use_track));
        apply_sync_reference_settings();
        set_decoded(st_relocate_ptr, relocation_mask);
    }
    set_decoded(st_move_depth_ptr, 0);
    if (use_track)
        object_edit_phase(2, 0, object);
    refresh_object_and_redraw();
}

/* 0x12ACD0 recreate_sync_reference */
void recreate_sync_reference(void)
{
    long time = st_long(st_reference_format_long);
    long tempo = song_header_get(tempo_offset);
    create_sync_reference(st_long(st_reference_tick_long) + first_bar, st_long(st_sync_reference_tempo_long) + first_bar,
                          tempo, time, recreate, sync_track);
}

/* 0x12B054 rebuild_sync_reference */
void rebuild_sync_reference(short enabled, short reference_mode)
{
    if (!enabled || object_edit_phase(1, 0, sync_track))
        return;
    update_file_menu_texts(menu_status, (long)st_address(find_text(atari_mem + label_key)));
    svc_1E(st_cell_pointer(st_object_events_ptr));
    compact_object_marked(sync_track);
    compute_sync_reference_timing(reference_mode);
    cursor_to_list_start();
    scan_sync_reference_intervals(st_word(st_grid_ticks_word));
    compact_object_marked(sync_track);
    cursor_to_list_start();
    compute_sync_reference_timing(reference_mode);
    object_edit_phase(2, 0, sync_track);
    recreate_sync_reference();
    update_file_menu_texts(-1, 0);
}
