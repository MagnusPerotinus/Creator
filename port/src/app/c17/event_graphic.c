/* Horizontal note bars in the left margin of the event list. */
#include "event_display.h"

enum {
    graphic_menu = 0x9b,      /* menu item that switches the note graphic on and off */
    hold_samples = 501,       /* mouse reads the button must stay down on the bar before a drag starts */
    resize_group = 0x7a8,     /* edit_note_length step code: absolute length, sort and redraw deferred */
    normal_scale = 8,         /* ticks per pixel */
    double_scale = 16,        /* ticks per pixel when the loader's double rate flag is set */
    mono_inset = 5,           /* bar offset below the row top in high resolution (4 otherwise) */
    grip_offset = 5
};

struct note_bar {
    short x, y, width, height;
    short origin, scale;
};

/* 0x111278 toggle_graphic_display */
void toggle_graphic_display(void)
{
    toggle_menu_check(graphic_menu, atari_mem + st_graphic_enabled_word);
    if (st_word(st_editor_open_word) == 1)
        redraw_editor();
}

/* 0x1277CC draw_graphic_parameter */
void draw_graphic_parameter(long tick, long duration, short left, short baseline)
{
    draw_event_graphic_background(left, baseline);
    draw_parameter_field(tick, graphic_format, left, baseline, duration, 0);
}

/* 0x1277FE refresh_event_graphic */
void refresh_event_graphic(void)
{
    if (!st_word(st_graphic_enabled_word))
        return;
    st_run_cursor(st_decode_callback);
    compute_note_graphic_length();
    draw_graphic_parameter(st_long(st_within_bar_long), st_long(st_graphic_length_long),
                           (short)(st_word(st_arrange_x_word) - editor_margin),
                           row_baseline(st_word(st_cursor_row_word)));
}

static struct note_bar current_bar(void)
{
    struct note_bar bar;
    bar.scale = decoded(st_double_rate_ptr) ? double_scale : normal_scale;
    st_run_cursor(st_decode_callback);
    compute_note_graphic_length();
    bar.origin = (short)(st_word(st_arrange_x_word) - editor_margin);
    short right = (short)(st_word(st_arrange_x_word) - 2);
    bar.x = (short)(bar.origin + pc_ldiv(st_long(st_within_bar_long), bar.scale));
    if (bar.x > right)
        bar.x = right;
    bar.width = (short)(pc_ldiv(st_long(st_graphic_length_long), bar.scale) + 1);
    if ((short)(bar.x + bar.width) > right)
        bar.width = (short)(right - bar.x);
    bar.y = (short)(row_baseline(st_word(st_cursor_row_word)) - st_word(st_font_height_word));
    bar.y += st_word(st_resolution_word) == high_resolution ? mono_inset : 4;
    bar.height = st_word(st_baseline_word);
    return bar;
}

/* True when only the left button stays down near the bar for hold_samples mouse reads. */
static bool held_on_bar(struct note_bar bar)
{
    for (int sample = 0; sample < hold_samples; ++sample) {
        read_mouse();
        short mouse_x = st_word(st_mouse_x_word);
        short mouse_y = st_word(st_mouse_y_word);
        if (mouse_x <= bar.x - char_width || mouse_x >= bar.x + bar.width + 2 * char_width ||
            mouse_y <= bar.y - 2 * st_word(st_font_height_word) || mouse_y >= bar.y + bar.height ||
            st_word(st_mouse_buttons_word) != 1)
            return false;
    }
    return true;
}

/* Rubber-band the note's length. Dragging down over more rows gives the following notes the same length. */
static void resize_bar(struct note_bar bar)
{
    unsigned char width[2], height[2];
    restore_mouse_shape(graf_mouse(3, NULL)); /* GEM POINT_HAND */
    graf_rubberbox(bar.x, bar.y, 2, (short)(st_word(st_font_height_word) / 2), width, height);
    hide_mouse();
    int rows = (short)be_read16(height) / st_word(st_font_height_word);
    short pixels = (short)(be_read16(width) - 2);
    long duration = (short)((pixels < 1 ? 1 : pixels) * bar.scale);
    short column = st_word(st_event_column_word);
    short drag = st_word(st_field_drag_word);
    st_put_word(st_event_column_word, duration_column);
    st_put_word(st_field_drag_word, 0);
    if (rows < 1) {
        edit_note_length(typed_value, duration);
    } else {
        /* The original repeats the deferred length edit once per row,
           including the starting row, then sorts and redraws only once. */
        uint32_t saved = st_cursor_value();
        do {
            edit_note_length(resize_group, duration);
        } while (rows-- && !check_panic_key());
        decode_at(saved);
        st_put_word(st_event_column_word, column);
        st_put_word(st_field_drag_word, drag);
        if (svc_30(st_cell_pointer(st_object_events_ptr)))
            set_decoded(st_end_notes_ptr, st_word(st_working_object_word));
        redraw_editor();
        hide_mouse();
    }
    st_put_word(st_event_column_word, column);
    st_put_word(st_field_drag_word, drag);
}

static void move_bar(struct note_bar bar)
{
    unsigned char drop_x[2], drop_y[2], tick[4];
    restore_mouse_shape(graf_mouse(4, NULL)); /* GEM FLAT_HAND */
    graf_dragbox(bar.width, bar.height, bar.x, bar.y, (short)(bar.origin - 1), bar.y,
                 (short)(bar.width + editor_margin), bar.height, drop_x, drop_y);
    hide_mouse();
    be_write32(tick, (uint32_t)position());
    snap_position_to_grid((long)st_address(tick), 0, 0, 0);
    long target = (long)be_read32(tick) + (short)(((short)be_read16(drop_x) - bar.origin) * bar.scale);
    /* The original rounds with a quarter of the grid interval. */
    long grid = st_long(st_matrix_grid_long);
    target = pc_lmul(pc_ldiv(target + pc_ldiv(grid, 4), grid), grid);
    edit_event_position(typed_value, target);
}

/* 0x12725E drag_note_bar */
void drag_note_bar(void)
{
    if (!st_word(st_graphic_enabled_word))
        return;
    struct note_bar bar = current_bar();
    if (!held_on_bar(bar))
        return;
    /* The right third of a note's bar (at least 3 pixels) resizes it; in high resolution only its lower
       part does. Anywhere else the bar moves. */
    int grip = bar.width / 3;
    if (grip < 3)
        grip = 3;
    bool lower = st_word(st_resolution_word) != high_resolution || st_word(st_mouse_y_word) > bar.y + grip_offset;
    if (st_word(st_mouse_x_word) > bar.x + bar.width - grip && lower && starts_note())
        resize_bar(bar);
    else
        move_bar(bar);
    restore_mouse_shape(graf_mouse(0, NULL));
}
