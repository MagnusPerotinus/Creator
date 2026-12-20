/* The event editor and Arrange share a row renderer and a decoded cursor. */
#include "event_display.h"

enum {
    wide_line = 45,          /* text at least this long also uses the graphic margin left of the row */
    minimum_bar = 24,        /* shortest note graphic, in ticks */
    missing_duration = 1000, /* graphic length of a note without a note off */
    extension_columns = 8,
    extension_spacing = 32,
    preview_x = 24,
    extension_padding = 19,
    padding_x = 208,
    extension_format = 0x32,
    data_mask = 127,
    channel_mask = 15,
    arrange_status = 0x30,   /* arrange list entry: a pattern into a column */
    arrange_format = 0x47,
    arrange_name_size = 20,
    pattern_chars = 8,
    pattern_x = 40,
    sign_x = 32,
    columns_x = 112,
    number_x = 114,
    divider_x = 130,
    column_spacing = 18,
    arrange_blank = 8,       /* byte offset into the blank line text pointers at st_blank_line_ptr */
    point_bytes = 8,         /* one v_pline line: two x/y pairs */
    mute_status = 0x40,      /* marker events; both data bytes 0 is the loop marker */
    mute_command = 6,        /* marker data 2 for a mute event; channel bit 0 is on/off */
    mute_format = 0x5f,
    mute_x = 152,
    /* Hardware events (0x60): channel bits 1-3 extend data 1 (* 128) and bit 0 is the low bit of data 2 */
    packed_status = 0x60,
    upper_bits = 14,
    upper_weight = 64,
    /* Pseudo event numbers: 5-12 show their own value and channel, 60 and 61 are text events */
    first_fader = 5,
    last_fader = 12,
    text_start = 60,
    text_end = 61,
    caption_x = 112,
    caption_chars = 27,
    comment_x = 176,
    comment_chars = 23,
    caption_channel_x = 328,
    caption_format = 0x15,
    channel_format = 0x19,
    time_format = 0x42,
    type_format = 7,
    duration_format = 0x46
};

/* 0x1061B2 cursor_position_to_bar */
void cursor_position_to_bar(void)
{
    position_to_bar(position());
}

/* 0x126B7C draw_pattern_name */
void draw_pattern_name(short boxed, short pattern, short left, short baseline)
{
    short saved = st_word(st_boxed_text_word);
    st_put_word(st_boxed_text_word, boxed);
    char name[arrange_name_size] = {0};
    read_arrange_entry_name(name);
    if (compare_text(pattern_chars - 1, (char *)atari_mem + st_pattern_prefix_text, name)) {
        copy_bytes(pattern_chars, name, pattern_name_address(pattern));
        name[pattern_chars] = ' ';
    }
    draw_field_text_at(pattern_chars + 1, (short)(left + pattern_x), baseline, name);
    st_put_word(st_boxed_text_word, saved);
}

/* 0x126DFC draw_event_column_divider */
void draw_event_column_divider(short left, short baseline)
{
    int top = baseline - st_word(st_baseline_word);
    unsigned char points[point_bytes];
    be_write16(points + 2, (uint16_t)top);
    be_write16(points + point_bytes - 2, (uint16_t)(top + st_word(st_font_height_word) - 1));
    for (int offset = 0; offset <= 2 * column_spacing; offset += column_spacing) {
        be_write16(points, (uint16_t)(left + offset));
        be_write16(points + 4, (uint16_t)(left + offset));
        v_pline(st_word(st_vdi_word), 2, points);
    }
}

static void arrange_line(short origin, short baseline)
{
    if (decoded(st_flags_ptr)) {
        text_at(origin, baseline, atari_mem + st_extension_bytes_text);
        return;
    }
    if ((decoded(st_status_ptr) & status_mask) != arrange_status) {
        text_at(origin, baseline, atari_mem + st_no_entry_text);
        return;
    }
    read_arrange_entry();
    uint32_t saved = st_cursor_value();
    number_at(st_long(st_entry_time_long), arrange_format, origin, baseline);
    text_at(origin + columns_x, baseline, atari_mem + st_arrange_columns_text);
    short pattern = decoded(st_note_ptr);
    number_at(pattern, 1, origin + number_x + (decoded(st_status_ptr) & channel_mask) * column_spacing, baseline);
    long offset = st_long(st_entry_offset_long);
    char sign[] = {(char)(offset < 0 ? '-' : offset > 0 ? '+' : ' '), 0};
    text_at(origin + sign_x, baseline, sign);
    draw_pattern_name(0, pattern, origin, baseline);
    draw_event_column_divider((short)(origin + divider_x), baseline);
    st_set_cursor(saved);
}

static short decode_current(void)
{
    st_cursor_fn decode = st_cursor_routine(be_read32(atari_mem + st_decode_callback));
    return (short)decode();
}

static void padded_text(short origin, short baseline, int length, int width)
{
    unsigned char *text = atari_mem + st_transform_work_long;
    for (int index = length; index < width; ++index)
        text[index] = ' ';
    text[width] = 0;
    text_at(origin, baseline, text);
}

static short extension_line(short origin, short baseline)
{
    if (decoded(st_flags_ptr) > record_size)
        set_decoded(st_flags_ptr, record_size);
    if (is_continuation_event()) {
        int length = read_event_text();
        int width = st_word(st_editor_chars_word) - 1;
        if (length < wide_line)
            width -= editor_margin / char_width;
        else
            origin -= editor_margin;
        padded_text(origin, baseline, length, width);
        short result = decode_current();
        st_put_word(st_line_state_word, -1);
        return result;
    }

    text_at(origin, baseline, st_cell_pointer(st_extension_blank_ptr));
    unsigned char *event = st_pointer(st_cursor_value());
    if (event[-record_size] == 1 && (event[1 - record_size] & status_mask) == special_status) {
        number_at((long)(be_read32(event) & INT32_MAX), extension_format, origin + type_x, baseline);
        return draw_field_text_at(extension_padding, (short)(origin + padding_x), baseline,
                                  atari_mem + st_extension_padding_text);
    }

    char preview[record_size + 1] = {0};
    int count = decoded(st_flags_ptr);
    for (int index = 0; index < extension_columns; ++index) {
        short left = (short)(origin + type_x + index * extension_spacing);
        if (index < count && index < record_size) {
            int code = be_read16(st_cell_pointer(st_status_ptr) + index * 2) & data_mask;
            preview[index] = (char)(code < ' ' ? '.' : code);
            number_at(code, st_word(st_alternate_mode_word) ? alternate_format : decimal_format, left, baseline);
        } else {
            text_at(left, baseline, atari_mem + st_empty_value_text);
        }
    }
    text_at(origin + preview_x, baseline, preview);
    return 0;
}

/* An event carries text when the next two records are both continuations. */
static bool has_text(uint32_t address)
{
    const unsigned char *event = st_pointer(address);
    return (event[record_size] & event[2 * record_size] & continuation) != 0;
}

static short inline_text(uint32_t address, short origin, short baseline, bool special)
{
    st_set_cursor(address + 2 * record_size);
    int length = read_event_text();
    if (special)
        text_at(origin + type_x, baseline, atari_mem + st_empty_value_text + 3);
    padded_text((short)(origin + (special ? caption_x : comment_x)), baseline, length,
                special ? caption_chars : comment_chars);
    st_set_cursor(address);
    return decode_current();
}

static long note_duration(short origin, short baseline)
{
    st_put_long(st_header_bar_long, st_long(st_bar_ticks_long));
    st_put_word(st_header_unit_word, st_word(st_signature_unit_word));
    uint32_t saved = st_cursor_value();
    long start = position();
    long duration = missing_duration;
    if (svc_1D()) {
        duration = position() - start;
        number_at(duration, duration_format, origin + duration_x, baseline);
    } else {
        text_at(origin + duration_x, baseline, find_text(atari_mem + st_missing_release_byte));
    }
    /* Restore the record pointer only. The decoded release remains visible. */
    st_set_cursor(saved);
    return duration;
}

static long event_values(short origin, short baseline, int status)
{
    short note = decoded(st_note_ptr);
    if (st_word(st_alternate_mode_word)) {
        number_at(note, alternate_format, origin + pitch_x, baseline);
        number_at(decoded(st_velocity_ptr), alternate_format, origin + value_x, baseline);
    } else {
        number_at(note, note_format(status), origin + pitch_x, baseline);
        short value = decoded(st_velocity_ptr);
        if (status == note_on && !value)
            text_at(origin + value_x, baseline, atari_mem + st_note_off_text);
        else if (status == special_status && (note < first_fader || note > last_fader)) {
            if (draw_pseudo_event_value(origin, baseline))
                return minimum_bar;
        } else if (status == program_change || status == channel_pressure)
            text_at(origin + value_x, baseline, atari_mem + st_empty_value_text);
        else
            number_at(value, decimal_format, origin + value_x, baseline);
    }
    if (status == note_on && decoded(st_velocity_ptr))
        return note_duration(origin, baseline);
    draw_event_value_name(origin, baseline);
    return minimum_bar;
}

static short packed_values(short origin, short baseline, int channel, bool mute)
{
    if (mute) {
        text_at(origin + type_x, baseline, atari_mem + st_mute_event_text);
        number_at(channel & 1, mute_format, origin + mute_x, baseline);
    }
    int packed = decoded(st_note_ptr) + (channel & upper_bits) * upper_weight;
    number_at((short)packed, decimal_format, origin + pitch_x, baseline);
    if (mute)
        text_at(origin + value_x, baseline, atari_mem + st_empty_value_text);
    else
        number_at((channel & 1) + decoded(st_velocity_ptr) * 2, decimal_format, origin + value_x, baseline);
    return draw_event_value_name(origin, baseline);
}

static void event_bar(short origin, short baseline, long tick, long duration)
{
    if (st_word(st_graphic_enabled_word)) {
        if (duration < minimum_bar)
            duration = minimum_bar;
        draw_parameter_field(tick, graphic_format, (short)(origin - editor_margin), baseline, duration, 0);
    }
}

/* 0x126382 draw_event_line */
short draw_event_line(short origin, short baseline)
{
    st_put_word(st_line_state_word, 0);
    if (st_word(st_editor_open_word) != 1) {
        arrange_line(origin, baseline);
        return 0;
    }
    if (decoded(st_flags_ptr))
        return extension_line(origin, baseline);

    uint32_t address = st_cursor_value();
    int status = decoded(st_status_ptr) & status_mask;
    int channel = decoded(st_status_ptr) & channel_mask;
    number_at(position() - first_bar, time_format, origin, baseline);
    if (st_word(st_display_ms_word) || st_word(st_display_frames_word))
        cursor_position_to_bar();
    long tick = st_long(st_within_bar_long);
    int note = decoded(st_note_ptr);
    bool text_event = status == special_status && (note == text_start || note == text_end);
    if (text_event && st_word(st_skip_extensions_word) && has_text(address)) {
        number_at(channel, caption_format, origin + caption_channel_x, baseline);
        return inline_text(address, origin, baseline, true);
    }
    if (status == mute_status) {
        if (!decoded(st_velocity_ptr) && !note)
            return text_at(origin + type_x, baseline, find_text(atari_mem + st_special_event_byte));
        if (decoded(st_velocity_ptr) == mute_command)
            return packed_values(origin, baseline, channel, true);
    }

    number_at(status >> 4, type_format, origin + type_x, baseline);
    text_at(origin + channel_x, baseline, atari_mem + st_empty_value_text + 1);
    bool channel_event = status >= note_off && status < system_status;
    if (channel_event && st_word(st_text_filter_word)) {
        if (has_text(address)) {
            inline_text(address, origin, baseline, false);
            event_bar(origin, baseline, tick, cursor_note_length());
            return 0;
        }
        decode_at(address);
    }
    bool fader = status == special_status && note >= first_fader && note <= last_fader;
    if (channel_event || status < mute_status || text_event || fader)
        number_at(channel, channel_format, origin + channel_x, baseline);
    else if (status == packed_status)
        return packed_values(origin, baseline, channel, false);

    event_bar(origin, baseline, tick, event_values(origin, baseline, status));
    return 0;
}

static void row_background(short left, short baseline)
{
    if (st_word(st_editor_open_word) == 1 && st_word(st_graphic_enabled_word))
        draw_event_graphic_background((short)(left - editor_margin), baseline);
}

/* 0x126306 draw_empty_editor_row */
void draw_empty_editor_row(short left, short baseline)
{
    row_background(left, baseline);
    int offset = st_word(st_editor_open_word) == 1 ? 0 : arrange_blank;
    text_at(left, baseline, st_read_pointer(atari_mem + st_blank_line_ptr + offset));
}

/* 0x12634E draw_editor_row_with_background */
short draw_editor_row_with_background(short left, short baseline)
{
    row_background(left, baseline);
    return draw_event_line(left, baseline);
}
