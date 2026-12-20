/* The event list, Hyper Edit and the matrix share one GEM work area. */
#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

/* Screen line lengths in bytes: 80 in monochrome, 160 in medium resolution (two planes). The settings
   object holds eight-byte Hyper Edit list definitions at definitions_offset and their 256-byte row
   tables at rows_offset. Definition bytes: 1 zoom index, 2 row height, 4 bar width (bits 0-3) and
   the row flags 0x20/0x40, 5 options (bit 2 list off, bit 3 shared with the score). */
enum {
    mono_stride = 80,
    color_stride = 160,
    mono_footer = 16,
    color_footer = 32,
    editor_chars = 62,
    force_layout = 1,
    skip_redraw = 0x100,
    default_rows = 8,
    maximum_rows = 18,
    shared_rows = 13,
    definitions_offset = 0x1e10,
    rows_offset = 0x1e50,
    definition_size = 8,
    rows_size = 256,
    mono_toolbar = 31,
    color_toolbar = 16,
    bar_width_mask = 15,
    row_flag_20 = 0x20,
    row_flag_40 = 0x40,
    share_score = 8,
    list_options = 5,
    last_position = 0xffffe
};

/* 0x125506 screen_address_of */
long screen_address_of(short left, short top)
{
    bool mono = st_word(st_resolution_word) == high_resolution;
    short offset = (short)(top * (mono ? mono_stride : color_stride));
    int column = left / (mono ? char_width : 4);
    return (long)((st_address(Logbase()) + offset + column) & ~UINT32_C(1));
}

/* 0x11068C select_editor_screen */
void select_editor_screen(short active)
{
    if (active)
        st_put_word(st_selection_word, st_word(st_key_pending_word) && st_word(st_editor_open_word) == 1);
    if (!st_word(st_selection_word))
        return;
    void *base = st_cell_pointer(active ? st_page_screen_ptr : st_saved_screen_ptr);
    st_write_pointer(atari_mem + st_screen_ptr, base);
    Setscreen(base, st_pointer(UINT32_MAX), -1);
}

/* 0x10E4D6 compute_editor_row_bounds */
void compute_editor_row_bounds(void)
{
    short rows = st_word(st_visible_rows_word);
    short height = st_word(st_font_height_word);
    short bottom = (short)(st_word(st_work_y_word) + st_word(st_work_height_word));
    st_put_word(st_half_rows_word, rows < 0 ? 0 : rows / 2);
    if (height > 0 && row_baseline(rows) > bottom) {
        rows = (short)((short)(bottom - st_word(st_arrange_y_word)) / height);
        st_put_word(st_visible_rows_word, rows);
        st_put_word(st_half_rows_word, rows / 2);
    }

    short left = st_word(st_arrange_x_word);
    short right = (short)(left + st_word(st_editor_chars_word) * char_width);
    short edge = (short)(st_word(st_work_width_word) + st_word(st_work_x_word));
    if (right > edge)
        right = edge;
    if (right > st_word(st_screen_width_word))
        right = st_word(st_screen_width_word);
    short top = (short)(st_word(st_arrange_y_word) - st_word(st_baseline_word));
    short last = row_baseline(rows);
    st_put_word(st_editor_right_word, right);
    st_put_long(st_top_left_ptr, screen_address_of(left, top));
    st_put_long(st_top_right_ptr, screen_address_of(right, top));
    st_put_word(st_editor_bottom_word, last);
    st_put_long(st_bottom_left_long, screen_address_of(left, (short)(last - st_word(st_baseline_word))));
}

/* 0x10E6B0 compute_editor_layout: place the event list, below it the Hyper Edit list (when on) and
   the matrix grid, and note their screen addresses for the fast scroll routines. */
void compute_editor_layout(void)
{
    /* The scrolling region includes the note bar to the left of the text. */
    short text_left = st_word(st_arrange_x_word);
    short left = (short)(text_left - (editor_margin - 1));
    st_put_word(st_arrange_x_word, left);
    st_put_word(st_grid_left_word, left & -char_width);
    st_put_word(st_editor_chars_word, editor_chars);
    compute_editor_row_bounds();
    st_put_word(st_arrange_x_word, text_left);

    short bottom = (short)(st_word(st_work_y_word) + st_word(st_work_height_word));
    short top = st_word(st_editor_bottom_word);
    st_put_word(st_editor_left_word, st_word(st_work_x_word));
    st_put_word(st_area_right_word, st_word(st_work_x_word) + st_word(st_work_width_word));
    st_put_word(st_area_bottom_word, bottom);
    if (st_word(st_hyper_enabled_word)) {
        short list_top = (short)(top + 4);
        int height = bottom - list_top - 2;
        if (st_word(st_score_active_word) || st_word(st_matrix_enabled_word)) {
            height = st_word(st_requested_height_word);
            if ((short)(height + list_top) >= bottom)
                height = bottom - list_top - 1;
            top = (short)(list_top + height - 2);
        }
        st_put_word(st_list_x_word, st_word(st_work_x_word));
        st_put_word(st_list_y_word, list_top);
        st_put_word(st_list_width_word, st_word(st_work_width_word));
        st_put_word(st_list_height_word, height);
        update_event_list_bounds();
    }
    st_put_word(st_editor_top_word, top);
    top += 4;
    short font = st_word(st_font_height_word);
    bottom -= st_word(st_resolution_word) == high_resolution ? mono_footer : color_footer;
    if (font > 0)
        bottom = (short)(bottom - (short)(font + bottom - top + 2) % font);
    st_put_word(st_grid_top_word, top);
    st_put_word(st_grid_bottom_word, bottom);
    short grid_left = st_word(st_grid_left_word);
    st_put_long(st_matrix_left_long, screen_address_of(grid_left, top));
    st_put_long(st_matrix_right_long, screen_address_of(st_word(st_editor_right_word), top));
    st_put_long(st_matrix_bottom_long, screen_address_of(grid_left, (short)(bottom - font)));
}

/* 0x10E5B4 set_event_list_rows: change the number of list rows (negative with force_layout: the
   default 8; at most 13 next to Hyper Edit or the score, else 18) and redraw what changed. */
void set_event_list_rows(short rows, short options)
{
    bool force = (options & force_layout) != 0;
    short previous = st_word(st_visible_rows_word);
    if (rows < 0) {
        if (!force)
            return;
        rows = default_rows;
    }
    short limit = st_word(st_score_active_word) || st_word(st_hyper_enabled_word) ? shared_rows : maximum_rows;
    if (rows > limit)
        rows = limit;
    if (!force && previous == rows)
        return;

    short top = row_baseline(rows < previous ? rows : previous);
    int height = row_baseline(rows > previous ? rows : previous) + 3 - top;
    if (force)
        height = st_word(st_work_height_word) - top + 4 * st_word(st_font_height_word);
    st_put_word(st_cursor_row_word, rows / 2);
    st_put_word(st_entry_rows_word, rows);
    st_put_word(st_visible_rows_word, rows);
    compute_editor_layout();
    notify_editors(redraw_layout);
    if (options & skip_redraw)
        return;
    if (previous < rows || !st_word(st_score_active_word) || force) {
        st_put_word(st_list_dirty_word, 1);
        redraw_event_list_area(st_word(st_work_x_word), top, st_word(st_work_width_word), (short)height);
    } else {
        redraw_editor();
    }
}

/* 0x119626 locate_list_definition_and_rows */
void locate_list_definition_and_rows(void)
{
    long settings = svc_15(object_header, settings_object);
    int index = st_word(st_definition_index_word);
    st_put_long(st_list_definition_ptr, settings + definitions_offset + (short)(index * definition_size));
    st_put_long(st_list_table_long, settings + rows_offset + (short)(index * rows_size));
}

/* 0x119686 compute_list_layout */
void compute_list_layout(void)
{
    locate_list_definition_and_rows();
    unsigned char *definition = st_cell_pointer(st_list_definition_ptr);
    short ticks = (signed char)atari_mem[st_zoom_byte + definition[1]];
    if (ticks < 1)
        ticks = 1;
    st_put_word(st_pixel_ticks_word, ticks);
    st_put_word(st_row_offset_word, 0);
    int toolbar = st_word(st_resolution_word) == high_resolution ? mono_toolbar : color_toolbar;
    st_put_word(st_toolbar_height_word, toolbar);
    st_put_word(st_rows_top_word, toolbar - 1);

    int height = ensure_positive_list_setting(definition + 2) * 4 + 1;
    short available = (short)(st_word(st_list_height_word) - toolbar);
    int rows = available / height;
    if (rows < 1) {
        rows = 1;
        /* A collapsed list can have no pixels below the toolbar. */
        height = available > 0 ? available : 1;
    }
    height += (available % height) / rows;
    st_put_word(st_list_visible_word, rows);
    st_put_word(st_list_row_word, height);
    st_put_word(st_bar_height_word, height - 2);
    int width = (definition[4] & bar_width_mask) * 2 / ticks;
    st_put_word(st_bar_width_word, width > 0 ? width : 1);
    st_put_word(st_row_20_word, !!(definition[4] & row_flag_20));
    st_put_word(st_row_40_word, !!(definition[4] & row_flag_40));
    st_put_word(st_list_enabled_word, !(definition[list_options] & 4));
    st_put_word(st_list_state_word, st_word(st_score_active_word) && (definition[list_options] & share_score));
}

/* 0x1197DE rebase_list_row_after_layout */
void *rebase_list_row_after_layout(void *row)
{
    long relative = (long)st_address(row) - st_long(st_list_definition_ptr);
    compute_list_layout();
    return st_pointer((uint32_t)(st_long(st_list_definition_ptr) + relative));
}

/* 0x1199FE compute_list_end_position */
void compute_list_end_position(void)
{
    int width = st_word(st_list_width_word) - st_word(st_list_header_word);
    long end = st_long(st_list_start_long) + (short)(width * st_word(st_pixel_ticks_word));
    st_put_long(st_list_end_long, end > last_position ? last_position : end);
}
