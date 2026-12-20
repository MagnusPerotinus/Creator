/* Row entries hold four-byte ST addresses. A zero entry is blank. */
#ifndef CREATOR_EDITOR_ROWS_H
#define CREATOR_EDITOR_ROWS_H

#include "editor_services.h"
#include "event_fields.h"

static inline uint32_t row_address(int row)
{
    return be_read32(atari_mem + st_row_entries_ptr + row * 4);
}

static inline void set_row_address(int row, uint32_t address)
{
    be_write32(atari_mem + st_row_entries_ptr + row * 4, address);
}

static inline short row_baseline(int row)
{
    return (short)(st_word(st_arrange_y_word) + st_word(st_font_height_word) * row);
}

static inline void update_layout_row(void)
{
    st_put_word(st_layout_row_word, (*st_pointer(st_cursor_value()) & continuation) != 0);
}

static inline void scroll_rows(bool upward)
{
    short height = st_word(st_font_height_word);
    void *left = st_cell_pointer(st_top_left_ptr);
    void *right = st_cell_pointer(st_top_right_ptr);
    long bottom = st_long(st_bottom_left_long);
    if (upward)
        scroll_text_rows_up(height, left, right, bottom);
    else
        scroll_text_rows_down(height, left, right, bottom);
}

#endif
