/* Direct 68000 screen transfers. All DBF counters are inclusive. */
#include "creator_c.h"
#include "st_memory.h"

enum {
    fast_row_words = 31,
    word_bytes = 2,
    long_bytes = 4,
    /* Note bar style record: three pattern words, then these word offsets. */
    line_period = 6,
    group_period = 8,
    line_stride = 10,
    last_column = 12
};

/* The 62-byte special case transfers one word and fifteen longwords.
   Preserve that order for overlapping rows in both directions. */
static void copy_rows(short last_row, short last_word, long gap, unsigned char *source,
                      unsigned char *destination, uintptr_t limit, int backward)
{
    const unsigned words = (uint16_t)last_word + 1u;
    const unsigned rows = (uint16_t)last_row + 1u;
    const unsigned unit = words == fast_row_words ? long_bytes : word_bytes;
    do {
        for (unsigned row = 0; row < rows; ++row) {
            for (unsigned offset = 0; offset < word_bytes * words;) {
                unsigned size = offset ? unit : word_bytes;
                if (backward) {
                    source -= size;
                    destination -= size;
                }
                if (size == word_bytes) {
                    be_write16(destination, be_read16(source));
                } else {
                    be_write32(destination, be_read32(source));
                }
                if (!backward) {
                    source += size;
                    destination += size;
                }
                offset += size;
            }
            source += backward ? -gap : gap;
            destination += backward ? -gap : gap;
        }
    } while (backward ? (uintptr_t)source > limit : (uintptr_t)destination < limit);
}

/* 0x128CBC copy_screen_block_back */
void copy_screen_block_back(short last_row, short last_word, long gap, void *source, void *destination, long source_limit)
{
    copy_rows(last_row, last_word, gap, source, destination, (uintptr_t)st_pointer((uint32_t)source_limit), 1);
}

/* 0x128D1E copy_screen_block */
void copy_screen_block(short last_row, short last_word, long gap, void *source, void *destination, long destination_limit)
{
    copy_rows(last_row, last_word, gap, source, destination, (uintptr_t)st_pointer((uint32_t)destination_limit), 0);
}

/* A note bar cycles through ordinary lines, separators and group boundaries.
   The style supplies three patterns, two reload counts and a signed stride.
   Only the wide version reads the final word count. */
static void note_lines(uint16_t lines, uint16_t groups, uint16_t last, unsigned char *screen,
                       const unsigned char *style, int wide)
{
    const short stride = (short)be_read16(style + line_stride);
    for (unsigned row = 0; row <= last; ++row) {
        screen += stride;
        const unsigned columns = wide ? be_read16(style + last_column) + 1u : 1u;
        const unsigned char *pattern = style;
        if (!lines) {
            lines = be_read16(style + line_period);
            if (groups) {
                --groups;
                pattern += word_bytes;
            } else {
                groups = be_read16(style + group_period);
                pattern += 2 * word_bytes;
            }
        } else {
            --lines;
        }
        if (!wide) {
            *screen = *pattern;
        } else {
            uint16_t pixels = be_read16(pattern);
            for (unsigned column = 0; column < columns; ++column) {
                if (pattern == style) {
                    pixels = be_read16(style);
                }
                be_write16(screen + word_bytes * column, pixels);
            }
        }
    }
}

/* 0x128D80 draw_note_bar_byte_scanlines */
void draw_note_bar_byte_scanlines(short lines, short groups, short last_row, void *screen, void *style)
{
    note_lines(lines, groups, last_row, screen, style, 0);
}

/* 0x128DBA draw_note_bar_word_scanlines */
void draw_note_bar_word_scanlines(short lines, short groups, short last_row, void *screen, void *style)
{
    note_lines(lines, groups, last_row, screen, style, 1);
}
