/* The grid uses the original ST bitplanes. A group boundary replaces
   every Nth separator. Both counters count down through zero. */
#include "matrix.h"
#include <string.h>

/* Byte offsets in the pattern block passed to the scanline primitives: 0 background, 2 grid and 4
   accent words, then the two counter reloads, the screen stride and the word count. */
enum {
    pattern_bytes = 14,
    grid_reload = 6,
    group_reload = 8,
    stride_offset = 10,
    word_count = 12,
    tile_width = 16,
    tile_height = 2,
    tile_repeats = 8,
    word_mask = 0xfff0
};

/* 0x12FE04 draw_matrix_note_bar */
void draw_matrix_note_bar(short first_scanline, short left, short top, short columns, short height,
                          short lines, short groups, short grid, short accent, short background)
{
    if (lines < 1)
        lines = 1;
    if (groups < 1)
        groups = 1;
    int skip = first_scanline > top ? first_scanline - top : 0;
    if (columns <= 0 || height <= skip)
        return;

    /* Scrolling can expose just part of a beat. Advance both counters
       by the clipped rows before writing the first visible scanline. */
    int period = lines + 1;
    short until_grid = (short)(lines - skip % period);
    short until_accent = (short)(groups - (skip / period) % (groups + 1));
    short last = (short)(height - skip - 1);
    top = (short)(top + skip);
    bool mono = st_word(st_resolution_word) == high_resolution;
    int stride = mono ? mono_stride : color_stride;
    int pixel = mono ? left : 2 * (left & word_mask) + (left & char_width);
    int bytes = mono ? columns : 2 * columns;
    unsigned char pattern[pattern_bytes];
    be_write16(pattern, (uint16_t)background);
    be_write16(pattern + 2, (uint16_t)grid);
    be_write16(pattern + 4, (uint16_t)accent);
    be_write16(pattern + grid_reload, (uint16_t)lines);
    be_write16(pattern + group_reload, (uint16_t)groups);
    be_write16(pattern + stride_offset, (uint16_t)stride);

    /* The scanline primitives advance by one stride before each store. */
    long offset = (short)pixel / char_width + (short)((top - 1) * stride);
    unsigned char *screen = st_pointer((uint32_t)(st_long(st_screen_ptr) + offset));
    if (!mono && columns == 1) {
        draw_note_bar_byte_scanlines(until_grid, until_accent, last, screen, pattern);
        draw_note_bar_byte_scanlines(until_grid, until_accent, last, screen + 2, pattern);
        return;
    }
    if (pixel & char_width) {
        draw_note_bar_byte_scanlines(until_grid, until_accent, last, screen, pattern);
        ++screen;
        --bytes;
    }
    if (bytes >= 2) {
        be_write16(pattern + word_count, (uint16_t)(bytes / 2 - 1));
        draw_note_bar_word_scanlines(until_grid, until_accent, last, screen, pattern);
        screen += bytes & ~1;
    }
    if (bytes & 1)
        draw_note_bar_byte_scanlines(until_grid, until_accent, last, screen, pattern);
}

/* The event graphic caches two 128-pixel rows using the mono stride
   even when the colour display draws the field through VDI instead. */
static unsigned char *ruler_address(short left, short top)
{
    long offset = (left >> 4) * 2 + (short)(top * mono_stride);
    return st_pointer((uint32_t)(st_long(st_screen_ptr) + offset));
}

/* 0x12FF6A save_matrix_ruler_pixels */
void save_matrix_ruler_pixels(short left, short top)
{
    const unsigned char *screen = ruler_address(left, top);
    for (int line = 0; line < tile_height; ++line)
        memcpy(atari_mem + st_ruler_tile_long + line * tile_width, screen + line * mono_stride, tile_width);
}

/* 0x12FFAA tile_saved_graphic_background */
void tile_saved_graphic_background(short left, short top)
{
    unsigned char *screen = ruler_address(left, top);
    const unsigned char *tile = atari_mem + st_ruler_tile_long;
    for (int line = 0; line < tile_height * tile_repeats; ++line)
        memcpy(screen + line * mono_stride, tile + line % tile_height * tile_width, tile_width);
}
