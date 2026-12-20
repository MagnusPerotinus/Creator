/* Creator uses 256 one-byte glyphs per font scanline and 80 bytes per
   monochrome screen row. The fast paths use a fixed baseline for both fonts. */
#include "creator_c.h"
#include "editor_services.h"
#include "st_memory.h"

enum { screen_stride = 80, font_stride = 256, baseline_offset = 13,
       glyph_width = 8, small_height = 8, tall_height = 16 };

/* 0x128B90 blit_font_glyphs */
void blit_font_glyphs(short columns, short small, void *text, void *destination)
{
    /* BRA at 0x128C06 skips the DBF. Only the initial zero test is live. */
    if (!columns)
        return;

    const unsigned char *font = st_cell_pointer(st_glyph_data_long);
    unsigned char *out = destination;
    int rows = small ? small_height : tall_height;
    for (const unsigned char *character = text; *character; ++character, ++out) {
        for (int row = 0; row < rows; ++row)
            out[row * screen_stride] = font[row * font_stride + *character];
    }
}

/* Draw text straight into screen memory (inverted for boxed text); with another font or clipping set,
   VDI draws it instead. Rows outside the clip area are skipped whole. */
static short draw_glyphs(short left, short baseline, void *text, int inverse)
{
    if (st_word(st_font_override_word) || st_word(st_clipping_word)) {
        if (inverse)
            draw_text_on_fill(st_word(st_vdi_word), left, baseline, text);
        else
            v_gtext(st_word(st_vdi_word), left, baseline, text);
        return 0;
    }

    short top = (short)(baseline - baseline_offset);
    short rows = st_word(st_cell_height_word);
    short shift = (short)(left & (glyph_width - 1));
    int aligned = !inverse && !shift;
    if (top < st_word(st_clip_top_word) || (short)(top + rows) >= st_word(st_clip_bottom_word))
        return aligned ? screen_stride : shift;

    short right = st_word(st_clip_right_word);
    long offset = (left >> 3) + (short)(top * screen_stride);
    unsigned char *out = st_pointer((uint32_t)(st_long(st_screen_ptr) + offset));
    if (aligned) {
        blit_font_glyphs((short)((short)(right - left) >> 3), (short)(rows == small_height), text, out);
        return 0;
    }

    /* Preserve the pixels on either side of the eight-bit glyph. */
    unsigned char keep = (unsigned char)(UINT8_MAX << (glyph_width - shift));
    const unsigned char *font = st_cell_pointer(st_glyph_data_long);
    for (const unsigned char *character = text; *character; ++character, ++out) {
        left = (short)(left + glyph_width);
        if (left >= right)
            break;
        for (int row = 0; row < rows; ++row) {
            unsigned char *pixel = out + row * screen_stride;
            unsigned bits = font[row * font_stride + *character] ^ (inverse ? UINT8_MAX : 0u);
            pixel[0] = (unsigned char)((pixel[0] & keep) | (bits >> shift));
            pixel[1] = (unsigned char)((pixel[1] & ~keep) | (bits << (glyph_width - shift)));
        }
    }
    return shift;
}

/* 0x12C712 draw_text_fast */
short draw_text_fast(short left, short baseline, void *text)
{
    return draw_glyphs(left, baseline, text, 0);
}

/* 0x12C842 draw_text_in_box */
short draw_text_in_box(short left, short baseline, void *text)
{
    return draw_glyphs(left, baseline, text, 1);
}
