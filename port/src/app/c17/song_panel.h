/* Shared object numbers, song header offsets and numeric fields on
   the main page. The two position controls show the same song tick. */
#ifndef CREATOR_SONG_PANEL_H
#define CREATOR_SONG_PANEL_H

#include "pattern_panel.h"

enum {
    main_fields = 30,           /* descriptors in st_field_table_word: 11 track parameters, then song fields */
    first_header_field = 16,
    /* *_item: GEM object numbers in the main tree. */
    sync_item = 0x0e,
    tempo_item = 0x11,
    resolution_item = 0x15,
    beats_item = 0x18,
    unit_item = 0x19,
    time_item = 0x1c,
    meter_item = 0x1e,
    bars_item = 0x20,
    cycle_item = 0x26,
    left_item = 0x42,
    right_item = 0x43,
    arrange_item = 0x51,
    pattern_item = 0x6c,
    first_parameter_item = 0x7b,  /* first of the 11 track parameter objects */
    /* *_offset: song header offsets for song_header_get/set. */
    beats_offset = 0x1c,
    unit_offset = 0x1e,
    grid_offset = 0x20,
    bar_length_offset = 0x22,
    sync_offset = 0x325,
    pattern_offset = 0x326,
    second_cycle_offset = 0x327,
    cycle_offset = 0x328,
    mode_offset = 0x329,
    play_click_offset = 0x32a,
    position_offset = 0x384,
    tempo_offset = 0x3f0,
    /* draw_parameter_field formats: bar position, time, signature unit (looked up in st_numerators_word). */
    bars_format = 0x3e,
    time_format = 0x40,
    unit_format = 0x161,
    tempo_scale = 100           /* tempos are kept in hundredths of BPM */
};

static inline short song_field_word(enum st_cell table)
{
    return field_word(table, st_word(st_active_field_word));
}

static inline short active_item(void)
{
    return song_field_word(st_field_table_word);
}

/* The original indexed word reads use a signed 16-bit displacement. */
static inline short tick_interval(enum st_cell table, long index)
{
    short offset = (short)((uint16_t)index * 2);
    return (short)be_read16(atari_mem + table + offset);
}

#endif
