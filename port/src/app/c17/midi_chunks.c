/* Standard MIDI files use a four-byte tag and a big-endian length.
   Unknown chunks are skipped, and each track takes the next free slot. */
#include "song_panel.h"

enum {
    header_bytes = 6, tag_bytes = 4, chunk_bytes = 8, object_limit = 0x650,
    track_name = 22, unsupported_division = 0x1267
};

/* 0x12D478 read_midi_header */
void read_midi_header(long length)
{
    if (length < 0)
        return;
    unsigned char header[header_bytes] = {0};
    long count = length < header_bytes ? length : header_bytes;
    if (!read_file_bytes(count, header) || (length > count && !skip_file_bytes(length - count)))
        return;
    short division = (short)be_read16(header + 4);
    /* A negative division is SMPTE timing, which is reported as an unsupported format. */
    short format = division < 0 ? unsupported_division : (short)be_read16(header);
    st_put_word(st_midi_file_format_word, format);
    st_put_word(st_midi_file_track_count_word, be_read16(header + 2));
    st_put_word(st_midi_file_division_word, division);
    if (format == 1)
        st_put_word(st_midi_import_object_word, object_number(0, st_word(st_selected_pattern_word)));
    else if (format)
        alert_from_text(1, atari_mem + st_key_o3_byte);
}

/* 0x12D380 read_midi_chunk */
short read_midi_chunk(void)
{
    char header[chunk_bytes];
    if (!read_file_bytes(chunk_bytes, header))
        return 0;
    long length = (long)be_read32(header + tag_bytes);
    if (length < 0)
        return 0;
    if (!compare_text(tag_bytes, (char *)atari_mem + st_midi_track_text, header)) {
        if (!compare_text(tag_bytes, (char *)atari_mem + st_midi_header_text, header))
            return skip_file_bytes(length);
        read_midi_header(length);
        return 1;
    }
    short object = st_word(st_midi_import_object_word);
    while (object_has_data(object) && object < object_limit)
        st_put_word(st_midi_import_object_word, ++object);
    if (object >= object_limit)
        return 0;
    st_put_word(st_midi_chunk_state_word, 1);
    load_midi_file_data(length);
    object = st_word(st_midi_import_object_word);
    if (!svc_0B(object)) {
        const unsigned char *name = atari_mem + (st_word(st_midi_chunk_state_word) ? st_midi_file_text : st_recorded_name_byte);
        char *destination = (char *)st_pointer((uint32_t)svc_15(track_name, object));
        pc_strcpy(destination, (const char *)name);
    }
    return 1;
}
