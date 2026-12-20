/* GEM drawing for the Hyper Edit pane. GEM points are pairs of big-endian
   words even when the host uses native x64 pointers. */
#include "hyper_edit.h"

enum {
    bar_divider = 2,
    row_inset = 2,
    header_refresh = 6,
    line_solid = 1,          /* vsl_type SOLID */
    line_custom = 7,         /* vsl_type USERLINE */
    label_height = 8,
    mono_label_height = 14,
    divider_extension = 14
};

static void draw_field(unsigned char *field, void *data, short left, short baseline)
{
    short format = (short)be_read16(field + format_offset);
    draw_parameter_field(read_field_value(field, data), format, left, baseline, 0, 0);
}

static bool visible_column(int column)
{
    return column < title_columns && table_word(st_column_right_word, column) < st_word(st_list_header_word);
}

/* 0x118BA4 draw_list_column_lines */
void draw_list_column_lines(void)
{
    short height = (short)(st_word(st_list_height_word) - st_word(st_toolbar_height_word));
    for (int column = 1; visible_column(column); ++column)
        draw_bar(field_x(st_columns_x_word, column) - 1, st_word(st_list_bottom_word), height, height, 1, 0);
}

/* 0x118C02 draw_list_row_settings */
void draw_list_row_settings(short bottom, void *row)
{
    unsigned char *data = row;
    if (st_word(st_header_redraw_word)) {
        short font = st_word(st_font_height_word);
        draw_bar(st_word(st_list_x_word) + scroll_width, bottom - font, st_word(st_list_row_word) - 1 - font,
                          0, st_word(st_list_header_word) - scroll_width - row_inset, 0);
    }
    draw_field_text_at(row_name, field_x(st_columns_x_word, 0), (short)(bottom - row_inset), data + row_name);
    st_put_word(st_parameter_format_word, data[0] >> 4);
    for (int column = 1; visible_column(column); ++column)
        draw_field(row_field(column), row, field_x(st_columns_x_word, column), (short)(bottom - row_inset));
}

/* 0x1192E6 draw_vertical_scrollbar */
void draw_vertical_scrollbar(short left, short bottom, short width, short height,
                             short thumb_offset, short thumb_height)
{
    short inner = (short)(width - 1);
    if (thumb_height < st_word(st_font_height_word))
        thumb_height = st_word(st_font_height_word);
    if (thumb_height > height)
        thumb_height = height;
    if (thumb_offset > height - thumb_height)
        thumb_offset = (short)(height - thumb_height);
    short below = (short)(height - thumb_offset - thumb_height);
    if (below < 0)
        below = 0;
    draw_bar(left - 1, bottom, height, height, 1, 0);
    draw_bar(left + inner, bottom, height, height, 1, 0);
    draw_bar(left, bottom + 1, 1, 1, inner, 0);
    if (below > 1)
        draw_bar(left, bottom, below, 0, inner, 1);
    bottom = (short)(bottom - below);
    draw_bar(left, bottom + 1, 1, 1, inner, 0);
    draw_bar(left, bottom, thumb_height, 0, inner, 0);
    bottom = (short)(bottom - thumb_height);
    draw_bar(left, bottom, 1, 1, inner, 0);
    if (thumb_offset > 1)
        draw_bar(left, bottom - 1, thumb_offset - 1, 0, inner, 1);
    draw_bar(left, bottom - thumb_offset, 1, 1, width, 0);
}

/* 0x11928A draw_list_scrollbar */
void draw_list_scrollbar(void)
{
    int height = st_word(st_list_height_word) - st_word(st_toolbar_height_word) - 1;
    unsigned total = (uint16_t)(st_word(st_list_row_word) * hyper_rows);
    if (height <= 0 || !total)
        return;
    /* Creator uses the low word of the product before unsigned division. */
    short thumb = (short)((uint16_t)((unsigned)height * height) / total);
    short offset = (short)(definition()[0] * (height / (hyper_rows - 1)));
    st_put_word(st_thumb_height_word, thumb);
    st_put_word(st_thumb_offset_word, offset);
    draw_vertical_scrollbar(st_word(st_list_x_word), (short)(st_word(st_list_bottom_word) - 1),
                            scroll_width, (short)height, offset, thumb);
}

/* 0x119430 draw_list_settings */
void draw_list_settings(void)
{
    short baseline = title_y();
    draw_list_scrollbar();
    draw_parameter_field(st_word(st_definition_index_word), st_word(st_settings_format_word),
                         field_x(st_settings_x_word, 0), baseline, 0, 0);
    for (int index = 1; index <= title_columns; ++index)
        draw_field(setting_field(index), definition(), field_x(st_settings_x_word, index), baseline);
}

/* 0x1194B8 clear_list_area */
void clear_list_area(void *points)
{
    short handle = st_word(st_vdi_word);
    if (st_word(st_row_40_word)) {
        vsf_interior(handle, 2);
        vr_recfl(handle, points);
        vsf_interior(handle, 1);
    } else {
        vsf_color(handle, 0);
        vr_recfl(handle, points);
        vsf_color(handle, 1);
    }
}

/* 0x119510 draw_list_header_titles */
void draw_list_header_titles(void)
{
    set_font_small();
    short baseline = title_y();
    short left = st_word(st_list_x_word);
    fill_object_rectangle(left, baseline, st_word(st_list_width_word), st_word(st_toolbar_height_word));
    draw_text_fast(left, baseline, find_text(atari_mem + st_titles_key_byte));
    short font = st_word(st_font_height_word);
    for (int column = 1; column <= title_columns; ++column)
        draw_bar(field_x(st_settings_x_word, column) + 2 * char_width,
                          font + st_word(st_list_y_word), font, font, 1, 0);
    set_font_normal();
    draw_list_header_text();
}

/* 0x1195AC draw_list_header_text */
void draw_list_header_text(void)
{
    set_font_small();
    short left = st_word(st_list_x_word);
    short baseline = (short)(title_y() - 1);
    draw_text_fast(left, (short)(baseline + label_height), atari_mem + st_header_text);
    void *labels = find_text(atari_mem + st_labels_key_byte);
    short offset = st_word(st_resolution_word) == high_resolution ? mono_label_height : label_height;
    draw_text_fast(left, (short)(baseline + offset), labels);
    set_font_normal();
}

static void header_rules(short handle, unsigned char *points)
{
    short left = st_word(st_list_x_word);
    short right = st_word(st_list_right_word);
    short top = st_word(st_list_y_word);
    short baseline = (short)(top + st_word(st_font_height_word) + 1);
    set_rectangle(points, left, baseline, right, baseline);
    vr_recfl(handle, points);
    set_rectangle(points, left, top - 1, right, top);
    vr_recfl(handle, points);
    set_rectangle(points, left, row_bottom(-1), right, row_bottom(-1) + 1);
    vr_recfl(handle, points);
}

static void close_grid(short handle, unsigned char *points, short last)
{
    short right = st_word(st_list_right_word);
    short bottom = st_word(st_list_bottom_word);
    short height = (short)(last + divider_extension - st_word(st_toolbar_height_word) - st_word(st_list_y_word));
    draw_bar(grid_left() - bar_divider, last, height, height, bar_divider, 0);
    height = (short)(bottom - st_word(st_list_y_word));
    draw_bar(right, bottom, height, height, 1, 0);
    if (last + 2 <= bottom) {
        set_rectangle(points, st_word(st_list_x_word) + scroll_width, last + 2, right - 1, bottom);
        clear_list_area(points);
    }
    /* The bottom rule spans the last row or the cleared rectangle. */
    short baseline = (short)(be_read16(points + rectangle_bytes - 2) + 1);
    be_write16(points + 2, (uint16_t)baseline);
    be_write16(points + rectangle_bytes - 2, (uint16_t)baseline);
    v_pline(handle, 2, points);
}

/* 0x119804 redraw_list_editor */
short redraw_list_editor(void)
{
    hide_mouse();
    toggle_list_marker(marker_reset);
    compute_list_layout();
    compute_list_end_position();
    if (st_word(st_header_redraw_word) >= header_refresh)
        draw_list_header_titles();
    bool settings = !st_word(st_redraw_state_word);
    if (settings)
        draw_list_settings();
    draw_list_ruler();

    void *event = find_event_at_position(st_long(st_list_start_long), st_cell_pointer(st_object_events_ptr));
    short handle = st_word(st_vdi_word);
    unsigned char points[rectangle_bytes] = {0};
    vsl_type(handle, line_solid);
    if (st_word(st_header_redraw_word))
        header_rules(handle, points);
    int index = 0;
    while (index + definition()[0] < hyper_rows && row_bottom(index) < st_word(st_list_bottom_word)) {
        short bottom = row_bottom(index);
        void *row = list_row_definition((short)index);
        if (settings)
            draw_list_row_settings(bottom, row);
        draw_list_row_events(bottom, event, row);
        set_rectangle(points, st_word(st_list_x_word) + scroll_width, bottom + 1,
                      st_word(st_list_right_word), bottom + 1);
        v_pline(handle, 2, points);
        ++index;
    }
    if (settings && st_word(st_header_redraw_word))
        draw_list_column_lines();
    st_put_word(st_redraw_state_word, 0);
    close_grid(handle, points, row_bottom(index - 1));
    short previous = vsl_type(handle, line_custom);
    st_put_word(st_header_redraw_word, 0);
    return previous;
}
