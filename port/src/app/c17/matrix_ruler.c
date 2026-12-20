/* Horizontal time ruler at the left of the event list. The matrix and
   this strip use the same subdivision and the loader's beat length. */
#include "matrix.h"

enum {
    ruler_offset = 7,
    label_spacing = 16,
    label_inset = 4,
    label_baseline = 3,
    solid_line = 1,
    user_line = 7
};

static void draw_ticks(short left, unsigned char *points, int start, int step)
{
    for (int pixel = start; pixel <= editor_margin; pixel += step) {
        be_write16(points, (uint16_t)(left + pixel));
        be_write16(points + 4, (uint16_t)(left + pixel));
        v_pline(st_word(st_vdi_word), 2, points);
    }
}

/* 0x127742 draw_beat_lines */
void draw_beat_lines(short left, void *points)
{
    short subdivision = ruler_tick_spacing((short)st_long(st_matrix_grid_long));
    draw_ticks(left, points, subdivision, subdivision);
    vsl_type(st_word(st_vdi_word), solid_line);
    draw_ticks(left, points, 0, ruler_tick_spacing(decoded(st_click_ticks_ptr)));
    vsl_type(st_word(st_vdi_word), user_line);
}

static void clear_ruler(short left, short top, short bottom)
{
    short handle = st_word(st_vdi_word);
    unsigned char points[line_bytes];
    matrix_rectangle(points, left, top, left + editor_margin, bottom);
    vsf_color(handle, 0);
    vr_recfl(handle, points);
    vsf_color(handle, 1);
    if (st_word(st_graphic_enabled_word))
        draw_beat_lines(left, points);
}

/* 0x12757C draw_event_graphic_background */
void draw_event_graphic_background(short left, short baseline)
{
    if (!st_word(st_graphic_enabled_word))
        return;
    short top = (short)(baseline - st_word(st_baseline_word));
    if (st_word(st_resolution_word) == high_resolution)
        tile_saved_graphic_background(left, top);
    else
        clear_ruler(left, (short)(top - 1), (short)(baseline + label_baseline));
}

/* 0x127604 draw_matrix_ruler */
void draw_matrix_ruler(void)
{
    int spacing = ruler_tick_spacing(decoded(st_click_ticks_ptr));
    int beats = 1;
    while (spacing < label_spacing) {
        spacing *= 2;
        beats *= 2;
    }
    short left = (short)(st_word(st_arrange_x_word) - editor_margin);
    short baseline = st_word(st_arrange_y_word);
    short font = st_word(st_font_height_word);
    bool mono = st_word(st_resolution_word) == high_resolution;
    short label = (short)(baseline - font - (mono ? ruler_offset : 0));
    set_font_small();
    draw_text_fast((short)(left + label_inset), label, atari_mem + st_ruler_one_text);
    int number = 1 + beats;
    for (int pixel = spacing; pixel < editor_margin; pixel += spacing) {
        draw_parameter_field(number, 0, (short)(left + pixel - label_inset), label, 0, 0);
        number += beats;
    }
    set_font_normal();
    short top = (short)(baseline - st_word(st_baseline_word) - !mono);
    clear_ruler(left, top, (short)(baseline + st_word(st_visible_rows_word) * font + 2));
    save_matrix_ruler_pixels(left, top);
}
