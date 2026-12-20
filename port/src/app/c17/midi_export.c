/* Write format 0 for one track and format 1 with a conductor track
   for multiple tracks. Patch each track length after its last event. */
#include "song_files.h"

/* The meta_* values are the leading bytes of SMF meta events (FF, type, length) written as one long or
   24-bit value; meta_lyric and meta_text get the length added. creator_meta with tempo_code, text_code
   and lyric_code are Creator's own pseudo events. The song stores BPM * 10000; divided by 1000 that is
   BPM * 10, and 600000000 / (BPM * 10) is the SMF tempo in microseconds per quarter. */
enum {
    conductor_bytes = 19, header_bytes = 6, normal_rate = 192, double_rate = 384,
    tempo_factor = 600000000, tempo_units = 10000, tempo_divisor = 1000,
    meta_signature = 0xff5804, meta_tempo = 0xff5103, meta_end = 0xff2f00,
    meta_channel = 0xff2001, meta_name = 0xff0108, meta_lyric = 0xff0500, meta_text = 0xff0100,
    creator_meta = 0x70, tempo_code = 1, text_code = 60, lyric_code = 61,
    sysex = 0xf0, sysex_end = 0xf7, channel_bits = 31, status_bits = 0xf0,
    division_count = 12, clocks_per_click = 24, thirty_seconds = 8
};

/* 0x12DA12 save_midi_file */
void save_midi_file(void)
{
    uint32_t cursor = st_cursor_value();
    short first = object_number(0, st_word(st_selected_pattern_word));
    short last = (short)(first + file_tracks - 1);
    short count = 0;
    short single = first;
    for (short track = first; track <= last; ++track) {
        if (!seek_first_event_and_test_empty(track)) {
            ++count;
            single = track;
        }
    }
    file_cursor(cursor);
    if (!count)
        return;
    short format = (short)(count > 1);
    if (!format)
        first = last = single;
    unsigned char *path = file_path_buffer();
    unsigned char *name = atari_mem + st_step_table_byte;
    unsigned char *mask = atari_mem + st_midi_mask_text;
    save_page_screen();
    do {
        if (select_file(mask, path, file_address(name)))
            return;
    } while (set_file_extension(name, mask + mask_prefix));
    if (backup_existing_file(path, name))
        return;
    short file = create_file(path, name);
    if (file < 0)
        return;
    short busy = show_busy_mouse();
    set_decoded(st_move_depth_ptr, 1);
    renew_song_and_wait_for_header(busy, 0);
    write_file_byte((short)(file + handle_bias));
    cursor = st_cursor_value();
    short error = write_midi_file_data(format, (short)(count + format), first, last);
    Fclose(file);
    if (error) {
        alert_from_text(1, atari_mem + st_file_key_o5_byte);
        delete_file(path, name);
    }
    file_cursor(cursor);
    set_decoded(st_move_depth_ptr, 0);
    show_arrow_mouse();
}

/* 0x12E000 write_midi_file_events
   Counts the data bytes in the extension records after the cursor (the length of a SysEx). */
void write_midi_file_events(void *result)
{
    uint32_t cursor = st_cursor_value();
    uint32_t count = 0;
    while (!next_event() && decoded(st_flags_ptr))
        count += (uint32_t)decoded(st_flags_ptr);
    file_cursor(cursor);
    be_write32(result, count);
}

/* Track 0 of a format 1 file: time signature and tempo from the song header. */
static void write_conductor(void)
{
    write_file_bytes(4, atari_mem + st_midi_track_text);
    write_file_long(conductor_bytes);
    write_file_long(meta_signature);
    unsigned char signature[] = {0, 0, clocks_per_click, thirty_seconds};
    signature[0] = (unsigned char)song_header_get(beats_offset);
    short division = (short)song_header_get(unit_offset);
    if (division < 0 || division >= division_count)
        division = 0;
    signature[1] = atari_mem[st_midi_event_byte_counts_byte + division];
    write_file_bytes(4, signature);
    write_file_long(meta_tempo);
    long tempo = pc_ldiv(song_header_get(tempo_offset), tempo_divisor);
    write_file_24bit(pc_ldiv(tempo_factor, tempo));
    write_file_long(meta_end);
}

static void write_text_event(short code)
{
    long tick = position();
    uint32_t cursor = st_cursor_value();
    if (!next_event() && decoded(st_flags_ptr) && !next_event()) {
        short length = read_event_text();
        if (length > maximum_velocity)
            length = maximum_velocity;
        if (length > 0) {
            set_position(tick);
            write_delta_time();
            write_file_24bit((code == lyric_code ? meta_lyric : meta_text) + length);
            for (short index = 0; index < length; ++index)
                write_file_byte(atari_mem[st_transform_work_long + index]);
        }
    }
    st_set_cursor(cursor);
}

static void write_meta_event(void)
{
    short code = decoded(st_note_ptr);
    if (code == tempo_code) {
        long tempo = read_hundredths_extension();
        if (!tempo)
            tempo = read_extended_event_value() * tempo_units;
        tempo = pc_ldiv(tempo, tempo_divisor);
        if (tempo) {
            write_delta_time();
            write_file_24bit(meta_tempo);
            write_file_24bit(pc_ldiv(tempo_factor, tempo));
        }
    } else if (code == text_code || code == lyric_code) {
        write_text_event(code);
    }
}

/* The first non-extension after a SysEx is already decoded. */
static bool write_sysex_event(void)
{
    unsigned char length[4];
    write_file_byte(sysex);
    write_midi_file_events(length);
    write_variable_length((long)be_read32(length) + 3);
    write_file_byte(decoded(st_note_ptr));
    write_file_byte(decoded(st_velocity_ptr));
    while (!next_event()) {
        short used = decoded(st_flags_ptr);
        if (!used) {
            write_file_byte(sysex_end);
            return true;
        }
        const unsigned char *data = st_cell_pointer(st_status_ptr);
        for (short index = 0; index < used && index < record_size; ++index)
            write_file_byte((short)(be_read16(data + 2 * index) & maximum_velocity));
    }
    write_file_byte(sysex_end);
    return false;
}

static void write_track_events(void)
{
    for (;;) {
        if (!decoded(st_flags_ptr)) {
            int type = decoded(st_status_ptr) & status_bits;
            if (type == creator_meta)
                write_meta_event();
            if (type >= note_off) {
                write_delta_time();
                if (type == sysex) {
                    if (write_sysex_event())
                        continue;
                } else {
                    write_file_byte(decoded(st_status_ptr));
                    write_file_byte(decoded(st_note_ptr));
                    if (atari_mem[st_midi_data_byte_counts_byte + (type >> 4) - first_channel_index] == 2)
                        write_file_byte(decoded(st_velocity_ptr));
                }
            }
        }
        if (next_event())
            break;
    }
}

static void write_track(short object)
{
    write_file_bytes(4, atari_mem + st_midi_track_text);
    long placeholder = st_long(st_file_write_cursor_ptr);
    write_file_long(0);
    short channel = (short)(track_parameter_get(channel_parameter, object) & channel_bits);
    if (channel) {
        write_file_long(meta_channel);
        write_file_byte((short)(channel - 1));
    }
    write_file_long(meta_name);
    unsigned char *name = st_pointer((uint32_t)svc_15(file_name_offset, object));
    for (int index = 0; index < name_width; ++index)
        write_file_byte(name[index]);
    st_put_long(st_midi_output_long, 0);
    write_track_events();
    write_file_long(meta_end);
    long count = st_long(st_file_write_cursor_ptr) - placeholder - 4;
    if (count >= 0) {
        unsigned char length[4];
        be_write32(length, (uint32_t)count);
        copy_counted_bytes_entry(4, length, st_pointer((uint32_t)placeholder));
    }
}

static void write_file_word(short value)
{
    unsigned char word[2];
    be_write16(word, (uint16_t)value);
    write_file_bytes(2, word);
}

/* 0x12DB80 write_midi_file_data */
short write_midi_file_data(short format, short tracks, short first, short last)
{
    write_file_bytes(4, atari_mem + st_midi_header_text);
    write_file_long(header_bytes);
    write_file_word(format);
    write_file_word(tracks);
    write_file_word(decoded(st_double_rate_ptr) ? double_rate : normal_rate);
    if (format == 1)
        write_conductor();
    for (short object = first; object <= last; ++object) {
        if (!seek_first_event_and_test_empty(object))
            write_track(object);
    }
    return write_file_byte(flush_output);
}
