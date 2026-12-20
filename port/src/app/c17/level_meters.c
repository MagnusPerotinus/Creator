/* VDI rectangles include both end points. Meter decay clears from
   the new peak through the right edge, including the bottom row. */
#include "song_panel.h"

enum {
    box_bytes = 8, bottom_offset = 6, meter_style = 4,
    output_limit = 15, page_offset = 16, bank_offset = 18, output_item = 19,
    bank_stride = 32, name_pitch = 31, label_height = 13, label_baseline = 6,
    name_chars = 5, circle_center = 320, circle_line = 11, status_left = 600
};

static void rectangle(int left, int top, int right, int bottom, bool patterned)
{
    unsigned char box[box_bytes];
    be_write16(box, (uint16_t)left);
    be_write16(box + 2, (uint16_t)top);
    be_write16(box + 4, (uint16_t)right);
    be_write16(box + bottom_offset, (uint16_t)bottom);
    if (patterned)
        vsf_interior(st_word(st_vdi_word), 2);
    vr_recfl(st_word(st_vdi_word), box);
    if (patterned)
        vsf_interior(st_word(st_vdi_word), 1);
}

/* 0x117026 draw_level_bar */
void draw_level_bar(short left, short top, short width, short height, short level)
{
    if (level > width)
        level = width;
    if (level < 0)
        level = 0;
    if (level)
        rectangle(left, top, left + level, top + height, true);
    if (width != level)
        rectangle(left + level, top, left + width, top + height, false);
}

/* 0x117146 fill_level_meter_rectangle */
void fill_level_meter_rectangle(short level, short limit, short left, short bottom)
{
    if (level > limit)
        level = limit;
    rectangle(left, bottom - st_word(st_meter_depth_word) + 2, left + level, bottom, true);
}

/* 0x11709E draw_level_meter
   An active meter jumps to the level (out of range means full); an inactive one falls by one pixel per
   call. peak is the big-endian word holding the drawn width. alternate draws with fill style 1. */
void draw_level_meter(short active, short alternate, short level, void *peak, short left, short bottom, short limit)
{
    if (!active) {
        short previous = (short)be_read16(peak);
        if (previous > 0) {
            be_write16(peak, (uint16_t)(previous - 1));
            rectangle(left + previous - 1, bottom + 1 - st_word(st_meter_depth_word),
                      left + limit, bottom + 1, false);
        }
        return;
    }
    if (level < 0 || level > limit)
        level = limit;
    if (alternate)
        vsf_style(st_word(st_vdi_word), 1);
    be_write16(peak, (uint16_t)level);
    fill_level_meter_rectangle(level, limit, left, bottom);
    if (alternate)
        vsf_style(st_word(st_vdi_word), meter_style);
}

/* 0x117516 draw_page_output_name
   Draws the 16 output names of the page's current bank (32 names per bank) as five-character labels;
   nothing when the page's output byte is 15 or more. */
void draw_page_output_name(void)
{
    const unsigned char *data = st_cell_pointer(st_page_data_long);
    if ((int8_t)data[page_offset] >= output_limit)
        return;
    unsigned char x_pos[2] = {0}, y_pos[2] = {0};
    objc_offset((struct OBJECT *)st_cell_pointer(st_page_tree_ptr), output_item, x_pos, y_pos);
    int bank = (int8_t)data[bank_offset] * bank_stride;
    short left = (short)be_read16(x_pos);
    short top = (short)be_read16(y_pos);
    fill_object_rectangle(left, (short)(top + label_height), name_pitch * tracks_per_pattern, 2);
    set_font_small();
    for (int column = 1; column <= tracks_per_pattern; ++column) {
        void *name = output_name_address((short)(bank + column));
        draw_field_text_at(name_chars, left, (short)(top + label_baseline), name);
        left = (short)(left + name_pitch);
    }
    set_font_normal();
}

/* 0x1139C0 draw_progress_circle */
void draw_progress_circle(short radius)
{
    hide_mouse();
    v_circle(st_word(st_vdi_word), (short)(st_word(st_work_x_word) + circle_center),
             (short)(st_word(st_work_y_word) + circle_line * st_word(st_font_height_word)), radius);
    restore_mouse_shape(0);
}

/* 0x11617C refresh_screen_and_status_field */
void refresh_screen_and_status_field(short status)
{
    redraw_full_screen();
    draw_parameter_field(status, 2, status_left, (short)(st_word(st_font_height_word) - 1), 0, 0);
    redraw_work_area();
}
