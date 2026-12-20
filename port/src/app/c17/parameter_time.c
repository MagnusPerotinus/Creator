/* Time formats preserve the ST's shared digit buffer. A later draw may
   reuse bytes outside the substring displayed by the current format. */
#include "parameter.h"

enum {
    time_bytes = 8,
    last_part = 6,
    delay_start = 5,
    delay_point = 7,
    position_beats = 2,
    position_divisions = 5,
    position_ticks = 8,
    last_beat_digit = 7,
    last_division_digit = 10,
    last_tick_digit = 13,
    duration_end = 16,
    /* Delays outside these limits show the overflow texts; inside the fine limits they get
       one more decimal place. */
    positive_limit = 99999,
    negative_limit = -9999,
    fine_limit = 1000,
    negative_fine_limit = -100,
    integer_limit = 10000,
    delay_multiplier = 31250,
    invalid_delay = 999999,     /* shown (as the positive overflow text) when the tempo is 0 */
    max_grid_ticks = 384,
    grid_choices = 10,
    whole_thousand = 1000,
    sign_threshold = 0x3fffffff, /* timecode values above this are negative positions */
    rounding_bias = 20,         /* half of the 40 subframe units the position display rounds to */
    sync_blank_left = 96,
    subframe_left = 90,
    rate_left = 72,
    bar_limit = 32000
};

struct time_parts {
    short bars, beats, divisions, ticks;
};

static struct time_parts unpack(const unsigned char *words)
{
    return (struct time_parts){
        (short)be_read16(words), (short)be_read16(words + 2),
        (short)be_read16(words + 4), (short)be_read16(words + last_part)
    };
}

static struct time_parts split(long value)
{
    unsigned char words[time_bytes] = {0};
    split_ticks_into_bar_fields(value, words, words + 2,
                                (long)st_address(words + 4), (long)st_address(words + last_part));
    return unpack(words);
}

static long negate(long value)
{
    return (long)(0u - (uint32_t)value);
}

static short decimal_delay(struct parameter field, bool glyphs)
{
    long value = field.value;
    if (value > positive_limit)
        return field_text(field, atari_mem + st_positive_limit_text);
    if (value < negative_limit)
        return field_text(field, atari_mem + st_negative_limit_text);
    unsigned char *buffer = parameter_buffer();
    int start = delay_start;
    if (value >= integer_limit || value <= -fine_limit) {
        number_to_text((short)(value / decimal), three_digits, decimal, buffer);
    } else {
        number_to_text((short)value, three_digits, decimal, buffer);
        if (value < fine_limit && value >= negative_fine_limit) {
            start = delay_start + 1;
            *text_byte(delay_point + 1) = *text_byte(delay_point);
            *text_byte(delay_point + 2) = 0;
            if (value < 0)
                *text_byte(delay_start) = '-';
        } else {
            *text_byte(delay_point + 1) = 0;
            if (value < 0)
                *text_byte(4) = '-';
        }
        *text_byte(delay_point) = '.';
    }
    if (glyphs)
        remap_digit_glyphs(text_columns, buffer + start);
    return field_text(field, buffer + start);
}

static short grid_value(struct parameter field)
{
    if (!(field.value & 3) && field.value <= max_grid_ticks) {
        for (short grid = grid_choices - 1; grid >= 0; --grid) {
            if (field.value == tick_interval(st_grid_ticks_word, grid)) {
                field_text(field, atari_mem + display_division);
                field.left += 2 * label_width;
                field.value = grid;
                return draw_denominator(field);
            }
        }
    }
    return field_number(field, -2 * label_width, (short)field.value, 2);
}

static short draw_delay(struct parameter field)
{
    if (field.format == grid_delay)
        return grid_value(field);
    if (field.format == delay_format) {
        if (!st_word(st_delay_ms_word))
            return grid_value(field);
        short tempo = st_word(st_tempo_word);
        field.value = tempo ? pc_ldiv(pc_lmul(field.value, delay_multiplier), tempo / decimal) : invalid_delay;
        if (decoded(st_double_rate_ptr))
            field.value >>= 1;
    }
    return decimal_delay(field, field.format != plain_delay);
}

static short draw_milliseconds(struct parameter field)
{
    bool seconds = field.format == seconds_format;
    short whole = (short)(field.value / whole_thousand);
    short fraction = (short)(field.value - whole * whole_thousand);
    short_to_text(whole, seconds ? 1 : 3, parameter_buffer());
    number_to_text(fraction < 0 ? (short)-fraction : fraction, two_digits, decimal, parameter_buffer());
    return field_text(field, seconds ? parameter_buffer() + 1 : text_byte(2));
}

static short draw_clock(struct parameter field, bool brief)
{
    enum { minute_separator = 5, second_separator = 8, decimal_point = 11, fraction_start = 6 };
    unsigned char words[time_bytes] = {0};
    short tempo = brief ? st_word(st_tempo_word) : decoded(st_tempo_ptr);
    short negative = scale_ticks_by_tempo(field.value, tempo, words, words + 2,
                                          (long)st_address(words + 4), (long)st_address(words + last_part));
    short hours = (short)be_read16(words);
    short minutes = (short)be_read16(words + 2);
    short seconds = (short)be_read16(words + 4);
    short fraction = (short)be_read16(words + last_part);
    if (brief) {
        short_to_text(minutes, 1, parameter_buffer());
        number_to_text(seconds, two_digits, decimal, parameter_buffer());
        *text_byte(minute_separator) = '\'';
        if (negative)
            *text_byte(3) = '-';
        field_text(field, atari_mem + st_field_space_text);
        set_font_small();
        field_text(field, text_byte(3));
        return set_font_normal();
    }
    short_to_text(hours, 3, parameter_buffer());
    number_to_text(minutes, two_digits, decimal, parameter_buffer());
    number_to_text(seconds, two_digits, decimal, text_byte(2));
    number_to_text(fraction, three_digits, decimal, text_byte(fraction_start));
    *text_byte(2) = negative ? '-' : ' ';
    *text_byte(second_separator) = ' ';
    *text_byte(minute_separator) = ' ';
    *text_byte(decimal_point) = '.';
    remap_digit_glyphs(text_columns, text_byte(3));
    return field_text(field, text_byte(2));
}

static short timecode(struct parameter field)
{
    enum {
        minutes = 2, seconds = 5, frames = 8, fraction = 9,
        first_column = 6, after_minutes = 11, after_seconds = 14,
        fraction_column = 16, after_frames = 17, padding = 18, end = 19
    };
    unsigned char words[time_bytes + 2] = {0};
    bool negative = (uint32_t)field.value > sign_threshold;
    long units = negative ? negate(field.value) : field.value;
    bool round = st_word(st_drawing_position_word) != 0;
    decode_smpte_position(round ? units + rounding_bias : units, words);
    number_to_text((short)be_read16(words), one_digit, decimal, parameter_buffer());
    number_to_text((short)be_read16(words + 2), two_digits, decimal, text_byte(minutes));
    number_to_text((short)be_read16(words + 4), two_digits, decimal, text_byte(seconds));
    number_to_text((short)be_read16(words + last_part), two_digits, decimal, text_byte(frames));
    *text_byte(padding) = *text_byte(after_frames) = *text_byte(after_seconds) =
        *text_byte(after_minutes) = *text_byte(frames) = ' ';
    *text_byte(end) = 0;
    remap_digit_glyphs(text_columns, text_byte(first_column));
    if (negative)
        *text_byte(first_column) = '-';
    if (round)
        *text_byte(after_frames) = 0;
    field_text(field, text_byte(first_column));
    set_font_small();
    /* The ST passes 10(SP) to the decoder and reads 18(SP) here.
       Subframes are rounded to half a frame in the position display. */
    short subframe = (short)be_read16(words + time_bytes);
    if (round)
        subframe = subframe < 2 * rounding_bias ? 0 : 2 * rounding_bias;
    number_to_text(subframe, one_digit, decimal, text_byte(fraction));
    draw_field_text((short)(field.left + subframe_left), field.baseline, text_byte(fraction_column));
    return set_font_normal();
}

static short reference_time(struct parameter field)
{
    draw_field_text((short)(field.left + sync_blank_left), field.baseline, atari_mem + st_field_space_text + 3);
    unsigned char reference[4];
    short error = resolve_sync_time_reference(field.value + first_bar, reference);
    if (error) {
        int key = error == 1 ? sync_missing : error == 2 ? sync_unresolved : sync_too_far;
        return draw_text_from_resource(field.left, field.baseline, atari_mem + key);
    }
    field.value = (long)(be_read32(reference) - (uint32_t)st_long(st_sync_reference_long));
    return timecode(field);
}

static short bar_position(struct parameter field)
{
    bool relative = field.format == arrange_end_format;
    long origin = relative ? st_long(st_arrange_edit_long) : field.value + first_bar;
    signature_at_position(origin);
    struct time_parts parts = split(relative ? field.value : origin - st_long(st_signature_origin_long));
    short bars = (short)(parts.bars + 1);
    if (!relative) {
        bars = (short)(bars + st_word(st_signature_offset_word));
        st_put_word(st_display_bars_word, bars);
    }
    short_to_text(bars, 2, parameter_buffer());
    short_to_text((short)(parts.beats + 1), 3, text_byte(position_beats));
    short_to_text((short)(parts.divisions + 1), 3, text_byte(position_divisions));
    short_to_text((short)(parts.ticks + 1), 3, text_byte(position_ticks));
    return field_text(field, text_byte(1));
}

static short short_position(struct parameter field)
{
    bool transform = field.format == short_transform;
    if (transform) {
        st_put_long(st_bar_ticks_long, bar_limit);
    } else {
        field.value += first_bar;
        signature_at_position(field.value);
        field.value -= st_long(st_signature_origin_long);
    }
    struct time_parts parts = split(field.value);
    short offset = st_word(st_transform_active_word);
    short beat = (short)(parts.beats + offset);
    short division = (short)(parts.divisions + offset);
    short remainder = (short)(parts.ticks + offset);
    short_to_text(beat, 3, text_byte(position_beats));
    short_to_text(division, 3, text_byte(position_divisions));
    short_to_text(remainder, 3, text_byte(position_ticks));
    if (beat && !division)
        *text_byte(last_division_digit) = '0';
    if ((beat || division) && !remainder)
        *text_byte(last_tick_digit) = '0';
    short result = field_text(field, text_byte(position_divisions));
    if (transform)
        return result;
    field.left += rate_left;
    field_text(field, atari_mem + st_field_space_text);
    set_font_small();
    field_text(field, atari_mem + (decoded(st_double_rate_ptr) ? st_double_rate_text : st_normal_rate_text));
    return set_font_normal();
}

static short current_bar(void)
{
    return (short)(st_word(st_signature_offset_word) + st_word(st_current_bar_word));
}

static struct time_parts arrangement_span(long length)
{
    long origin = st_long(st_arrange_edit_long);
    position_to_bar(origin);
    long elapsed = st_long(st_within_bar_long);
    short start = current_bar();
    position_to_bar(origin + length);
    short bars = (short)(current_bar() - start);
    long rest = st_long(st_within_bar_long) - elapsed;
    long bar = st_long(st_bar_ticks_long);
    if (bar > 0) {
        while (rest < 0) {
            rest += bar;
            --bars;
        }
        while (rest >= bar) {
            rest -= bar;
            ++bars;
        }
    }
    struct time_parts parts = split(rest);
    parts.bars = bars;
    return parts;
}

static short duration(struct parameter field)
{
    struct time_parts parts = {0};
    bool negative = false;
    if (field.format == arrange_start_format) {
        parts = arrangement_span(field.value);
    } else {
        negative = field.value < 0;
        st_put_long(st_bar_ticks_long, st_long(st_header_bar_long));
        st_put_word(st_signature_unit_word, st_word(st_header_unit_word));
        parts = split(negative ? negate(field.value) : field.value);
    }
    short_to_text(parts.bars, 2, parameter_buffer());
    if (negative)
        *text_byte(1) = '-';
    short_to_text(parts.beats, 3, text_byte(position_beats));
    short_to_text(parts.divisions, 3, text_byte(position_divisions));
    short_to_text(parts.ticks, 3, text_byte(position_ticks));
    *text_byte(duration_end) = 0;
    if (!parts.ticks)
        *text_byte(last_tick_digit) = '0';
    if (parts.bars && !parts.beats)
        *text_byte(last_beat_digit) = '0';
    if ((parts.bars || parts.beats) && !parts.divisions)
        *text_byte(last_division_digit) = '0';
    return field_text(field, text_byte(1));
}

short draw_time_parameter(struct parameter field)
{
    bool milliseconds = st_word(st_display_ms_word) != 0;
    switch (field.format) {
    case plain_delay:
    case glyph_delay:
    case delay_format:
    case grid_delay:
        return draw_delay(field);
    case minute_format:
        return timecode(field);
    case timecode_format:
        return reference_time(field);
    case millisecond_format:
    case seconds_format:
        return draw_milliseconds(field);
    case bars_format:
        return bar_position(field);
    case length_format:
    case arrange_start_format:
        return milliseconds ? draw_clock(field, false) : duration(field);
    case arrange_end_format:
        return milliseconds ? draw_clock(field, false) : bar_position(field);
    case bar_number_format:
        if (milliseconds)
            return draw_clock(field, true);
        position_to_bar(field.value + first_bar);
        short_to_text((short)(current_bar() + 1), 2, parameter_buffer());
        if (current_bar() == -1)
            *text_byte(4) = '0';
        return field_text(field, text_byte(1));
    case fraction_format:
        return draw_clock(field, true);
    case short_transform:
        return short_position(field);
    case locator_format:
    case editor_format:
    case short_position_format:
        if (field.format == editor_format && st_word(st_global_position_word))
            field.value += st_long(st_tick_offset_long);
        if (st_word(st_display_frames_word))
            return reference_time(field);
        if (milliseconds)
            return draw_clock(field, false);
        return field.format == short_position_format ? short_position(field) : bar_position(field);
    default:
        return draw_clock(field, false);
    }
}
