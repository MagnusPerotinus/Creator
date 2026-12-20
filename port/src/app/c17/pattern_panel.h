/* Shared geometry and field definitions for the main pattern panel. */
#ifndef CREATOR_PATTERN_PANEL_H
#define CREATOR_PATTERN_PANEL_H

#include "arrange_commands.h"

enum {
    name_width = 8,
    pattern_indent = 12,
    output_indent = 65,
    parameter_indent = 120,
    field_stride = 14,
    parameter_rows = 11,
    last_paired_row = 31,
    output_field = 3,           /* object header field: the track's output */
    full_redraw = 10,
    silent_selection = 0x3db,   /* select_pattern source: update state without redrawing */
    name_descriptor = 0x331b8,  /* atari_mem offset of the field descriptor used for name entry */
    editing_text = 4,           /* st_screen_flags_word while a name is typed */
    item_size = 24,             /* bytes per GEM OBJECT */
    spec_offset = 12,           /* ob_spec */
    gem_depth = 8               /* objc_draw / objc_find depth: the whole tree */
};

static inline short track_top(short track)
{
    return (short)(st_word(st_track_y_word) + st_word(st_track_height_word) * track);
}

static inline short parameter_left(short indent)
{
    return (short)(st_word(st_parameter_x_word) + indent);
}

static inline short selected_header(short field)
{
    return object_header_get(field, st_word(st_selected_track_word), st_word(st_selected_pattern_word));
}

static inline short field_word(enum st_cell table, short index)
{
    return (short)be_read16(atari_mem + table + index * field_stride);
}

static inline void input_name(char *name, short left, short top)
{
    if (!st_word(st_screen_flags_word))
        st_put_word(st_screen_flags_word, editing_text);
    change_field_value(st_long(st_track_name_long), 0, (long)st_address(atari_mem + name_descriptor),
                       left, top, 0, 0, (long)st_address(name), 0, 0);
}

static inline unsigned char *main_tree(void)
{
    return st_cell_pointer(st_main_tree_ptr);
}

static inline unsigned char *item_spec(void *tree, short item)
{
    return st_read_pointer((unsigned char *)tree + item * item_size + spec_offset);
}

#endif
