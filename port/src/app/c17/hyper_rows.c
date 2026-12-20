/* Horizontal time grid and velocity bars. The scanner sets the current
   event's X coordinate and value as it finds each matching record. */
#include "hyper_edit.h"

enum {
    ruler_height = 13,
    beat_height = 8,
    label_width = 14,
    bar_number_format = 0x4108,
    full_line = 2,           /* style from 2 on: grid lines are drawn filled */
    split_bar = 0x8000,      /* draw_vertical_bar style flag, used when foreground and background differ */
    minimum_spacing = 3      /* grid lines closer than this many pixels are left out */
};

/* 0x118DEC draw_vertical_grid_lines */
short draw_vertical_grid_lines(short left, short right, short bottom, short grid_x, short spacing,
                               short height, short style)
{
    if (spacing <= 0)
        return grid_x;
    int pixel = grid_x;
    if (pixel < left)
        pixel += ((left - pixel + spacing - 1) / spacing) * spacing;
    short fill = style < full_line ? 0 : height;
    for (; pixel < right; pixel += spacing)
        draw_bar(pixel, bottom, height, fill, 1, style == 0);
    return (short)pixel;
}

/* 0x118CB2 draw_list_ruler */
void draw_list_ruler(void)
{
    short scale = st_word(st_pixel_ticks_word);
    if (scale <= 0)
        return;
    short left = grid_left();
    short right = st_word(st_list_right_word);
    short bottom = (short)(st_word(st_toolbar_height_word) + st_word(st_list_y_word) - 1);
    short beat = (short)(decoded(st_click_ticks_ptr) / scale);
    short grid = (short)pc_ldiv(st_long(st_matrix_grid_long), scale);
    draw_bar(left, bottom, ruler_height, 0, st_word(st_list_width_word) - st_word(st_list_header_word), 0);
    if (beat > minimum_spacing)
        draw_vertical_grid_lines(left, right, bottom, left, beat, beat_height, full_line);
    if (grid > minimum_spacing)
        draw_vertical_grid_lines(left, right, bottom, left, grid, 4, full_line);

    short step = (short)pc_ldiv(st_long(st_bar_ticks_long), scale);
    long tick = st_long(st_list_start_long);
    for (int pixel = left; pixel < right; pixel += step > 0 ? step : 1) {
        draw_bar(pixel - 1, bottom, ruler_height, ruler_height, 2, 0);
        if (pixel > right - label_width)
            break;
        position_to_bar((long)be_read32(st_cell_pointer(st_editor_origin_ptr)) + tick);
        short bar = (short)(st_word(st_signature_offset_word) + st_word(st_current_bar_word) + 1);
        draw_parameter_field(bar, bar_number_format, (short)(pixel + 2), (short)(bottom - 1), 0, 0);
        tick += st_long(st_bar_ticks_long);
    }
}

static short grid_step(const unsigned char *row, short scale)
{
    return (short)(table_word(st_grid_ticks_word, row[row_grid]) / scale);
}

/* 0x118E56 draw_list_row_bar */
/* Draw the cell at st_event_x_word: a bar as high as st_event_value_word (paint) or an empty cell, then the
   beat and grid lines again above it. A negative spacing takes the grid from the row. */
short draw_list_row_bar(short bottom, short paint, short beat_x, void *row, short grid_x, short spacing)
{
    short pixel = st_word(st_event_x_word);
    short width = clipped_width();
    short height = st_word(st_bar_height_word);
    short cell = (short)(st_word(st_list_row_word) - 1);
    short background = st_word(st_row_40_word);
    short foreground = st_word(st_row_20_word);
    short scale = st_word(st_pixel_ticks_word);
    if (scale <= 0)
        return 0;

    short filled = 0;
    if (!paint) {
        draw_bar(pixel, bottom, cell, 0, width, background);
    } else {
        filled = (short)((short)(st_word(st_event_value_word) * height) / maximum_velocity);
        if (foreground == background) {
            draw_bar(pixel, bottom, cell, filled, width, foreground);
        } else {
            draw_bar(pixel, bottom, height, filled, width, (short)(foreground | split_bar));
            draw_bar(pixel, bottom - height, cell - height, 0, width, background);
            filled = height;
        }
    }

    /* Restore the two grid patterns above the filled part of this bar. */
    short right = (short)(pixel + width);
    short top = (short)(bottom - filled);
    short beat = (short)(decoded(st_click_ticks_ptr) / scale);
    short space = (short)(cell - 1 - filled);
    short result = (short)(beat - minimum_spacing);
    if (beat >= minimum_spacing && space > 0)
        result = draw_vertical_grid_lines(pixel, right, top, beat_x, beat, space, background);
    if (spacing < 0) {
        result = (short)(((unsigned char *)row)[row_grid] * 2);
        spacing = grid_step(row, scale);
    }
    space = (short)((height >> 1) - filled);
    if (spacing >= minimum_spacing && space > 0)
        result = draw_vertical_grid_lines(pixel, right, top, grid_x, spacing, space, background);
    return result;
}

struct row_grid_lines {
    short beat, subdivision;
    short next_beat, next_subdivision;
};

static void draw_gap(short left, short right, short bottom, struct row_grid_lines *lines)
{
    if (left >= right)
        return;
    short style = st_word(st_row_40_word);
    short height = st_word(st_list_row_word);
    draw_bar(left, bottom, height - 1, 0, right - left, style);
    short half_height = (short)(st_word(st_bar_height_word) >> 1);
    if (lines->next_subdivision < right)
        lines->next_subdivision = draw_vertical_grid_lines(left, right, bottom, lines->next_subdivision,
                                                          lines->subdivision, half_height, style);
    if (lines->next_beat < right)
        lines->next_beat = draw_vertical_grid_lines(left, right, bottom, lines->next_beat,
                                                    lines->beat, (short)(height - 2), style);
}

/* 0x119030 draw_list_row_events */
void draw_list_row_events(short bottom, void *event, void *row)
{
    short scale = st_word(st_pixel_ticks_word);
    if (scale <= 0)
        return;
    long start = st_long(st_list_start_long);
    if (!event)
        event = find_event_at_position(start, st_cell_pointer(st_object_events_ptr));
    short left = grid_left();
    struct row_grid_lines lines = {0};
    lines.beat = (short)(decoded(st_click_ticks_ptr) / scale);
    lines.subdivision = grid_step(row, scale);
    lines.next_beat = lines.beat < minimum_spacing ? grid_hidden : left;
    lines.next_subdivision = lines.subdivision < minimum_spacing ? grid_hidden : left;

    if ((long)(be_read32(event) & tick_mask) >= start) {
        unsigned char *match = NULL;
        while ((match = next_event_for_list_row(st_long(st_list_end_long), event, row)) != NULL) {
            draw_gap(left, st_word(st_event_x_word), bottom, &lines);
            draw_list_row_bar(bottom, 1, lines.next_beat, row, lines.next_subdivision, lines.subdivision);
            left = (short)(st_word(st_event_x_word) + st_word(st_bar_width_word));
            event = match + record_size;
        }
    }
    draw_gap(left, st_word(st_list_right_word), bottom, &lines);
}

/* 0x1191D4 list_row_definition */
void *list_row_definition(short index)
{
    return row_table() + (short)((index + definition()[0]) * row_bytes);
}

/* 0x1191EC redraw_list_row_events */
void redraw_list_row_events(short row_index)
{
    if (row_index >= 0)
        draw_list_row_events(row_bottom(row_index), NULL, list_row_definition(row_index));
}

/* 0x119222 redraw_list_row */
void redraw_list_row(short bottom, void *row)
{
    long start = st_long(st_list_start_long);
    short left = grid_left();
    unsigned char *event = find_event_at_position(start, st_cell_pointer(st_object_events_ptr));
    if ((long)(be_read32(event) & tick_mask) < start)
        return;
    while ((event = next_event_for_list_row(st_long(st_list_end_long), event, row)) != NULL) {
        draw_list_row_bar(bottom, 1, left, row, left, no_grid);
        event += record_size;
    }
}
