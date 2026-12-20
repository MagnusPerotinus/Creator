/* GEM text, palette and word-aligned scrolling operations. */
#include "song_panel.h"
#include <string.h>

/* *_point: vst_point sizes; *_width: character cell widths of those fonts in pixels.
   raster_mode: VDI MD_XOR. vdi_parameters: work_in words 0-9 set to 1, word 10 = 2 (raster coordinates). */
enum {
    small_point = 4, medium_point = 9, large_point = 13,
    small_width = 6, medium_width = 8, raster_mode = 3,
    vdi_parameters = 10, rectangle_bytes = 8, bottom_offset = 6
};

/* 0x12EE66 open_vdi_workstation */
void open_vdi_workstation(void)
{
    unsigned char *input = atari_mem + st_vdi_input_words;
    for (int index = 0; index < vdi_parameters; ++index)
        be_write16(input + 2 * index, 1);
    be_write16(input + 2 * vdi_parameters, 2);
    st_put_word(st_vdi_word, st_word(st_gem_phys_handle_word));
    v_opnvwk(input, atari_mem + st_vdi_word, atari_mem + st_vdi_output_words);
}

/* 0x12EDBE set_colors_inverted */
void set_colors_inverted(void)
{
    vs_color(st_word(st_vdi_word), 1, atari_mem + st_palette_one_word);
    vs_color(st_word(st_vdi_word), 0, atari_mem + st_palette_zero_word);
}

/* 0x12EDE8 set_colors_normal */
void set_colors_normal(void)
{
    vs_color(st_word(st_vdi_word), 1, atari_mem + st_palette_zero_word);
    vs_color(st_word(st_vdi_word), 0, atari_mem + st_palette_one_word);
}

static short select_font(short size, short width)
{
    unsigned char *metric = atari_mem + st_font_metric_byte;
    short result = vst_point(st_word(st_vdi_word), size, metric, metric, metric, metric);
    st_put_word(st_font_override_word, width);
    return result;
}

/* 0x12EBFC set_font_small */
void set_font_small(void)
{
    select_font(small_point, small_width);
}

/* 0x12EC26 set_font_normal */
short set_font_normal(void)
{
    return select_font(st_word(st_resolution_word) == high_resolution ? large_point : medium_point, 0);
}

/* 0x12EC6E set_font_medium */
void set_font_medium(void)
{
    select_font(medium_point, medium_width);
}

/* 0x103488 draw_text_on_fill
   Fills the text's cell box with the current fill, then XORs the text onto it. */
void draw_text_on_fill(short handle, short left, short baseline, void *text)
{
    short font = st_word(st_font_override_word);
    int width = font && font != medium_width ? small_width : medium_width;
    int top = baseline - (font ? width - 2 : st_word(st_baseline_word));
    int bottom = font ? baseline + 1 : top + st_word(st_font_height_word) - 1;
    unsigned char box[rectangle_bytes];
    be_write16(box, (uint16_t)left);
    be_write16(box + 2, (uint16_t)top);
    be_write16(box + 4, (uint16_t)(left + (int)strlen(text) * width - 1));
    be_write16(box + bottom_offset, (uint16_t)bottom);
    vr_recfl(handle, box);
    vswr_mode(handle, raster_mode);
    v_gtext(handle, left, baseline, text);
    vswr_mode(handle, 1);
}

/* 0x128B60 probe_address_c343f4 */
void probe_address_c343f4(void)
{
    st_put_word(st_font_blit_word, 0);
}

/* 0x128B86 buserr_probe_handler */
void buserr_probe_handler(void)
{
    st_put_word(st_font_blit_word, 1);
}

/* Moves the screen columns between left and right (screen addresses) up or down by height lines;
   st_text_columns_word is the screen line length in words. */
static void scroll_text_region(short height, void *left, void *right, long bottom, bool down)
{
    short words = (short)pc_ldiv((long)(st_address(right) - st_address(left)), 2);
    if (words <= 0 || height <= 0)
        return;

    short stride = st_word(st_text_columns_word);
    long gap = (short)(stride - words) * 2;
    int distance = (short)(height * stride) * 2;
    if (down) {
        uint32_t last = (uint32_t)bottom - (uint32_t)((stride - words) * 2);
        copy_screen_block_back((short)(height - 1), (short)(words - 1), gap,
                               st_pointer(last), st_pointer(last + (uint32_t)distance), (long)st_address(right));
    } else {
        copy_screen_block((short)(height - 1), (short)(words - 1), gap,
                          st_pointer(st_address(left) + (uint32_t)distance), left, bottom);
    }
}

/* 0x12623E scroll_text_rows_up */
void scroll_text_rows_up(short height, void *left, void *right, long bottom)
{
    scroll_text_region(height, left, right, bottom, false);
}

/* 0x126296 scroll_text_rows_down */
void scroll_text_rows_down(short height, void *left, void *right, long bottom)
{
    scroll_text_region(height, left, right, bottom, true);
}
