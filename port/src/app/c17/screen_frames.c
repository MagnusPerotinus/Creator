/* VDI expects big-endian pairs of inclusive pixel coordinates. */
#include "creator_c.h"
#include "services.h"
#include "st_memory.h"
#include "editor_services.h"

/* xor_mode, replace_mode: VDI writing modes MD_XOR and MD_REPLACE. */
enum { point_bytes = 4, corners_and_start = 5, xor_mode = 3, replace_mode = 1 };

static void point(unsigned char *out, int horizontal, int vertical)
{
    be_write16(out, (uint16_t)horizontal);
    be_write16(out + 2, (uint16_t)vertical);
}

/* 0x100C9A draw_field_frame_xor */
void draw_field_frame_xor(short left, short top, short width, short height)
{
    vswr_mode(st_word(st_vdi_word), xor_mode);
    draw_field_frame(left, top, width, height);
    vswr_mode(st_word(st_vdi_word), replace_mode);
}

/* 0x100CD8 draw_field_frame */
void draw_field_frame(short left, short top, short width, short height)
{
    unsigned char points[corners_and_start * point_bytes];
    draw_frame_points(left, (short)(top + st_word(st_baseline_word)), width, points, height);
}

/* 0x100CF8 draw_frame_points */
void draw_frame_points(short left, short baseline, short width, void *points, short height)
{
    unsigned char *line = points;
    int top = (short)(baseline - st_word(st_baseline_word));
    int right = left + width;
    int bottom = top + height;
    point(line, left - 1, top - 1);
    point(line + point_bytes, left - 1, bottom);
    point(line + 2 * point_bytes, right, bottom);
    point(line + 3 * point_bytes, right, top - 1);
    point(line + 4 * point_bytes, left - 1, top - 1);
    /* A negative height selects just the top edge for the playhead. */
    if (height < 0)
        v_pline(st_word(st_vdi_word), 2, line + 3 * point_bytes);
    else
        v_pline(st_word(st_vdi_word), corners_and_start, line);
}

/* 0x100D6E fill_rectangle */
void fill_rectangle(short left, short top, short width, short height)
{
    unsigned char corners[2 * point_bytes];
    point(corners, left, top);
    point(corners + point_bytes, left + width - 1, top + height - 1);
    vr_recfl(st_word(st_vdi_word), corners);
}

/* 0x100DA2 clear_rectangle */
void clear_rectangle(short left, short top, short width, short height)
{
    vsf_color(st_word(st_vdi_word), 0);
    fill_rectangle(left, top, width, height);
    vsf_color(st_word(st_vdi_word), 1);
}

/* 0x100DF2 fill_frame_pattern */
void fill_frame_pattern(short left, short top, short width, short height)
{
    vsf_interior(st_word(st_vdi_word), 2); /* FIS_PATTERN, then back to FIS_SOLID */
    fill_rectangle(left, top, width, height);
    vsf_interior(st_word(st_vdi_word), 1);
}
