/* Import Standard MIDI File tracks. Delta times accumulate in source
   units before conversion to Creator ticks. A status byte stays in
   effect for subsequent channel messages with running status. */
#include "song_files.h"

/* empty_object is init_object's "pattern is an object" marker. The meta_text ... meter values are SMF
   meta event types; creator_meta with text_code, lyric_code and tempo_code is Creator's own pseudo event.
   Only the first meta_limit bytes of a meta event are kept. */
enum {
    empty_object = -99, reload_driver = -999, read_driver = 16, normal_rate = 192, double_rate = 384,
    track_port = 16, status_bit = 128, sysex = 0xf0, escape = 0xf7, meta = 0xff,
    meta_text = 1, copyright_text = 2, track_name = 3, lyrics = 5, marker = 6, cue = 7,
    channel_prefix = 32, track_end = 47, set_tempo = 81, meter = 88,
    meta_limit = 500, creator_meta = 0x70, text_code = 60, lyric_code = 61,
    tempo_code = 1, text_prefix = 0x40, text_tag = 0x4c, min_bpm = 25, max_bpm = 250,
    high_shift = 16, middle_shift = 8, microseconds_per_minute = 60000000, tempo_units = 10000
};

/* 0x12D2D6 load_midi_file */
void load_midi_file(void)
{
    long name = file_address(atari_mem + st_step_table_byte);
    short file = open_read_file(atari_mem + st_midi_mask_text, file_path_buffer(), name);
    if (file < 0)
        return;
    st_put_word(st_import_signature_word, 1);
    st_put_word(st_import_tempo_word, 1);
    st_put_word(st_midi_file_division_word, normal_rate);
    st_put_word(st_midi_import_object_word, object_number(0, st_word(st_selected_pattern_word)));
    init_object(empty_object, 1, 0);
    init_object(empty_object, 0, 0);
    while (read_midi_chunk()) {
    }
    Fclose(file);
    reserve_screen_buffer(show_arrow_mouse(), 0, 0);
    set_decoded(st_move_depth_ptr, 0);
    update_signature_object(1);
    set_tempo_from_header();
    set_decoded(st_relocate_ptr, relocation_mask);
}

/* The first tempo goes into the song header, later ones become tempo events; 25 to 250 BPM. */
static void import_tempo(const unsigned char *data)
{
    long period = (long)((uint32_t)data[0] << high_shift | (uint32_t)data[1] << middle_shift | data[2]);
    if (!period)
        return;
    short bpm = (short)pc_ldiv(microseconds_per_minute, period);
    if (bpm < min_bpm)
        bpm = min_bpm;
    if (bpm > max_bpm)
        bpm = max_bpm;
    if (st_word(st_import_tempo_word)) {
        st_put_word(st_import_tempo_word, 0);
        song_header_set(tempo_offset, bpm * tempo_units);
    } else {
        set_decoded(st_status_ptr, creator_meta);
        set_decoded(st_note_ptr, tempo_code);
        write_extended_event_value(bpm);
        svc_2B();
    }
}

static void extension_word(int index, int value)
{
    be_write16(st_cell_pointer(st_status_ptr) + index * 2, (uint16_t)value);
}

/* The first text of a track names it (8 characters). Later texts, and a first text longer than 8
   characters, become a Creator text or lyric event followed by extension records of record_size
   characters. Later track names are dropped. */
static void import_text(short type, const unsigned char *data, long length)
{
    if (st_word(st_midi_chunk_state_word)) {
        st_put_word(st_midi_chunk_state_word, 0);
        unsigned char *name = atari_mem + st_recorded_name_byte;
        memset(name, 0, name_width + 1);
        memcpy(name, data, length < name_width ? (size_t)length : name_width);
        if (length <= name_width)
            return;
    } else if (type == track_name) {
        return;
    }
    set_decoded(st_flags_ptr, 0);
    set_decoded(st_status_ptr, creator_meta);
    set_decoded(st_note_ptr, type == lyrics ? lyric_code : text_code);
    set_decoded(st_velocity_ptr, 0);
    svc_2B();
    set_decoded(st_status_ptr, text_prefix);
    set_decoded(st_note_ptr, text_tag);
    for (int index = 2; index <= record_size; ++index)
        extension_word(index, 0);
    set_decoded(st_flags_ptr, record_size);
    svc_2B();
    for (long offset = 0; offset < length; offset += record_size) {
        short used = 0;
        while (used < record_size && offset + used < length) {
            extension_word(used, (int8_t)data[offset + used]);
            ++used;
        }
        set_decoded(st_flags_ptr, used);
        svc_2B();
    }
    set_decoded(st_flags_ptr, 0);
}

static bool import_meta(long *remaining)
{
    short type = read_file_buffered(0);
    --*remaining;
    uint32_t count = 0;
    if (type < 0 || !midi_read_length(remaining, &count) || count > (uint32_t)*remaining)
        return false;
    unsigned char *data = atari_mem + st_transform_work_long;
    long kept = count < meta_limit ? (long)count : meta_limit;
    if (!read_file_bytes(kept, data) || !skip_file_bytes((long)count - kept))
        return false;
    *remaining -= (long)count;
    switch (type) {
    case channel_prefix:
        if (kept)
            track_parameter_set(channel_parameter, 1, (short)((int8_t)data[0] + 1));
        break;
    case track_name:
    case meta_text:
    case copyright_text:
    case lyrics:
    case marker:
    case cue:
        import_text(type, data, kept);
        break;
    case track_end:
        *remaining = 0;
        break;
    case set_tempo:
        if (kept >= 3)
            import_tempo(data);
        break;
    case meter:
        if (kept >= 2 && st_word(st_import_signature_word)) {
            st_put_word(st_import_signature_word, 0);
            song_header_set(beats_offset, data[0] ? data[0] : 4);
            /* Denominator powers 3 (eighths) and 4 (sixteenths) map to unit indices 2 and 4; others to 0. */
            song_header_set(unit_offset, data[1] == 3 ? 2 : data[1] == 4 ? 4 : 0);
        }
        break;
    default:
        break;
    }
    return true;
}

static bool import_sysex(short status, long *remaining)
{
    uint32_t count = 0;
    if (!midi_read_length(remaining, &count) || count > (uint32_t)*remaining)
        return false;
    *remaining -= (long)count;
    if (status == escape || count <= 2)
        return skip_file_bytes((long)count) != 0;
    unsigned char head[2];
    if (!read_file_bytes(2, head))
        return false;
    set_decoded(st_note_ptr, head[0]);
    set_decoded(st_velocity_ptr, head[1]);
    svc_2B();
    short used = 0;
    for (uint32_t index = 2; index < count; ++index) {
        short value = read_file_buffered(0);
        if (value < 0)
            return false;
        extension_word(used, value);
        if (value < status_bit)
            ++used;
        if (used == record_size || index + 1 == count || value >= status_bit) {
            set_decoded(st_flags_ptr, used);
            if (used)
                svc_2B();
            used = 0;
        }
    }
    set_decoded(st_flags_ptr, 0);
    return true;
}

/* Reads one event. A data byte first means running status: the previous status (with *width data
   bytes) is reused. */
static bool import_event(long *remaining, int *width)
{
    while (*remaining > 0) {
        short value = read_file_buffered(0);
        --*remaining;
        if (value < 0)
            return false;
        if (value < status_bit) {
            set_decoded(st_note_ptr, value);
            if (*width == 2) {
                if (!*remaining)
                    return false;
                short velocity = read_file_buffered(0);
                if (velocity < 0)
                    return false;
                --*remaining;
                set_decoded(st_velocity_ptr, velocity);
            }
            svc_2B();
            return true;
        }
        if (value == meta)
            return *remaining > 0 && import_meta(remaining);
        set_decoded(st_flags_ptr, 0);
        set_decoded(st_status_ptr, value);
        if (value == sysex || value == escape)
            return import_sysex(value, remaining);
        *width = atari_mem[st_midi_data_byte_counts_byte + (value >> 4) - first_channel_index];
    }
    return false;
}

/* 0x12D50A load_midi_file_data */
void load_midi_file_data(long remaining)
{
    int rate = decoded(st_double_rate_ptr) ? double_rate : normal_rate;
    uint32_t division = (uint32_t)st_word(st_midi_file_division_word);
    if (!division)
        division = normal_rate;
    if (remaining == reload_driver) {
        atari_mem[st_import_value_byte] = (unsigned char)driver_command(read_driver);
        return;
    }
    set_decoded(st_status_ptr, status_bit);
    set_decoded(st_port_ptr, track_port);
    set_position(first_bar);
    uint32_t elapsed = 0;
    int width = 2;
    while (remaining > 0) {
        uint32_t delta = 0;
        if (!midi_read_length(&remaining, &delta))
            break;
        elapsed += delta;
        uint32_t tick = pc_uldiv(pc_ulmul(elapsed, (uint32_t)rate), division);
        set_position((long)(tick + first_bar));
        set_decoded(st_flags_ptr, 0);
        if (!import_event(&remaining, &width))
            break;
    }
    if (remaining)
        alert_from_text(1, atari_mem + st_file_key_o4_byte);
}
