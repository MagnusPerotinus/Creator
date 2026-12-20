/* Column editing keeps the loader cursor separate from the decoded
   fields. A release search needs the old channel and pitch. */
#include "creator_c.h"
#include "services.h"
#include "editor_rows.h"

enum {
    /* Change codes passed to notify_editors */
    position_changed = 5,
    pseudo_changed = 7,
    velocity_changed = 8,
    extension_changed = 15,
    control_changed = 16,
    channel_changed = 25,
    char_width = 8,
    extension_margin = 80,
    text_offset = 88,
    drop_margin = 64,
    list_rows = 16,          /* rows of the event list (list_row_at_mouse) an event can be dropped on */
    length_column = 5,       /* event columns: 0 position, 1 status, 2 channel, 3 pitch, 4 value, 5 length */
    large_step = 10,         /* step of a fast change; on a note's pitch it becomes an octave */
    octave = 12,
    hundredths = 100,
    /* Event statuses (byte 1, bits 4-7) */
    loop_event = 0x40,       /* marker events; data 1 = 0 is a loop */
    split_value = 0x60,      /* hardware events: value has one more low bit in the status nibble */
    poly_pressure = 0xa0,
    status_step = 16,        /* status / 16 is the number shown in the status column */
    /* Pseudo event numbers (data 1 of status 0x70) */
    channel_command = 55,
    first_channel_event = 5,
    last_short_event = 12,
    channel_event_limit = 20,
    text_event = 60,
    alternate_text = 61,
    value_center = 128,      /* pseudo event 2 stores its signed value offset by this */
    first_bar = 7680,        /* song position of bar 1 */
    typed = 0x7a7,           /* step code: set an absolute value (typed in, or passed in) instead of stepping */
    signature_track = 15,    /* object number of the signature list */
    pseudo = 0x70,
    controller = 0xb0,
    bend = 0xe0,
    system_event = 0xf0,
    channel_mask = 15,
    /* 14-byte field records for change_field_value (layout in field_edit.h) */
    velocity_field = 0x3216a,   /* 1..127 */
    centered_field = 0x32178,   /* -127..127 */
    hundredths_field = 0x32194, /* tempo in hundredths, format tempo_digits (0xa4) */
    pitch_field = 0x321cc,      /* 0..127 shown as note names */
    position_field = 0x321da,   /* from -7680 (song start relative to bar 1) up to position_limit */
    status_field = 0x321f6,     /* status numbers 10..14 (0xA0-0xE0) */
    channel_field = 0x32204     /* 1..16 */
};

static short column_x(int column, enum st_cell offsets)
{
    return (short)(st_word(st_arrange_x_word) + be_read16(atari_mem + offsets + column * 2));
}

static short current_y(void)
{
    return row_baseline(st_word(st_cursor_row_word));
}

static long number(long value, short step, int descriptor, short field_x, short baseline)
{
    return change_field_value(value, step, (long)st_address(atari_mem + descriptor), field_x, baseline, 0, 0, 0, 0, 0);
}

/* Decode the note off of the note at the cursor. Its address is cached in st_cached_release_long
   (st_cached_word = 1) so later steps of the same edit find it again. False when the note has none. */
static bool select_release(void)
{
    if (!st_word(st_cached_word)) {
        if (!svc_1D())
            return false;
        st_put_long(st_cached_release_long, (long)st_cursor_value());
        st_put_word(st_cached_word, 1);
    }
    decode_at((uint32_t)st_long(st_cached_release_long));
    return true;
}

/* 0x10F1BE change_note_and_matching_off */
void change_note_and_matching_off(short note)
{
    short original = decoded(st_note_ptr);
    set_decoded(st_note_ptr, note);
    st_run_cursor(st_encode_callback);
    if (!starts_note())
        return;

    uint32_t attack = st_cursor_value();
    set_decoded(st_note_ptr, original);
    if (select_release()) {
        set_decoded(st_note_ptr, note);
        st_run_cursor(st_encode_callback);
        refresh_matching_note_off(st_long(st_cached_release_long));
    }
    decode_at(attack);
    st_put_word(st_prior_note_word, original);
    notify_editors(2);
}

/* 0x10D83C set_cursor_event_value */
void set_cursor_event_value(short status, short note, short velocity)
{
    st_run_cursor(st_decode_callback);
    if ((position() >= tick_mask && !decoded(st_flags_ptr))
        || ((decoded(st_status_ptr) ^ status) & status_mask) || ends_note() || (starts_note() && !velocity))
        return;

    open_object_in_editor(-1);
    if (st_word(st_event_column_word) != 3)
        set_decoded(st_velocity_ptr, velocity);
    st_run_cursor(st_encode_callback);
    if (st_word(st_event_column_word) != 4)
        change_note_and_matching_off(note);
    draw_cursor_event_value(1);
}

static bool same_key(short pitch, short channel)
{
    return !decoded(st_flags_ptr) && decoded(st_note_ptr) == pitch
           && (decoded(st_status_ptr) & channel_mask) == channel;
}

/* In the matrix, keep the note within the surrounding events for its
   own key and channel. Move the two ends by the same amount. */
static long limit_movement(uint32_t attack, long start, long target, short pitch, short channel)
{
    if (target <= start) {
        st_set_cursor(attack);
        while (!cursor_back_one() && position() > target) {
            int type = decoded(st_status_ptr) & status_mask;
            if ((type == note_on || type == note_off) && same_key(pitch, channel))
                return position();
        }
    } else {
        long end = position();
        while (!next_event() && position() < end + (target - start)) {
            if ((decoded(st_status_ptr) & status_mask) == note_on && same_key(pitch, channel))
                return start + (position() - end);
        }
    }
    return target;
}

/* 0x10EEC8 edit_event_position */
void edit_event_position(short step, long tick)
{
    if (decoded(st_flags_ptr) || ends_note())
        return;
    uint32_t attack = st_cursor_value();
    long start = position();
    st_put_word(st_cached_word, 0);
    if (step == typed)
        step = 0;
    else
        tick = start;
    short field_x = column_x(st_word(st_event_column_word), st_length_x_word);
    short baseline = current_y();
    long target = number(tick - first_bar, step, position_field, field_x, baseline) + first_bar;
    bool tail = st_word(st_move_tail_word) != 0;
    if (starts_note() && !tail) {
        short channel = (short)(decoded(st_status_ptr) & channel_mask);
        short pitch = decoded(st_note_ptr);
        if (select_release() && st_word(st_matrix_inhibit_word)) {
            long limited = limit_movement(attack, start, target, pitch, channel);
            if (limited != target) {
                target = limited;
                number(target - first_bar, 0, position_field, field_x, baseline);
            }
        }
    }
    decode_at(attack);
    long delta = target - position();
    st_put_word(st_step_pending_word, 1);
    st_put_long(st_cursor_tick_long, target);
    if (!tail)
        set_position(target);
    set_decoded(st_port_ptr, neutral_port);
    st_run_cursor(st_encode_callback);
    if (st_word(st_cached_word)) {
        decode_at((uint32_t)st_long(st_cached_release_long));
        set_position(position() + delta);
        set_decoded(st_port_ptr, neutral_port);
        st_run_cursor(st_encode_callback);
        st_set_cursor(attack);
    }
    if (tail) {
        svc_26(delta);
        st_set_cursor(attack);
    }
    if (st_word(st_working_object_word) == signature_track) {
        /* A signature's continuation record carries the position too: keep it in step. */
        unsigned char *next = st_pointer(attack + record_size);
        if (*next & continuation)
            be_write32(next, (be_read32(next) & ~(uint32_t)tick_mask) | (uint32_t)target);
    }
    long sorted = svc_1E(st_cell_pointer(st_object_events_ptr));
    /* A nonzero low byte from the sort means events changed places: redraw the whole list. */
    if (!(sorted & UINT8_MAX) && !tail) {
        refresh_event_graphic();
        if (st_word(st_cached_word))
            refresh_matching_note_off(st_long(st_cached_release_long));
        notify_editors(position_changed);
    } else {
        redraw_editor();
        st_put_word(st_cached_word, 0);
    }
}

static short initial_value(short *step, short value)
{
    if (*step != typed)
        return value;
    *step = 0;
    return (short)st_long(st_typed_long);
}

static void change_channel(int type, short step, short field_x, short baseline)
{
    if (ends_note())
        return;
    short pitch = decoded(st_note_ptr);
    short original = decoded(st_status_ptr);
    /* A marker event with both data bytes set toggles bit 0 of its status instead of a channel. */
    if (type == loop_event && pitch && decoded(st_velocity_ptr)) {
        set_decoded(st_status_ptr, original ^ 1);
        st_run_cursor(st_encode_callback);
        draw_event_line(st_word(st_arrange_x_word), current_y());
        invert_event_column();
        return;
    }
    if (type < pseudo || type > bend)
        return;
    bool channel_event = pitch == channel_command || pitch == text_event || pitch == alternate_text
                         || (pitch >= first_channel_event && pitch < channel_event_limit);
    if (type == pseudo && !channel_event)
        return;

    uint32_t attack = st_cursor_value();
    short value = initial_value(&step, (short)((original & channel_mask) + 1));
    short channel = (short)(number(value, step, channel_field, field_x, baseline) - 1);
    set_decoded(st_status_ptr, type | channel);
    st_run_cursor(st_encode_callback);
    if (type == note_on && decoded(st_velocity_ptr)) {
        set_decoded(st_status_ptr, original);
        if (!select_release())
            return;
        set_decoded(st_status_ptr, (decoded(st_status_ptr) & status_mask) | channel);
        st_run_cursor(st_encode_callback);
        refresh_matching_note_off(st_long(st_cached_release_long));
        st_set_cursor(attack);
    }
    notify_editors(channel_changed);
}

/* Edit one data word of an extension line (decoded flags word nonzero). A double click with Shift held
   stores the column in the flags word, or deletes the event on column 0; a column at or past the flags word
   stores column + 1 there. */
static void change_extension(short column, short step)
{
    if (column < 0 || column >= record_size)
        return;
    if (is_continuation_event()) {
        st_put_word(st_event_keys_word, 1);
        insert_text_event();
        next_event();
        next_event();
        return;
    }
    if (st_word(st_clicks_word) == 2 && (st_word(st_event_keys_word) & 3)) {
        if (!column) {
            remove_cursor_event(1);
            return;
        }
        set_decoded(st_flags_ptr, column);
    } else if (column >= decoded(st_flags_ptr)) {
        set_decoded(st_flags_ptr, column + 1);
    } else {
        unsigned char *field = st_cell_pointer(st_status_ptr) + column * 2;
        short value = initial_value(&step, (short)(be_read16(field) & maximum_velocity));
        int descriptor = st_word(st_alternate_mode_word) ? st_alternate_field_long : st_value_field_long;
        short field_x = column_x(column, st_extension_x_word);
        char text[2] = {(char)number(value, step, descriptor, field_x, current_y()), 0};
        be_write16(field, (uint16_t)(short)text[0]);
        st_run_cursor(st_encode_callback);
        short left = (short)(column_x(0, st_extension_x_word) + column * char_width - extension_margin);
        draw_text_fast(left, current_y(), text);
        notify_editors(extension_changed);
        return;
    }
    st_run_cursor(st_encode_callback);
    draw_cursor_event_line();
    invert_event_column();
}

/* An event row dragged by its status: dropped on the list area it goes to that list row, dropped outside the
   editor it is deleted, otherwise a new event of that status is inserted at the row under the mouse. */
static void drop_event(int type)
{
    short row = mouse_in_list_area() ? list_row_at_mouse() : -1;
    if (row >= 0 && row < list_rows) {
        assign_event_to_list_row(row);
        return;
    }
    short left = st_word(st_arrange_x_word);
    short mouse = st_word(st_mouse_x_word);
    if (mouse > (short)(left + st_word(st_editor_chars_word) * char_width) || mouse < (short)(left - drop_margin)) {
        remove_cursor_event(1);
        return;
    }
    event_type_defaults(1);
    uint32_t source = st_cursor_value();
    if (arrange_row_at_mouse() > 0) {
        long target = position();
        decode_at(source);
        set_position(target);
    }
    insert_event_after((short)type);
}

static void change_status(int type, short step, short field_x, short baseline)
{
    if (step == typed)
        return;
    short left = st_word(st_arrange_x_word);
    if (st_word(st_clicks_word) < 2
        && drag_list_item(left, baseline, (short)(st_word(st_editor_chars_word) * char_width - 2 * drop_margin),
                          atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word, st_word(st_font_height_word))) {
        drop_event(type);
        return;
    }
    if (type < note_off || type >= system_event)
        return;
    short channel = (short)(decoded(st_status_ptr) & channel_mask);
    /* A double click cycles 0xA0..0xE0 round, or switches a release between note on with velocity 0
       and note off. */
    if (st_word(st_clicks_word) == 2) {
        if (type >= poly_pressure) {
            type = type == bend ? poly_pressure : type + status_step;
            set_decoded(st_status_ptr, type | channel);
        } else if (type == note_on && !decoded(st_velocity_ptr)) {
            set_decoded(st_status_ptr, note_off | channel);
            set_decoded(st_velocity_ptr, velocity_center);
        } else if (type == note_off) {
            set_decoded(st_status_ptr, note_on | channel);
            set_decoded(st_velocity_ptr, 0);
        }
        st_run_cursor(st_encode_callback);
    }
    if ((st_word(st_event_keys_word) & 4) && type > note_on) { /* Control held: step the status number */
        short selected = (short)number(type / status_step, 1, status_field, field_x, baseline);
        set_decoded(st_status_ptr, channel | (selected * status_step));
        st_run_cursor(st_encode_callback);
    }
    st_put_word(st_clicks_word, 1);
    enable_boxed_text();
    draw_parameter_field(decoded(st_status_ptr) >> 4, st_word(st_field_width_word), field_x, baseline, 0, 0);
    disable_boxed_text();
    draw_event_line(left, baseline);
    invert_event_column();
}

static void change_pitch(int type, short step, short field_x, short baseline)
{
    if (ends_note())
        return;
    short value = initial_value(&step, decoded(st_note_ptr));
    int descriptor = st_value_field_long;
    field_x += char_width;
    if (st_word(st_alternate_mode_word)) {
        descriptor = st_alternate_field_long;
    } else if (type >= note_off && type <= poly_pressure) {
        descriptor = pitch_field;
        if (step == large_step || step == -large_step)
            step = step > 0 ? octave : -octave;
        if (st_word(st_mouse_x_word) < field_x)
            st_put_word(st_mouse_x_word, field_x);
    }
    change_note_and_matching_off((short)number(value, step, descriptor, field_x, baseline));
    draw_event_value_name(st_word(st_arrange_x_word), baseline);
    if (type == note_on && decoded(st_velocity_ptr))
        event_type_defaults(1);
    else if (type == pseudo || type == controller)
        notify_editors(type == pseudo ? pseudo_changed : control_changed);
}

static void change_hundredths(long value, short step, short field_x, short baseline)
{
    st_put_word(st_field_drag_word, 0);
    invert_event_column();
    value = number(value, step, hundredths_field, (short)(field_x + char_width), baseline);
    invert_event_column();
    st_put_word(st_field_drag_word, 1);
    be_write16(st_pointer(st_cursor_value() + record_size + 4), (uint16_t)pc_ldiv(value, hundredths));
    set_decoded(st_velocity_ptr, (short)pc_lmod(value, hundredths));
    st_run_cursor(st_encode_callback);
}

static void change_velocity(int type, short step, short field_x, short baseline)
{
    short pitch = decoded(st_note_ptr);
    short value = decoded(st_velocity_ptr);
    if (!value && type == note_on)
        return;
    bool extended = type == pseudo && (pitch < first_channel_event || pitch > last_short_event);
    if (step != typed && extended)
        value = read_extended_event_value();
    value = initial_value(&step, value);
    if (st_word(st_alternate_mode_word)) {
        set_decoded(st_velocity_ptr, (short)number(value, step, st_alternate_field_long, field_x, baseline));
    } else if (type == split_value) {
        long combined = (short)(value * 2) + (decoded(st_status_ptr) & 1);
        short result = (short)number(combined, step, st_wide_field_long, field_x, baseline);
        set_decoded(st_velocity_ptr, result >> 1);
        set_decoded(st_status_ptr, (decoded(st_status_ptr) & (UINT8_MAX - 1)) | (result & 1));
    } else if (extended) {
        int descriptor = st_wide_field_long;
        int offset = 0;
        if (pitch == 1) {
            long tempo = read_hundredths_extension();
            if (tempo) {
                change_hundredths(tempo, step, field_x, baseline);
                return;
            }
            descriptor = st_tempo_field_long;
        } else if (pitch == 2) {
            descriptor = centered_field;
            offset = value_center;
        } else if (pitch == 3 || pitch == 4) {
            descriptor = st_limit_field_long;
        }
        write_extended_event_value((short)(number(value - offset, step, descriptor, field_x, baseline) + offset));
    } else {
        int descriptor = type == note_on ? velocity_field : st_value_field_long;
        set_decoded(st_velocity_ptr, (short)number(value, step, descriptor, field_x, baseline));
    }
    st_run_cursor(st_encode_callback);
    draw_event_value_name(st_word(st_arrange_x_word), baseline);
    if (type == note_on && decoded(st_velocity_ptr))
        notify_editors(velocity_changed);
    else if (type == pseudo || type == controller)
        notify_editors(type == pseudo ? pseudo_changed : control_changed);
}

static void change_column(short column, int type, short step, short field_x, short baseline)
{
    switch (column) {
    case 0:
        if (step != typed)
            edit_event_position(step, st_long(st_typed_long) + first_bar);
        break;
    case 1:
        change_status(type, step, field_x, baseline);
        break;
    case 2:
        change_channel(type, step, field_x, baseline);
        break;
    case 3:
        change_pitch(type, step, field_x, baseline);
        break;
    case 4:
        change_velocity(type, step, field_x, baseline);
        break;
    case length_column: {
        long tempo = type == pseudo && decoded(st_note_ptr) == 1 ? read_hundredths_extension() : 0;
        if (tempo)
            change_hundredths(tempo, step, (short)(st_word(st_value_x_word) + st_word(st_arrange_x_word)), baseline);
        else
            edit_note_length(step, st_long(st_typed_long));
        break;
    }
    }
}

/* 0x10F272 edit_event_field */
void edit_event_field(short step)
{
    if ((int32_t)row_address(st_word(st_cursor_row_word)) <= 0)
        return;
    short column = st_word(st_event_column_word);
    short field_x = column_x(column, st_length_x_word);
    short baseline = current_y();
    open_object_in_editor(-1);
    st_run_cursor(st_decode_callback);
    const unsigned char *event = st_pointer(st_cursor_value());
    int type = be_read16(event) & packed_type_mask;
    short pitch = decoded(st_note_ptr);
    if (!type || (column && type == loop_event && !pitch && !decoded(st_velocity_ptr)))
        return;

    bool text = column && st_word(st_skip_extensions_word) && type == pseudo
                && (pitch == text_event || pitch == alternate_text) && (event[record_size] & continuation);
    if (text && column != length_column) {
        insert_text_event();
        return;
    }
    if (!text && column > 1 && st_word(st_text_filter_word)
        && (event[record_size] & continuation) && (event[2 * record_size] & continuation)) {
        st_put_word(st_event_keys_word, 1);
        insert_text_event();
        return;
    }

    hide_mouse();
    if (text) {
        change_channel(type, step, (short)(field_x + text_offset), baseline);
    } else if (decoded(st_flags_ptr)) {
        change_extension(column, step);
    } else {
        change_column(column, type, step, field_x, baseline);
        if (st_word(st_event_column_word) < length_column)
            event_type_defaults(1);
    }
    if (st_word(st_working_object_word) == signature_track) {
        update_signature_object(0);
        redraw_editor();
    } else {
        update_layout_row();
        restore_mouse_shape((short)be_read16(st_pointer(st_cursor_value())));
    }
}
