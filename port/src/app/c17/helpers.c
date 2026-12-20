/* Hand-translated Creator routines with no dependency on C++ memory views.
   Keep the entry addresses in sync with the export. */
#include "creator_c.h"
#include <stdint.h>

enum {
    dos_basename_size = 8,
    dos_filename_size = 12,
    factor_base = 10000,
    decimal_base = 10,
    short_field_width = 6,
    number_field_width = 9,
    digit_glyph_offset = 0x20,   /* '0'-'9' (0x30) -> the font's alternate digit glyphs at 0x10-0x19 */
    default_list_setting = 16,
    end_of_sysex = 0xf7,
    register_bits = 32,
    shift_count_mask = 63
};

/* The sign column is an offset in an existing field. Keep bytes to its
   left unless digits extend into them. Zero leaves only padding. */
static void format_number(short value, int sign_column, int radix, char *text, int end, char pad)
{
    text[end] = '\0';
    text[sign_column] = value < 0 ? '-' : pad;
    int magnitude = pc_abs(value);  /* NEG.W leaves -32768 negative */
    while (magnitude != 0) {
        text[--end] = (char)('0' + magnitude % radix);
        magnitude /= radix;
    }
    while (end > sign_column + 1) {
        text[--end] = pad;
    }
}

/* 0x1033E4 short_to_text */
void short_to_text(short value, short sign_column, void *text)
{
    format_number(value, sign_column, decimal_base, text, short_field_width, ' ');
}

/* 0x103438 number_to_text */
void number_to_text(short value, short sign_column, short radix, void *text)
{
    format_number(value, sign_column, radix, text, number_field_width, '0');
}

/* 0x10618A remap_digit_glyphs */
void remap_digit_glyphs(short max_length, void *text)
{
    char *glyphs = text;
    for (int index = 0; index < max_length && glyphs[index]; ++index) {
        if (glyphs[index] >= '0' && glyphs[index] <= '9') {
            glyphs[index] -= digit_glyph_offset;
        }
    }
}

/* 0x1187CA apply_mouse_dead_zone */
short apply_mouse_dead_zone(short radius, short delta)
{
    if (delta < 0) {
        return delta + radius > 0 ? 0 : (short)(delta + radius);
    }
    return delta < radius ? 0 : (short)(delta - radius);
}

/* 0x119616 ensure_positive_list_setting */
short ensure_positive_list_setting(void *setting)
{
    signed char *value = setting;
    if (*value < 1) {
        *value = default_list_setting;
    }
    return *value;
}

/* 0x11CC4C message_length_to_f7 */
short message_length_to_f7(void *message)
{
    const unsigned char *start = message;
    const unsigned char *end = start;
    while (*end != end_of_sysex) {
        ++end;
    }
    return (short)(end - start);
}

/* 0x123D5A pad_text_to_width */
short pad_text_to_width(short width, char padding, char stop, void *text)
{
    char *buffer = text;
    int length = 0;
    while (buffer[length] && buffer[length] != stop) {
        ++length;
    }
    while (length < width) {
        buffer[length++] = padding;
    }
    return (short)length;
}

/* 0x123D80 compare_text */
short compare_text(short count, char *text, char *other)
{
    return compare_text_loop(count, text, other);
}

/* 0x123D8E compare_text_loop */
short compare_text_loop(short count, char *text, char *other)
{
    /* The end of the first string alone is a match. */
    for (unsigned left = (uint16_t)count; left && *text; --left) {
        if (*text++ != *other++) {
            return 0;
        }
    }
    return 1;
}

/* 0x123D9A copy_bytes */
void copy_bytes(short count, void *destination, void *source)
{
    copy_bytes_forward(count, destination, source);
}

/* 0x123D9E copy_bytes_forward */
void copy_bytes_forward(short count, void *destination, void *source)
{
    /* The ST loop copies forward even when the two ranges overlap. */
    unsigned char *output = destination;
    const unsigned char *from = source;
    for (unsigned left = (uint16_t)count; left; --left) {
        *output++ = *from++;
    }
}

/* LSL.L takes the low six bits of the shift count. Counts 32..63
   shift the entire longword out. */
static uint32_t first_mask(short bit)
{
    const unsigned shift = (unsigned)bit & shift_count_mask;
    return shift < register_bits ? UINT32_C(1) << shift : 0;
}

/* 0x12438C clear_bit_range */
long clear_bit_range(long value, short first, short last)
{
    uint32_t bits = (uint32_t)value;
    uint32_t mask = first_mask(first);
    for (int bit = first; bit <= last; ++bit) {
        bits &= ~mask;
        mask <<= 1;
    }
    return (long)bits;
}

/* 0x1243AC invert_bit_range */
long invert_bit_range(long value, short first, short last)
{
    uint32_t bits = (uint32_t)value;
    uint32_t mask = first_mask(last);
    for (int bit = last; bit >= first; --bit) {
        /* ASR replicates bit 31, so the mask can cover several bits.
           The original tests the full mask before setting or clearing it. */
        bits = (bits & mask) ? bits & ~mask : bits | mask;
        mask = (mask >> 1) | (mask & UINT32_C(0x80000000));  /* ASR.L */
    }
    return (long)bits;
}

/* 0x128662 divide_four_decimals */
/* dividend / divisor * 10000, i.e. the quotient with four decimal places (tempos in 1/10000 BPM). */
long divide_four_decimals(long dividend, long divisor, long unused)
{
    const long pair_scale = 100;
    (void)unused;
    /* Take two digits at a time, keeping the original longword wrap. */
    const long whole = pc_ldiv(dividend, divisor);
    const long remainder = pc_lmul(pc_lmod(dividend, divisor), pair_scale);
    const long hundredths = pc_ldiv(remainder, divisor);
    const long rest = pc_lmul(pc_lmod(remainder, divisor), pair_scale);
    return (long)(((unsigned long)whole * pair_scale + hundredths) * pair_scale + pc_ldiv(rest, divisor));
}

/* 0x1286EC scale_fraction */
/* amount * numerator / denominator without overflowing the product for large amounts. */
long scale_fraction(long amount, long numerator, long denominator)
{
    const long whole = pc_ldiv(amount, denominator);
    const long remainder = pc_lmod(amount, denominator);
    const long fraction = pc_ldiv(pc_lmul(remainder, numerator), denominator);
    return (long)((unsigned long)pc_lmul(whole, numerator) + fraction);
}

/* 0x128E60 position_table_entry */
unsigned position_table_entry(unsigned frame_count)
{
    enum { frames_per_minute = 1800, correction_limit = 5, word_bits = 16, drop_factor = 0xe667 };
    uint16_t minutes = (uint16_t)(frame_count / frames_per_minute);
    uint16_t frames = (uint16_t)(frame_count % frames_per_minute);

    /* 30 fps drop-frame. The ST uses a fixed-point multiplier and limits
       correction to five levels. The caller swaps the two halves of D1. */
    for (int level = 1; ; ++level) {
        const unsigned skipped = ((uint16_t)(minutes + 1) * (unsigned)drop_factor >> word_bits) * 2;
        const uint16_t shown = (uint16_t)(frames + skipped);
        if (shown < frames_per_minute || level == correction_limit) {
            return (unsigned)shown << word_bits | minutes;
        }
        ++minutes;
        frames = (uint16_t)(frames - frames_per_minute);
    }
}

/* 0x12CDAC append_text */
void append_text(void *destination, void *source)
{
    char *output = destination;
    const char *from = source;
    while (*output) {
        ++output;
    }
    do {
        *output++ = *from;
    } while (*from++);
}

/* 0x12CDD0 text_length_word */
short text_length_word(void *text)
{
    const char *start = text;
    const char *end = start;
    while (*end) {
        ++end;
    }
    return (short)(end - start);
}

/* 0x12DF66 copy_counted_bytes_entry */
long copy_counted_bytes_entry(short count, void *source, void *destination)
{
    return copy_counted_bytes(count, source, destination);
}

/* 0x12DF6A copy_counted_bytes */
long copy_counted_bytes(short count, void *source, void *destination)
{
    copy_bytes_forward(count, destination, source);
    return UINT16_MAX;  /* D0.w after the final decrement, even for an empty range */
}

/* 0x12FD7E min_short */
short min_short(short first, short second)
{
    return first < second ? first : second;
}

/* 0x12FD88 max_short */
short max_short(short first, short second)
{
    return first > second ? first : second;
}

/* 0x11097A toggle_boolean_word */
short toggle_boolean_word(short previous)
{
    return (short)(previous == 0);
}

static void write_extension(char *dot, const char *extension)
{
    *dot++ = '.';
    for (int index = 0; index < 3; ++index) {
        *dot++ = *extension++;
    }
    *dot = '\0';
}

/* 0x1145C2 make_dos_file_name */
/* Turn the first eight characters into an upper-case 8.3 name with `extension`; any character other than
   A-Z and 0-9 becomes a space. */
void make_dos_file_name(void *name, void *extension)
{
    char *text = name;
    write_extension(text + dos_basename_size, extension);
    for (int index = 0; index < dos_basename_size; ++index) {
        if (pc_islower(text[index])) {
            text[index] = (char)pc_char_translate(text[index]);
        }
        if (!pc_isupper(text[index]) && !pc_isdigit(text[index])) {
            text[index] = ' ';
        }
    }
}

/* 0x114BC8 set_file_extension */
short set_file_extension(void *name, void *extension)
{
    char *text = name;
    for (int index = 0; index < dos_filename_size; ++index) {
        if (text[index] == '\0' || text[index] == '.') {
            write_extension(text + index, extension);
            return (short)(index == 0);
        }
    }
    return 0;
}

/* 0x123D46 pad_and_terminate_text */
short pad_and_terminate_text(short width, char padding, void *text)
{
    short length = pad_text_to_width(width, padding, '\0', text);
    ((char *)text)[length] = '\0';
    return length;
}

/* 0x128730 scale_by_ten_thousandths */
long scale_by_ten_thousandths(long amount, long factor)
{
    return scale_fraction(amount, factor, factor_base);
}
