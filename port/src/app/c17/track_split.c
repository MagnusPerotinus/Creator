/* Tracks in a 32-row pattern occupy two consecutive banks of 16 objects.
   The channel in a status byte is zero-based. Dialogs and headers use 1..16. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    bank_size = 16,
    low_nibble = bank_size - 1,
    last_double_pattern = 98,
    last_pattern_number = 99,
    last_double_row = 31,
    dialog_left = 40,
    first_channel_status = 0x80,
    first_system_status = 0xf0,
    record_header_size = 44,
    channel_byte = record_size - 1,
    channel_field = 3,
    channel_bits = 0x1f,
    port_bits = 0xe0,
    name_offset = 22,
    /* The eight-byte *EXTRACT label follows the three-byte g6 alert key. */
    extract_label = st_split_occupied_byte + 3,
    first_row = 0x40,           /* added to a row, redraw_track_list_rows reselects it even if unchanged */
    editing = 0x100,            /* st_relocate_ptr values during and after an edit */
    edit_finished = 0xb00
};

/* 0x107C9A current_track_number */
short current_track_number(void)
{
    if (st_word(st_editor_open_word) == 1)
        return (short)((st_word(st_working_object_word) & low_nibble) + 1);
    return (short)(st_word(st_selected_track_word) + 1);
}

/* 0x107CBA current_pattern_number */
short current_pattern_number(void)
{
    if (st_word(st_editor_open_word) == 1)
        return (short)(st_word(st_working_object_word) / bank_size - 1);
    return st_word(st_selected_pattern_word);
}

/* 0x11CA0C first_object_in_track_bank */
short first_object_in_track_bank(short pattern_index)
{
    bool second = st_word(st_selected_track_word) >= bank_size && pattern_index <= last_double_pattern;
    return object_number(second ? bank_size : 0, pattern_index);
}

static unsigned channel_bit(short index)
{
    return be_read16(atari_mem + st_channel_bits_word + (short)(2 * index));
}

/* 0x108078 test_channel_mask_bit */
short test_channel_mask_bit(short channel_index, short mask)
{
    return (short)((channel_bit(channel_index) & (uint16_t)mask) != 0);
}

/* 0x112590 channel_mask_get */
short channel_mask_get(short channel)
{
    if (channel < bank_size)
        return test_channel_mask_bit(channel, st_word(st_channels_first_word));
    return test_channel_mask_bit((short)(channel - bank_size), st_word(st_channels_second_word));
}

/* 0x1125D0 channel_mask_set */
void channel_mask_set(short channel, short enabled)
{
    enum st_cell bank = channel < bank_size ? st_channels_first_word : st_channels_second_word;
    unsigned bit = channel_bit(channel < bank_size ? channel : (short)(channel - bank_size));
    unsigned mask = (uint16_t)st_word(bank);
    st_put_word(bank, (int)(enabled ? mask | bit : mask & ~bit));
}

/* 0x11E54C clear_track_channel
   Keep only the port bits of the channel byte. A negative object copies them
   from object 1 into object -object. */
long clear_track_channel(short object)
{
    short source = object < 0 ? 1 : object;
    short destination = object < 0 ? (short)-object : object;
    short port = (short)(track_parameter_get(channel_field, source) & port_bits);
    track_parameter_set(channel_field, destination, port);
    return channel_field; /* D0 after track_parameter_set */
}

/* 0x10B660 delete_events_of_channel
   Values below 16 are a channel and match any status on it; others match a
   whole status byte. */
void delete_events_of_channel(short object, short channel_or_status, short compact)
{
    if (object_edit_phase(1, 0, object))
        return;
    st_put_word(st_skip_extensions_word, 1);
    do {
        unsigned status = (uint16_t)decoded(st_status_ptr);
        if (channel_or_status < bank_size)
            status &= low_nibble;
        if (channel_or_status == (int)status)
            delete_note_and_off();
    } while (!check_panic_key());
    if (compact) {
        set_decoded(st_relocate_ptr, editing);
        svc_22(object);
        set_decoded(st_relocate_ptr, edit_finished);
    }
    set_decoded(st_end_notes_ptr, object);
    object_edit_phase(2, 0, object);
}

static bool matches_channel(int status, short channel)
{
    return status >= first_channel_status && status < first_system_status && (status & low_nibble) == channel;
}

/* svc_2B may refuse a write when the record buffer fills. Check the
   complete group before marking any source events. Committing also
   needs room for a new empty record object and its end marker. */
static bool channel_fits(short channel)
{
    uint32_t end = be_read32(st_cell_pointer(st_events_end_ptr));
    uint32_t limit = be_read32(st_cell_pointer(st_limit_ptr));
    uint32_t needed = 0;
    bool selected = false;
    for (const unsigned char *event = st_pointer(st_cursor_value()); ; event += record_size) {
        if (!(event[0] & continuation)) {
            if ((be_read32(event) & tick_mask) == tick_mask)
                break;
            int status = (event[1] & status_mask) | (event[channel_byte] & low_nibble);
            selected = matches_channel(status, channel);
        }
        if (selected)
            needed += record_size;
    }
    return !needed || (limit > end && limit - end >= needed + record_header_size + record_size);
}

static void collect_channel(short channel)
{
    bool selected = false;
    do {
        /* Only the head carries a channel. Compaction drops its extensions
           with it, so copy those too, but mark just the head for deletion. */
        bool head = !decoded(st_flags_ptr);
        if (head) {
            short status = decoded(st_status_ptr);
            selected = matches_channel(status, channel);
        }
        if (selected) {
            svc_2B();
            if (head)
                svc_23();
        }
    } while (!check_panic_key());
}

/* 0x107316 split_channel_to_track */
void split_channel_to_track(short source, short destination, short channel)
{
    if (check_edit_allowed())
        return;
    if (!object_has_data(source)) {
        alert_from_text(1, atari_mem + st_split_missing_byte);
        return;
    }
    if (object_has_data(destination)) {
        alert_from_text(1, atari_mem + st_split_occupied_byte);
        return;
    }
    if (check_edit_allowed())
        return;
    set_decoded(st_move_depth_ptr, 1);
    renew_song_and_wait_for_header(0, 0);
    set_decoded(st_relocate_ptr, editing);
    if (object_edit_phase(1, 0, source)) {
        set_decoded(st_move_depth_ptr, 0);
        set_decoded(st_relocate_ptr, edit_finished);
        return;
    }
    if (!channel_fits(channel)) {
        set_decoded(st_move_depth_ptr, 0);
        set_decoded(st_relocate_ptr, edit_finished);
        object_edit_phase(2, 0, source);
        alert_from_text(1, atari_mem + st_copy_full_byte);
        return;
    }
    collect_channel(channel);
    if (!svc_0B(destination)) {
        copy_object_header(source == destination ? 2 : source, destination);
        int port = track_parameter_get(channel_field, source) & port_bits;
        track_parameter_set(channel_field, destination, (short)(port + channel + 1));
        char *name = (char *)st_pointer((uint32_t)svc_15(name_offset, destination));
        pc_strcpy(name, (const char *)atari_mem + extract_label);
    }
    set_decoded(st_move_depth_ptr, 0);
    svc_22(source);
    set_decoded(st_relocate_ptr, edit_finished);
    object_edit_phase(2, 0, source);
    reapply_track_loop_length(destination);
}

/* 0x1078EA split_channel_command
   Split each MIDI channel of the selected track into the bank's track of the
   same number, skipping the source row and occupied tracks. */
void split_channel_command(void)
{
    if (check_edit_allowed())
        return;
    short source = current_object_number();
    short destination = first_object_in_track_bank(st_word(st_selected_pattern_word));
    short selected = st_word(st_selected_track_word);
    short base = selected < bank_size ? 0 : bank_size;
    if (!object_has_data(source)) {
        alert_from_text(1, atari_mem + st_split_empty_byte);
        return;
    }
    if (alert_from_text(1, atari_mem + st_split_confirm_byte) != 1)
        return;

    for (short channel = 0; channel < bank_size; ++channel, ++destination) {
        if (base + channel != selected) {
            bool occupied = object_has_data(destination) != 0;
            if (!occupied) {
                st_put_word(st_edit_interrupt_word, 0);
                split_channel_to_track(source, destination, channel);
                st_put_word(st_edit_interrupt_word, 0);
            }
            redraw_track_list_rows((short)(first_row + base + channel));
            if (occupied && alert_from_text(1, atari_mem + st_split_continue_byte) != 1)
                return;
        }
        reapply_track_loop_length(destination);
    }
}

/* 0x1079DA split_channels_to_tracks_command */
void split_channels_to_tracks_command(void)
{
    /* split_dialog: resource tree; enter: Return key result; apply: Apply button. */
    enum { split_dialog = 15, enter = -99, apply = 6, field_count = 5 };
    if (check_edit_allowed())
        return;
    short last_row = st_word(st_last_row_word);
    short last_pattern = last_row == last_double_row ? last_double_pattern : last_pattern_number;
    st_put_word(st_split_last_track_word, last_row + 1);
    st_put_word(st_target_track_limit_word, last_row + 1);
    st_put_word(st_split_last_pattern_word, last_pattern);
    st_put_word(st_target_pattern_limit_word, last_pattern);

    short track = st_word(st_selected_track_word);
    short pattern = st_word(st_selected_pattern_word);
    short channel = (short)(object_header_get(channel_field, track, pattern) & channel_bits);
    /* Big-endian dialog fields persist when the user applies several edits. */
    unsigned char fields[field_count][2];
    be_write16(fields[0], (uint16_t)(track + 1));
    be_write16(fields[1], (uint16_t)pattern);
    be_write16(fields[2], (uint16_t)(track + 1));
    be_write16(fields[3], (uint16_t)pattern);
    be_write16(fields[4], (uint16_t)(channel && channel <= bank_size ? channel : 1));
    for (;;) {
        short button = run_dialog_at(split_dialog, 0, 0, atari_mem + st_split_fields_byte, fields,
                                     (short)(st_word(st_work_x_word) + dialog_left), (short)(st_word(st_work_y_word) + 3),
                                     field_count);
        if (button != enter && button != apply)
            return;
        short source = object_number((short)(be_read16(fields[0]) - 1), (short)be_read16(fields[1]));
        short row = (short)(be_read16(fields[2]) - 1);
        short target_pattern = (short)be_read16(fields[3]);
        short destination = object_number(row, target_pattern);
        if (source == destination) {
            alert_from_text(1, atari_mem + st_split_same_byte);
            continue;
        }
        split_channel_to_track(source, destination, (short)(be_read16(fields[4]) - 1));
        st_put_word(st_selected_pattern_word, 0);
        st_put_word(st_redraw_depth_word, 1);
        change_pattern(target_pattern);
        redraw_track_list_rows(row);
    }
}
