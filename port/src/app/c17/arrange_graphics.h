/* The Arrange window has a 25-pixel ruler and four 40-pixel columns.
   In 32-track mode adjacent columns share one double-width lane. */
#ifndef CREATOR_ARRANGE_GRAPHICS_H
#define CREATOR_ARRANGE_GRAPHICS_H

#include "arrange_commands.h"

enum {
    ruler_width = 25,
    column_pitch = 40,
    divider_width = 2,
    ruler_margin = 24,
    end_of_rows = 0xffff0,
    frame_hidden = -0x1267,
    all_columns = -1,
    erase_frame = 0,
    reset_frame = 1,
    move_frame = 2,
    show_frame = 3,
    follow_tick = 4
};

static inline short area_bottom(void)
{
    return (short)(st_word(st_area_y_word) + st_word(st_area_height_word));
}

static inline void clip_arrange_area(void)
{
    set_clip_rect(st_word(st_area_x_word), st_word(st_area_y_word),
                  st_word(st_area_width_word), st_word(st_area_height_word));
}

static inline bool paired_tracks(void)
{
    return decoded(st_paired_tracks_ptr) != 0;
}

static inline short lane_width(void)
{
    return (short)((paired_tracks() ? 2 : 1) * column_pitch - divider_width);
}

static inline short entry_column(const void *entry)
{
    return (short)(((const unsigned char *)entry)[record_size - 1] & column_mask);
}

static inline short scale(void)
{
    return st_word(st_arrange_scale_word);
}

static inline unsigned char *cursor_entry_address(void)
{
    return st_pointer(st_cursor_value());
}

static inline short mouse_x(void)
{
    return st_word(st_mouse_x_word);
}

static inline short mouse_y(void)
{
    return st_word(st_mouse_y_word);
}

#endif
