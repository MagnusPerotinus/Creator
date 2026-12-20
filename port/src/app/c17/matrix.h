/* Time runs down the matrix. Each pitch occupies one eight-pixel
   column. Stored event and screen addresses are 32-bit ST addresses. */
#ifndef CREATOR_MATRIX_H
#define CREATOR_MATRIX_H

#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

enum matrix_hit { note_hit, empty_cell, outside_matrix };

void matrix_mouse_click(short step_mode);

enum {
    octave = 12,
    middle_c = 60,
    matrix_note_slots = 70, /* 0x38FFA through 0x39085 */
    last_matrix_tick = 0xffffe,
    grid_refresh = 1,
    keyboard_refresh = 2,
    erase_line = 0,
    show_line = 1,
    shift_line = 0x80,
    replace_mode = 1,
    xor_mode = 3,
    keyboard_margin = 32,
    matrix_lookback = 768,
    mono_stride = 80,
    color_stride = 160,
    line_bytes = 8,
    previous_page = 0x6300,
    next_page = 0x6400
};

static inline short matrix_scale(void)
{
    return st_word(st_matrix_scale_word);
}

static inline long matrix_start(void)
{
    return st_long(st_matrix_start_long);
}

static inline long matrix_end(void)
{
    return st_long(st_matrix_end_long);
}

static inline long matrix_origin(void)
{
    return (long)be_read32(st_cell_pointer(st_editor_origin_ptr));
}

static inline long matrix_tick(long tick)
{
    if (tick < 0)
        return 0;
    return tick >= last_matrix_tick ? first_bar : tick;
}

static inline void refresh_grid(void)
{
    st_put_word(st_matrix_refresh_word, st_word(st_matrix_refresh_word) | grid_refresh);
}

static inline void matrix_rectangle(unsigned char *points, int left, int top, int right, int bottom)
{
    be_write16(points, (uint16_t)left);
    be_write16(points + 2, (uint16_t)top);
    be_write16(points + 4, (uint16_t)right);
    be_write16(points + line_bytes - 2, (uint16_t)bottom);
}

#endif
