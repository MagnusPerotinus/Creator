/* Mouse columns determine the increment. Keys reuse the last increment
   for that format, including the last selected tempo digit. */
#include "field_edit.h"

enum {
    /* Pixel edges of the parts of a field, from its left: a click left of an edge steps that part */
    beat_end = 60,           /* bars | beats | grid steps | ticks (past grid_end) */
    grid_end = 84,
    tempo_minute_end = 44,
    tempo_second_end = 76,
    tempo_numerator = 6000,
    tempo_divisor = 3125,
    minute_end = 42,         /* hours | minutes | seconds | frames | subframes */
    second_end = 66,
    frame_end = 86,
    subdivisions = 80,       /* step of the frame part (subframes per frame) */
    seconds_per_hour = 3600,
    seconds_per_minute = 60,
    scale_threshold = 15000,
    frame_divisor = 50,
    channel_mask_bits = 31,
    channels_per_port = 16,
    port_bits = 0xe0,
    note_format = 6,
    transpose_field = 3,
    semitones = 12,
    /* Bounds of the fields whose maximum word is one of the special limits in field_edit.h */
    max_song_tick = 0xfe1f0,
    max_time = 269999999,
    min_time = -64800000,
    min_tempo = 250000,      /* 25 BPM in 1/10000 BPM */
    max_tempo = 2500000,     /* 250 BPM */
    min_signed = -990000,
    max_signed = 9990000
};

static long position_signature(long relative, short type)
{
    long tick = relative + first_bar;
    if (type == length_format) {
        st_put_long(st_bar_ticks_long, st_long(st_header_bar_long));
        st_put_word(st_signature_unit_word, st_word(st_header_unit_word));
        return tick;
    }
    if (type == editor_format && st_word(st_global_position_word))
        tick += st_long(st_tick_offset_long);
    else if (type == arrange_start_format)
        tick = st_long(st_arrange_edit_long) + relative;
    else if (type == arrange_end_format)
        tick = st_long(st_arrange_edit_long);
    signature_at_position(tick);
    return tick;
}

static short position_interval(short left, short mouse_x, long relative, short type, short step)
{
    if (mouse_x >= (short)(left + grid_end))
        return 1;
    long tick = position_signature(relative, type);
    if (mouse_x < (short)(left + bars_width)) {
        /* Stepping back across a meter change uses the preceding bar. */
        short bar = (short)st_long(st_bar_ticks_long);
        if (step == -1 && type != length_format && type != arrange_end_format) {
            long earlier = tick - ((uint16_t)bar >> 2);
            if (earlier > 0) {
                signature_at_position(earlier);
                bar = (short)st_long(st_bar_ticks_long);
            }
        }
        return bar;
    }
    if (mouse_x < (short)(left + beat_end))
        return tick_interval(st_loop_ticks_word, st_word(st_signature_unit_word));
    return (short)st_long(st_matrix_grid_long);
}

/* 0x103726 position_step_at_mouse */
short position_step_at_mouse(short left, short mouse_x, long tick, short type, short step)
{
    if (mouse_edit())
        st_put_word(st_position_step_word, position_interval(left, mouse_x, tick, type, step));
    return (short)(step * st_word(st_position_step_word));
}

/* 0x103826 lookup_field_digit_step */
long lookup_field_digit_step(short left, short mouse_x)
{
    if (mouse_edit()) {
        short digit = (short)((short)(mouse_x - left) >> 3);
        st_put_long(st_digit_step_long, tick_interval(st_digit_table_word, digit));
    }
    return st_long(st_digit_step_long);
}

/* 0x10384E tempo_step_at_mouse */
long tempo_step_at_mouse(short left, short mouse_x)
{
    if (mouse_edit()) {
        long ticks = pc_ldiv(st_word(st_tempo_word) * tempo_numerator, tempo_divisor);
        if (decoded(st_double_rate_ptr))
            ticks *= 2;
        if (mouse_x >= (short)(left + tempo_minute_end))
            ticks = mouse_x < (short)(left + tempo_second_end) ? ticks / seconds_per_minute : 1;
        st_put_long(st_tempo_step_long, ticks);
    }
    return st_long(st_tempo_step_long);
}

/* 0x1038C8 time_field_step */
long time_field_step(short left, short mouse_x)
{
    if (mouse_edit()) {
        long second = tick_interval(st_time_steps_word, decoded(st_frame_format_ptr));
        long increment = second;
        if (mouse_x < (short)(left + first_time_separator))
            increment = second * seconds_per_hour;
        else if (mouse_x < (short)(left + minute_end))
            increment = second * seconds_per_minute;
        else if (mouse_x >= (short)(left + second_end))
            increment = mouse_x < (short)(left + frame_end) ? subdivisions : 1;
        st_put_long(st_time_step_long, increment);
    }
    return st_long(st_time_step_long);
}

/* 0x106350 scale_by_frame_rate */
long scale_by_frame_rate(long interval, short scale)
{
    /* The ST halves both factors for large scales, dropping the low bit
       before multiplication. This matters for odd values above 15000. */
    short rate = tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr));
    if (scale > scale_threshold)
        return pc_ldiv(pc_lmul(interval, scale >> 1), rate * (frame_divisor / 2));
    return pc_ldiv(pc_lmul(interval, scale), rate * frame_divisor);
}

static long bound_value(long value, long minimum, long maximum)
{
    if (value < minimum)
        value = minimum;
    return value > maximum ? maximum : value;
}

/* 0x10442C limit_field_value */
long limit_field_value(long value, void *descriptor)
{
    if (st_word(st_panel_output_word))
        return bound_value(value, st_long(st_panel_min_long), st_long(st_panel_max_long));

    short minimum = descriptor_word(descriptor, field_minimum);
    short maximum = descriptor_word(descriptor, field_maximum);
    if (maximum < position_limit) {
        value = bound_value(value, minimum, maximum);
        if (descriptor_word(descriptor, field_format) == channel_format) {
            int channel = value & channel_mask_bits;
            if (channel > channels_per_port)
                channel = channels_per_port;
            value = (value & port_bits) + channel;
        }
        return value;
    }
    switch (maximum) {
    case tempo_limit: return bound_value(value, min_tempo, max_tempo);
    case signed_limit: return bound_value(value, min_signed, max_signed);
    case time_limit: return bound_value(value, minimum == -time_limit ? min_time : minimum, max_time);
    default: return bound_value(value, minimum, max_song_tick);
    }
}

/* 0x1043B2 step_field_value */
long step_field_value(long value, long step, void *descriptor)
{
    short maximum = descriptor_word(descriptor, field_maximum);
    if (maximum < 4 && step == 1) { /* small choice fields wrap round to 0 */
        long next = (long)((uint32_t)value + 1);
        return next > maximum ? 0 : next;
    }
    short format = (short)(descriptor_word(descriptor, field_format) & format_mask);
    if (format == note_format || st_word(st_active_field_word) == transpose_field) {
        if (step == large_step)
            step = semitones;
        else if (step == -large_step)
            step = -semitones;
    }
    return limit_field_value((long)((uint32_t)value + (uint32_t)step), descriptor);
}
