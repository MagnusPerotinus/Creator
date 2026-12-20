/* Framed parameter labels are composed off screen in a one-plane GEM
   bitmap. Edges and caps come from the program's six original patterns. */
#include "creator_c.h"
#include "editor_services.h"
#include "st_memory.h"
#include <string.h>

/* stride: bytes per scratch row (320 pixels); data_offset: dat_table pointer in a GEM font header;
   *_offset: the metric tables (three words each) after st_raster_base_word; *_slot: MFDB fields. */
enum { stride = 40, raster_rows = 120, font_stride = 256, data_offset = 0x4c,
       glyph_width = 8, small_height = 8, tall_height = 16, max_columns = 29,
       lower_offset = 6, cap_offset = 12, foot_offset = 18, start_offset = 24,
       descriptor_size = 20, source_rows = 100, screen_rows = 400, screen_width = 640,
       width_slot = 4, height_slot = 6, words_slot = 8, planes_slot = 12, coordinates = 8, word_bits = 16 };

struct frame_pattern {
    int left, top, bottom, right;
};

/* Byte offsets from parameter_raster_glyph_00, normal then inverse. */
static const struct frame_pattern patterns[] = {
    {0x022, 0x01e, 0x034, 0x03e},
    {0x056, 0x050, 0x06c, 0x074},
    {0x094, 0x08a, 0x0ae, 0x0b2},
    {0x0d0, 0x0cc, 0x0e2, 0x0ec},
    {0x104, 0x0fe, 0x11a, 0x122},
    {0x142, 0x138, 0x15c, 0x160}
};

static void paint_edge(unsigned char *out, const unsigned char *edge, int top, int middle, int bottom)
{
    /* The two middle scanlines repeat until the lower corner. */
    for (int row = 0; row < top + middle + bottom; ++row) {
        int source = row;
        if (row >= top + middle)
            source = row - middle + 2;
        else if (row >= top)
            source = top + ((row - top) & 1);
        be_write16(out + row * stride, be_read16(edge + 2 * source));
    }
}

static void paint_cap(unsigned char *out, const unsigned char *cap, int rows)
{
    for (int row = 0; row < rows; ++row)
        be_write16(out + row * stride, be_read16(cap + 2 * row));
}

static void describe_bitmap(unsigned char *form, const unsigned char *pixels, int width, int height)
{
    be_write32(form, st_address(pixels));
    be_write16(form + width_slot, (uint16_t)width);
    be_write16(form + height_slot, (uint16_t)height);
    be_write16(form + words_slot, (uint16_t)(width / word_bits));
    be_write16(form + planes_slot, 1);
}

static void copy_label(unsigned char *pixels, int start, int end, int height, short left, short top)
{
    /* GEM MFDBs, with a null address for the physical screen. Creator
       advertises a 100-row source even though its scratch area holds 120. */
    unsigned char source[descriptor_size] = {0};
    unsigned char screen[descriptor_size] = {0};
    describe_bitmap(source, pixels, stride * glyph_width, source_rows);
    describe_bitmap(screen, NULL, screen_width, screen_rows);
    uint32_t descriptor = st_address(source);
    int corners[] = {start, 0, end, height - 1, left, top, left + end, top + height - 1};
    unsigned char points[coordinates * 2];
    for (int point = 0; point < coordinates; ++point)
        be_write16(points + 2 * point, (uint16_t)corners[point]);
    /* Mode 3 is the VDI replace mode S_ONLY. */
    copy_raster_block(st_word(st_vdi_word), 3, (long)st_address(points), (short)(descriptor >> word_bits),
                      (short)descriptor, (long)st_address(screen));
}

/* 0x12906E blit_parameter_text_raster
   Draws text inside a patterned frame; style 1..3 picks the frame, a negative style inverts it.
   Labels that do not fit (too tall, too short or too long) are not drawn. */
void blit_parameter_text_raster(long address, short left, short top, short height, short style)
{
    int inverse = style < 0;
    int index = (inverse ? -style : style) - 1;
    if (index < 0 || index >= 3)
        return;

    const unsigned char *table = atari_mem + st_raster_base_word;
    const unsigned char *metrics = table + 2 * index;
    int upper = be_read16(metrics);
    int lower = be_read16(metrics + lower_offset);
    int cap = be_read16(metrics + cap_offset);
    int foot = be_read16(metrics + foot_offset);
    int start = be_read16(metrics + start_offset);
    int middle = height - upper - lower;
    height = (short)(height - (middle & 1));
    int available = height - cap - foot;
    if (middle < 0 || height > raster_rows || available < small_height)
        return;

    const unsigned char *text = st_pointer((uint32_t)address);
    int length = 0;
    while (text[length]) {
        if (++length > stride - 3)
            return;
    }

    int rows = available >= tall_height ? tall_height : small_height;
    int first = cap + (available - rows) / 2;
    const unsigned char *header = st_cell_pointer(rows == tall_height ? st_font_tall_ptr : st_font_small_ptr);
    const unsigned char *font = st_read_pointer(header + data_offset);
    const struct frame_pattern *pattern = patterns + index + (inverse ? 3 : 0);
    unsigned char raster[stride * raster_rows];
    unsigned char background = inverse ? UINT8_MAX : 0;
    memset(raster, background, (size_t)height * stride);
    paint_edge(raster, table + pattern->left, upper, middle & ~1, lower);
    for (int column_index = 0; column_index < length; ++column_index) {
        unsigned char *column = raster + column_index + 1;
        /* Caps cover pairs of columns. The corners supply the outer half. */
        if (column_index & 1) {
            paint_cap(column, table + pattern->top, cap);
            paint_cap(column + (height - foot) * stride, table + pattern->bottom, foot);
        }
        /* The label routine sign-extends the character before indexing. */
        int code = (int8_t)text[column_index];
        for (int row = 0; row < rows; ++row)
            column[(first + row) * stride] = font[row * font_stride + code] ^ background;
    }
    paint_edge(raster + length + 1, table + pattern->right, upper, middle & ~1, lower);
    copy_label(raster, start, start + (length + 1) * glyph_width - 1, height, left, top);
}

/* 0x12C636 draw_padded_parameter_text
   Centres text in width / 8 - 1 columns and draws it framed with the pattern for style
   from the st_text_styles_word table. */
void draw_padded_parameter_text(short left, short top, short width, void *text, short height, short style)
{
    unsigned char padded[max_columns + 1];
    int columns = width / glyph_width - 1;
    if (columns < 0)
        return;
    if (columns > max_columns)
        columns = max_columns;
    int length = 0;
    while (length < columns && ((unsigned char *)text)[length])
        ++length;
    memset(padded, ' ', (size_t)columns);
    memcpy(padded + (columns - length) / 2, text, (size_t)length);
    padded[columns] = 0;
    short pattern = (short)be_read16(atari_mem + st_text_styles_word + (short)(style * 2));
    blit_parameter_text_raster((long)st_address(padded), (short)(left + 1), (short)(top + 1),
                               (short)(height - 1), pattern);
}
