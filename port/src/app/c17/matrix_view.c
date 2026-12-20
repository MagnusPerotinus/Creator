/* The matrix draws time vertically. For a partial repaint each pitch
   remembers the lower edge of its last bar. Only the gaps need a grid. */
#include "matrix.h"
#include <string.h>

/* keyboard_item is the keyboard object of the keyboard tree, drawn once per octave. zoom_field and
   pitch_field are editor tree objects showing the zoom and the first pitch. bar_label is the
   draw_parameter_field format of the bar numbers. */
enum {
    grid_pattern = 0x2a2a,
    accent_pattern = 0x3e3e,
    solid_run = 99,
    minimum_length = 3,
    note_width = 6,
    keyboard_item = 10,
    keyboard_depth = 8,
    keyboard_padding = 3,
    mono_footer = 35,
    object_size = 24,
    object_x = 16,
    object_y = 18,
    zoom_field = 0x2c,
    pitch_field = 0x28,
    zoom_format = 3,
    pitch_format = 6,
    bar_label = 0x4003,
    label_drop = 13
};

struct matrix_view {
    long tick;
    short first, columns, scale;
    short left, top, bottom, height;
    short bar_y, beat_y, beat_offset;
};

static int pitch_x(const struct matrix_view *view, int index)
{
    return view->left + index * char_width;
}

static short column_end(int index)
{
    return (short)be_read16(atari_mem + st_matrix_ends_byte + 2 * index);
}

static void set_column_end(int index, int end)
{
    be_write16(atari_mem + st_matrix_ends_byte + 2 * index, (uint16_t)end);
}

static void draw_gap(const struct matrix_view *view, int index, int columns, int from, int limit)
{
    draw_matrix_note_bar((short)(view->top + from), (short)pitch_x(view, index), view->beat_y,
                         (short)columns, (short)(view->beat_offset + limit),
                         st_word(st_grid_lines_word), st_word(st_grid_groups_word), grid_pattern, accent_pattern, 0);
}

static void draw_keyboard(const struct matrix_view *view)
{
    short height = st_word(st_resolution_word) == high_resolution ? mono_footer : keyboard_margin;
    draw_matrix_note_bar(view->bottom, view->left, view->bottom, view->columns, height,
                         solid_run, solid_run, 0, 0, 0);
    unsigned char *tree = st_read_pointer(st_cell_pointer(st_keyboard_tree_ptr));
    unsigned char *keys = tree + keyboard_item * object_size;
    be_write16(tree + object_x, 0);
    be_write16(tree + object_y, 0);
    be_write16(keys + object_y, (uint16_t)(view->bottom + keyboard_padding));
    for (int index = 0; index < view->columns; index += octave) {
        be_write16(keys + object_x, (uint16_t)pitch_x(view, index));
        objc_draw((struct OBJECT *)tree, keyboard_item, keyboard_depth, view->left, st_word(st_work_y_word),
                  (short)(view->columns * char_width), (short)(st_word(st_work_height_word) + keyboard_margin));
    }
    set_font_small();
    int column = middle_c - st_word(st_first_pitch_word);
    if (column >= 0)
        draw_text_fast((short)(pitch_x(view, column) + 1), (short)(view->bottom + keyboard_margin),
                       atari_mem + st_middle_c_byte);
    set_font_normal();
    draw_note_bar_area(1);
}

/* Works out where bars and beats fall in the view and, when a refresh was requested, redraws the zoom
   and pitch fields, the empty grid and (keyboard_refresh) the keyboard. */
static void prepare_grid(struct matrix_view *view)
{
    position_to_bar(matrix_origin() + view->tick);
    long elapsed = st_long(st_within_bar_long);
    int unit = st_word(st_signature_unit_word);
    short beat = (short)be_read16(atari_mem + st_loop_ticks_word + 2 * unit);
    view->bar_y = (short)(view->top - (short)pc_ldiv(elapsed, view->scale));
    view->beat_offset = beat > 0 ? (short)((short)pc_lmod(elapsed, beat) / view->scale) : 0;
    view->beat_y = (short)(view->top - view->beat_offset);
    long grid = st_long(st_matrix_grid_long);
    st_put_word(st_grid_lines_word, pc_ldiv(grid, view->scale) - 1);
    st_put_word(st_grid_groups_word, grid > 0 ? pc_ldiv(beat, grid) - 1 : 0);
    if (st_word(st_resolution_word) != high_resolution)
        refresh_grid();
    if (!st_word(st_matrix_refresh_word))
        return;

    void *page = st_cell_pointer(st_editor_tree_ptr);
    draw_object_parameter_field((short)(matrix_lookback / view->scale), zoom_format, zoom_field, page);
    draw_object_parameter_field(st_word(st_first_pitch_word), pitch_format, pitch_field, page);
    draw_gap(view, 0, view->columns, 0, view->height);
    if (st_word(st_matrix_refresh_word) > grid_refresh)
        draw_keyboard(view);
}

static void paint_note(const struct matrix_view *view, int index, short end, short length)
{
    short left = (short)pitch_x(view, index);
    if (st_word(st_resolution_word) == high_resolution) {
        draw_vertical_bar((short)(left + 1), (short)(end - 1), length, length, note_width, 0);
    } else {
        unsigned char points[line_bytes];
        matrix_rectangle(points, left + char_width - 1, end - 1 - length, left + 1, end - 1);
        vr_recfl(st_word(st_vdi_word), points);
    }
    if (column_end(index) < end - view->top)
        set_column_end(index, end - view->top);
}

/* Draws the decoded note as a bar from its start down for its length. A note off seen before any note
   in its column belongs to a note that began above the view and is drawn from the top. */
static void draw_decoded_note(const struct matrix_view *view)
{
    if (decoded(st_flags_ptr))
        return;
    int status = decoded(st_status_ptr) & status_mask;
    if (status == note_off)
        set_decoded(st_velocity_ptr, 0);
    else if (status != note_on)
        return;
    int index = decoded(st_note_ptr) - view->first;
    if (index < 0 || index >= view->columns)
        return;
    short offset = (short)pc_ldiv(position() - view->tick, view->scale);
    if (offset > view->height)
        offset = view->height;
    short length = offset;
    short top = view->top;
    if (decoded(st_velocity_ptr)) {
        if (!st_word(st_matrix_refresh_word) && offset > 0)
            draw_gap(view, index, 1, column_end(index), offset);
        top = (short)(top + offset);
        length = (short)pc_ldiv(cursor_note_length(), view->scale);
        if (length < minimum_length)
            length = minimum_length;
    } else if (column_end(index)) {
        return; /* A leading release alone draws a note from the top. */
    }
    short end = (short)(top + length);
    if (end > view->bottom) {
        length = (short)(view->bottom - top);
        end = view->bottom;
    }
    if (end > view->top)
        paint_note(view, index, end, length);
}

static void finish_grid(const struct matrix_view *view)
{
    if (!st_word(st_matrix_refresh_word)) {
        /* Fill runs of completely empty columns in one pass. */
        int limit = view->columns;
        for (int index = limit - 1; index >= 0; --index) {
            short end = column_end(index);
            if (!end)
                continue;
            if (index + 1 < limit)
                draw_gap(view, index + 1, limit - index - 1, 0, view->height);
            draw_gap(view, index, 1, end, view->height);
            limit = index;
        }
        if (limit > 0)
            draw_gap(view, 0, limit, 0, view->height);
    }
    memset(atari_mem + st_matrix_ends_byte, 0, (size_t)view->columns * 2);
    st_put_word(st_matrix_refresh_word, 0);
}

static void draw_bars(const struct matrix_view *view)
{
    long tick = view->tick;
    for (int pixel = view->bar_y - 1; pixel < view->bottom; ) {
        if (pixel + 1 >= view->top) {
            draw_matrix_note_bar((short)pixel, view->left, (short)pixel, view->columns,
                                 1, solid_run, solid_run, -1, -1, -1);
            if (pixel + char_width < view->bottom) {
                short label = (short)(st_word(st_signature_offset_word) + st_word(st_current_bar_word) + 1);
                draw_parameter_field(label, bar_label, (short)(view->left - 1), (short)(pixel + label_drop), 0, 0);
            }
        }
        long duration = st_long(st_bar_ticks_long);
        short pixels = (short)pc_ldiv(duration, view->scale);
        if (pixels <= 0)
            break;
        pixel += pixels;
        tick += duration;
        position_to_bar(matrix_origin() + tick);
    }
}

/* 0x12BE44 draw_note_bar_view */
short draw_note_bar_view(long events, long tick, short first, short columns, short scale, short left, short top,
                         short reserved, short bottom, short show_bars)
{
    (void)reserved; /* Unused stack word in the original full and strip redraws. */
    if (scale <= 0 || bottom <= top || columns < 1 || columns > matrix_note_slots)
        return 0;
    struct matrix_view view = {.tick = tick, .first = first, .columns = columns, .scale = scale,
                               .left = left, .top = top, .bottom = bottom, .height = (short)(bottom - top)};
    uint32_t saved = st_cursor_value();
    seek_event_position(tick < matrix_start() ? tick : matrix_start(), st_pointer((uint32_t)events));
    prepare_grid(&view);
    long limit = tick + (short)(view.height * scale);
    if (limit < matrix_end())
        limit = matrix_end();
    if (limit > last_matrix_tick)
        limit = last_matrix_tick;
    while (position() < limit) {
        draw_decoded_note(&view);
        if (next_event())
            break;
    }
    finish_grid(&view);
    if (show_bars)
        draw_bars(&view);
    st_set_cursor(saved);
    st_cursor_fn decode = st_cursor_routine(be_read32(atari_mem + st_decode_callback));
    return (short)decode();
}
