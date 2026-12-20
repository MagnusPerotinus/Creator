/* Time conversions used by the position, duration and sync fields.
   The four output words are packed in Atari byte order. */
#include "song_panel.h"

enum {
    negative_origin_bars = 1000,
    units_per_hour = 7200000,
    units_per_minute = 120000,
    units_per_second = 2000,
    tick_factor = 625,          /* half-millisecond units per tick at 1 BPM (192 ticks a quarter) */
    stopped_time = 100000000,
    max_reference_age = 768,
    reference_scale = 50,
    subframes_per_frame = 80,
    frame_block = 256,
    block_units = frame_block * subframes_per_frame,
    seconds_in_minute = 60,
    film_rate = 24,
    pal_rate = 25,
    video_rate = 30,
    drop_frame = 2,             /* frame formats: 0 = 24, 1 = 25, 2 = 30 drop, 3 = 30 fps */
    half_word = 16,
    frame_offset = 6,
    subframe_offset = 8
};

/* 0x10624A split_ticks_into_bar_fields */
void split_ticks_into_bar_fields(long ticks, void *bars_out, void *beats_out, long divisions_out, long remainder_out)
{
    /* Translate pre-roll into the positive range before dividing. */
    bool negative = ticks < 0;
    long bar = st_long(st_bar_ticks_long);
    if (negative)
        ticks = (long)((uint32_t)ticks + (uint32_t)pc_lmul(bar, negative_origin_bars));
    short bars = (short)pc_ldiv(ticks, bar);
    long rest = (long)((uint32_t)ticks - (uint32_t)pc_lmul(bar, bars));
    st_put_long(st_within_bar_long, rest);
    be_write16(bars_out, (uint16_t)(negative ? bars - negative_origin_bars : bars));

    short beat = tick_interval(st_loop_ticks_word, st_word(st_signature_unit_word));
    short beats = (short)pc_ldiv(rest, beat);
    be_write16(beats_out, (uint16_t)beats);
    rest = (long)((uint32_t)rest - (uint32_t)(short)(beat * beats));
    long grid = st_long(st_matrix_grid_long);
    short divisions = (short)pc_ldiv(rest, grid);
    be_write16(st_pointer((uint32_t)divisions_out), (uint16_t)divisions);
    be_write16(st_pointer((uint32_t)remainder_out), (uint16_t)((uint32_t)rest - (uint32_t)pc_lmul(grid, divisions)));
}

/* 0x1063C8 scale_ticks_by_tempo */
short scale_ticks_by_tempo(long ticks, short tempo, void *hours_out, void *minutes_out,
                           long seconds_out, long fraction_out)
{
    /* One unit is half a millisecond. The multiply wraps before division. */
    long magnitude = ticks < 0 ? (long)(0u - (uint32_t)ticks) : ticks;
    short bpm = (short)(tempo / tempo_scale);
    long time = bpm ? pc_ldiv(pc_lmul(magnitude, tick_factor), bpm) : stopped_time;
    if (decoded(st_double_rate_ptr))
        time >>= 1;
    be_write16(hours_out, (uint16_t)(time / units_per_hour));
    time %= units_per_hour;
    be_write16(minutes_out, (uint16_t)(time / units_per_minute));
    time %= units_per_minute;
    be_write16(st_pointer((uint32_t)seconds_out), (uint16_t)(time / units_per_second));
    be_write16(st_pointer((uint32_t)fraction_out), (uint16_t)((time % units_per_second) >> 1));
    return (short)(ticks < 0);
}

/* 0x10649C resolve_sync_time_reference */
short resolve_sync_time_reference(long position, void *reference_out)
{
    enum { sync_object = 5, no_track = 1, no_reference = 2, too_far = 3 };
    if (!object_has_data(sync_object))
        return no_track;
    typedef long position_fn(long);
    position_fn *find = (position_fn *)(uintptr_t)st_cell_pointer(st_find_sync_callback);
    if (!find(position))
        return no_reference;

    long delta = (long)((uint32_t)position - be_read32(st_cell_pointer(st_reference_tick_ptr)));
    if (delta > max_reference_age)
        return too_far;
    short scale = decoded(st_frame_scale_ptr);
    long elapsed = 0;
    if (scale) {
        short rate = tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr));
        elapsed = pc_ldiv(pc_lmul(pc_lmul(delta, rate), reference_scale), scale);
    }
    be_write32(reference_out, (uint32_t)elapsed + be_read32(st_cell_pointer(st_reference_time_ptr)));
    return 0;
}

/* 0x128E0C decode_smpte_position */
void decode_smpte_position(long subframes, void *time_fields)
{
    unsigned char *fields = time_fields;
    uint16_t format = (uint16_t)decoded(st_frame_format_ptr);
    uint32_t units = (uint32_t)subframes;
    be_write16(fields + subframe_offset, (uint16_t)(units % subframes_per_frame));
    /* The original divides in two steps, retaining a word of whole blocks. */
    unsigned frames = (uint16_t)(units / block_units) * frame_block + (units % block_units) / subframes_per_frame;
    unsigned rate = format == 0 ? film_rate : format == 1 ? pal_rate : video_rate;
    unsigned minutes = 0, within = 0;
    if (format == drop_frame) {
        unsigned packed = position_table_entry(frames);
        minutes = (uint16_t)packed;
        within = packed >> half_word;
    } else {
        unsigned per_minute = rate * seconds_in_minute;
        minutes = (uint16_t)(frames / per_minute);
        within = frames % per_minute;
    }
    be_write16(fields, (uint16_t)(minutes / seconds_in_minute));
    be_write16(fields + 2, (uint16_t)(minutes % seconds_in_minute));
    be_write16(fields + 4, (uint16_t)(within / rate));
    be_write16(fields + frame_offset, (uint16_t)(within % rate));
}
