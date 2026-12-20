/* Creator draws bars from the bottom up. Unclipped bars use the ST's
   one-bit screen. With a clip rectangle active, GEM does the drawing. */
#include "creator_c.h"
#include "editor_services.h"
#include "st_memory.h"
#include <stdbool.h>

/* row_bytes: one line of the 640-pixel monochrome screen. style: the low byte
   asks for a checkerboard background, alternate_row picks its phase, outlined
   draws the bar's edge pixels in the background rows. */
enum {
    word_bits = 16, word_pixels = word_bits, word_bytes = 2, row_bytes = 80, pattern_bits = 0xff,
    alternate_row = 0x100, outlined = 0x8000, first_pixel = 0x8000,
    even_pixels = 0x5555, odd_pixels = 0xaaaa, rectangle_words = 4
};

/* 0x128C24 draw_vertical_bar_scanlines */
short draw_vertical_bar_scanlines(short filled_rows, short pixel_mask, short remaining_rows,
                                  void *screen, short style, long row_stride)
{
    uint32_t address = st_address(screen);
    uint16_t mask = (uint16_t)pixel_mask;
    for (unsigned row = 0; row < (uint16_t)filled_rows; ++row) {
        address -= (uint32_t)row_stride;
        unsigned char *word = st_pointer(address);
        be_write16(word, (uint16_t)(be_read16(word) | mask));
    }

    /* The low byte selects the checkerboard. Bit eight selects its phase.
       The routine returns the first background word even for zero rows. */
    uint16_t edge = (uint16_t)st_word(st_bar_outline_word);
    uint16_t first = edge;
    uint16_t second = edge;
    if (style & pattern_bits) {
        bool alternate = (style & alternate_row) != 0;
        first = (uint16_t)(mask & (edge | (alternate ? odd_pixels : even_pixels)));
        second = (uint16_t)(mask & (edge | (alternate ? even_pixels : odd_pixels)));
    }
    for (unsigned row = 0; row < (uint16_t)remaining_rows; ++row) {
        address -= (uint32_t)row_stride;
        unsigned char *word = st_pointer(address);
        uint16_t background = row & 1 ? second : first;
        be_write16(word, (uint16_t)((be_read16(word) & ~mask) | background));
    }
    return (short)first;
}

/* 0x128C10 draw_vertical_bar_stack_entry */
short draw_vertical_bar_stack_entry(short remaining, short address_high, short address_low,
                                    short filled, short mask, unsigned int caller_pc)
{
    /* The BSR at 0x128C1C leaves the outer return address immediately
       before the screen address. The inner entry reads across that pair. */
    uint32_t screen = ((uint32_t)(uint16_t)address_high << word_bits) | (uint16_t)address_low;
    short style = (short)(caller_pc >> word_bits);
    long stride = (long)((caller_pc << word_bits) | (uint16_t)address_high);
    return draw_vertical_bar_scanlines(filled, mask, remaining, st_pointer(screen), style, stride);
}

struct bar {
    short filled;
    short remaining;
    short style;
};

static void draw_word(const struct bar *bar, uint32_t address, uint16_t mask, uint16_t edge)
{
    st_put_word(st_bar_outline_word, (bar->style & outlined) ? edge : 0);
    draw_vertical_bar_scanlines(bar->filled, (short)mask, bar->remaining,
                                st_pointer(address), bar->style, row_bytes);
}

static uint16_t width_mask(enum st_cell table, short width)
{
    return be_read16(atari_mem + table + (short)(width * word_bytes));
}

static void draw_direct(short left, short bottom, short width, struct bar bar)
{
    unsigned offset = (uint16_t)left % word_pixels;
    uint32_t address = be_read32(atari_mem + st_screen_ptr);
    address += (uint32_t)((short)(bottom + 1) * row_bytes);
    address += (uint16_t)left / word_pixels * word_bytes;
    if ((bottom - bar.filled) & 1)
        bar.style |= alternate_row;

    if (width <= word_pixels) {
        /* The original tables specify which very narrow bars have edges. */
        uint16_t mask = width_mask(st_bar_masks_word, width);
        uint16_t edge = width_mask(st_bar_edges_word, width);
        draw_word(&bar, address, (uint16_t)(mask >> offset), (uint16_t)(edge >> offset));
        unsigned space = word_pixels - offset;
        if (width > (int)space)
            draw_word(&bar, address + word_bytes, (uint16_t)(mask << space), (uint16_t)(edge << space));
        return;
    }

    draw_word(&bar, address, (uint16_t)(UINT16_MAX >> offset), (uint16_t)(first_pixel >> offset));
    int pixels = width - (word_pixels - (int)offset);
    while (pixels >= word_pixels) {
        address += word_bytes;
        draw_word(&bar, address, UINT16_MAX, 0);
        pixels -= word_pixels;
    }
    /* A bar ending on a complete word has no trailing partial edge. */
    if (pixels)
        draw_word(&bar, address + word_bytes, width_mask(st_bar_masks_word, (short)pixels),
                  (uint16_t)(first_pixel >> (pixels - 1)));
}

static void draw_rectangle(short left, int top, int right, int bottom)
{
    unsigned char points[rectangle_words * word_bytes];
    be_write16(points, (uint16_t)left);
    be_write16(points + word_bytes, (uint16_t)top);
    be_write16(points + 2 * word_bytes, (uint16_t)right);
    be_write16(points + 3 * word_bytes, (uint16_t)bottom);
    vr_recfl(st_word(st_vdi_word), points);
}

static void draw_clipped(short left, short bottom, short width, struct bar bar)
{
    int right = left + width - 1;
    int boundary = bottom - bar.filled;
    if (bar.filled)
        draw_rectangle(left, boundary + 1, right, bottom);
    if (!bar.remaining)
        return;

    bool patterned = (bar.style & pattern_bits) != 0;
    if (patterned)
        vsf_interior(st_word(st_vdi_word), 2);
    else
        vsf_color(st_word(st_vdi_word), 0);
    draw_rectangle(left, boundary - bar.remaining + 1, right, boundary);
    if (patterned)
        vsf_interior(st_word(st_vdi_word), 1);
    else
        vsf_color(st_word(st_vdi_word), 1);
}

/* 0x12C924 draw_vertical_bar */
void draw_vertical_bar(short left, short bottom, short height, short filled_height, short width, short style)
{
    if (height <= 0)
        return;
    if (filled_height < 0)
        filled_height = 0;
    if (filled_height > height)
        filled_height = height;
    struct bar bar = {filled_height, (short)(height - filled_height), style};
    if (st_word(st_clipping_word))
        draw_clipped(left, bottom, width, bar);
    else
        draw_direct(left, bottom, width, bar);
}
