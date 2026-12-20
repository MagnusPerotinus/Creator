/* Hyper Edit uses eight definitions, each followed in a separate table
   by sixteen 16-byte row descriptors. Coordinates are in ST pixels. */
#ifndef CREATOR_HYPER_EDIT_H
#define CREATOR_HYPER_EDIT_H

#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

enum {
    hyper_rows = 16,
    /* Row descriptor bytes: 0 status (0x60 = unused row), 1 data 1 (note or controller; 0 on a note row
       matches any note), 2 grid (index into st_grid_ticks_word), 3 link flags, 5 delay (signed ticks),
       6-7 note length, 8-15 name */
    row_bytes = 16,
    row_name = 8,
    row_grid = 2,
    row_link = 3,
    row_delay = 5,
    row_length = 6,
    /* Definition bytes: 0 first row shown, 1 zoom, 2 row height, 4 style, 5 flags */
    definition_flags = 5,
    field_bytes = 14,        /* field record size (field_edit.h) */
    format_offset = 10,
    point_bytes = 4,
    rectangle_bytes = 2 * point_bytes,
    scroll_width = 12,       /* pixels of the vertical scrollbar at the left */
    title_columns = 8,
    grid_hidden = 30000,     /* x of the next grid line when lines are too close to draw */
    /* Codes from list_column_at_mouse: below 8000 a pixel column of the grid; 8000 (and above 8099) the
       scrollbar; 8001 + n row field n (0 = row name); 8099 the column divider; 9001 + n setting n */
    scrollbar_code = 8000,
    row_field_base = 8001,
    divider_code = 8099,
    setting_base = 9001,
    full_header = 293,       /* width of the row settings with all columns shown */
    no_grid = -1,            /* draw_list_row_bar spacing: take the grid from the row */
    /* toggle_list_marker actions for the cursor event's bar */
    marker_restore = 0,
    marker_reset = 1,
    marker_blink = 2,
    marker_invert = 3,
    marker_repaint = 4
};

static inline unsigned char *definition(void)
{
    return st_cell_pointer(st_list_definition_ptr);
}

static inline unsigned char *row_table(void)
{
    return st_cell_pointer(st_list_table_long);
}

static inline short grid_left(void)
{
    return (short)(st_word(st_list_x_word) + st_word(st_list_header_word));
}

static inline short row_bottom(int index)
{
    return (short)(st_word(st_list_y_word) + st_word(st_rows_top_word) + (index + 1) * st_word(st_list_row_word));
}

static inline short table_word(enum st_cell table, int index)
{
    return (short)be_read16(atari_mem + table + 2 * index);
}

static inline short field_x(enum st_cell table, int index)
{
    return (short)(st_word(st_list_x_word) + table_word(table, index));
}

static inline short title_y(void)
{
    return (short)(st_word(st_list_y_word) + st_word(st_baseline_word) + 1);
}

static inline unsigned char *setting_field(int index)
{
    return atari_mem + st_settings_format_word - format_offset + index * field_bytes;
}

static inline unsigned char *row_field(int index)
{
    return atari_mem + st_row_fields_byte + index * field_bytes;
}

static inline short clipped_width(void)
{
    short available = (short)(st_word(st_list_right_word) - st_word(st_event_x_word));
    short width = st_word(st_bar_width_word);
    return width < available ? width : available;
}

/* GEM receives signed 16-bit pixel coordinates after ST word arithmetic. */
static inline void draw_bar(int left, int bottom, int height, int filled, int width, int style)
{
    draw_vertical_bar((short)left, (short)bottom, (short)height, (short)filled, (short)width, (short)style);
}

static inline void set_rectangle(unsigned char *points, int left, int top, int right, int bottom)
{
    be_write16(points, (uint16_t)left);
    be_write16(points + 2, (uint16_t)top);
    be_write16(points + 4, (uint16_t)right);
    be_write16(points + rectangle_bytes - 2, (uint16_t)bottom);
}

#endif
