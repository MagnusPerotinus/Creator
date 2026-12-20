/* GEM editor controls, scan codes and offsets in the original event page. */
#ifndef CREATOR_EDITOR_INPUT_H
#define CREATOR_EDITOR_INPUT_H

#include "editor_rows.h"

enum {
    high_resolution = 2,
    char_width = 8,
    editor_margin = 128,
    column_count = 6,
    first_bar = 7680,
    default_preview = 192,
    settings_object = 7,
    object_header = 44,
    shift_keys = 3,
    control_key = 4,
    alternate_key = 8,
    both_buttons = 0x1267,
    large_step = 10,
    undo_scan = 0x6100,
    redraw_layout = 13,
    matrix_key = 12,
    editor_click = 11,
    step_option = 0x1e,
    preview_option = 0x1a,
    position_option = 0x1c,
    undo_button = 0x23,
    text_filter = 9,
    extension_filter = 10,
    list_header = 9999,
    typed_value = 0x7a7,
    follow_limit = 30,
    sync_mode = 0x325,
    key_setting = 0x328,
    sync_reference = 0x100
};

static inline short column_edge(bool extension, int column)
{
    int table = extension ? st_extension_x_word : st_length_x_word;
    return (short)be_read16(atari_mem + table + column * 2);
}

static inline long song_position(void)
{
    return (long)be_read32(st_cell_pointer(st_song_position_ptr));
}

static inline long sync_position(void)
{
    return sync_reference_to_position((long)be_read32(st_cell_pointer(st_sync_position_ptr)), 1);
}

#endif
