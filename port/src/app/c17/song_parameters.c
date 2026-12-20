/* Object seven stores song-wide parameters. Older songs can contain
   an empty object, or end at either of the earlier format boundaries. */
#include "song_panel.h"
#include <string.h>

/* Offsets in object seven's data unless noted. legacy_size, current_size: object lengths of the
   two later formats (older songs are extended to them). output_e, output_f: first extended outputs
   E1 and F1 (output numbers 129 and 161). transforms: 11 transform presets of 0x50 bytes;
   first_map..last_map: five 128-byte maps initialised to identity. version: format byte (31 after
   the track flag upgrade). messages: 128 16-byte message slots, F0 .. 7F, the second half marked
   as continuing. stored_tempo: header word with whole BPM; tempo_offset holds BPM * 10000, so
   minimum_tempo is 25 BPM. track_type: type parameter value of ordinary tracks, whose bytes at
   option_offset, mode_byte, track_options and track_flags are set or upgraded here. */
enum {
    parameter_track = -99, parameter_type = -11, minimum_timing = 6,
    option_offset = 0x27, option_default = 0x21, mode_byte = 0x2a, flags_default = 0x23,
    message_start = 0xf0, message_end = 0x7f,
    parameters = 7, parameter_slot = directory_offset + parameters * object_slot_bytes,
    initial_records = 900, legacy_size = 0x1eaa, current_size = 0x39ee,
    object_overhead = object_header + record_size, pattern_slots = 100,
    directory_slots = (pattern_slots + 1) * tracks_per_pattern,
    type_offset = 2, track_type = 0x2c, track_options = 0x20, track_flags = 0x2b,
    preserve_flags = 0x40, flag_mask = 0x7f,
    stored_tempo = 6, minimum_tempo = 250000, tempo_factor = 10000,
    output_e = 0x81, output_f = 0xa1, transform_count = 11,
    transforms = 0x5e8, transform_bytes = 0x50, transform_default = 99,
    first_map = 0x958, last_map = 0xb58, map_size = 128, saved_parameters = 0xc58,
    version = 0xff, version_31 = 31, format_options = 0x1283, header_options = 0x3f4,
    timing_value = 0x1288, timing_limit = 0x128e, default_timing = 19,
    default_limit = 100, loader_settings = 0x1258, settings_size = 32,
    saved_position = 0x1278, messages = 0x1310, message_count = 128,
    message_bytes = 16, message_text = 0x1b11, text_size = 26,
    length_format = 0x41, length_left = 80, length_top = 50
};

static short report(enum st_cell message)
{
    return form_alert(1, (const char *)atari_mem + message);
}

static void default_names(void)
{
    for (short channel = 0; channel < tracks_per_pattern; ++channel) {
        copy_bytes(name_width, output_name_address((short)(output_e + channel)), atari_mem + st_unit_e_text);
        copy_bytes(name_width, output_name_address((short)(output_f + channel)), atari_mem + st_unit_f_text);
    }
    for (short pattern = 0; pattern < pattern_slots; ++pattern) {
        enum st_cell name = pattern ? st_pattern_default_text : st_pattern_stop_text;
        copy_bytes(name_width, pattern_name_address(pattern), atari_mem + name);
    }
}

/* Creates object seven with default names, transforms, maps and track options. */
static void create_parameters(bool diagnostics)
{
    if (diagnostics)
        report(st_parameter_init_text);
    svc_17(parameters);
    init_object(parameter_track, parameters, 1);
    track_parameter_set(type_offset, parameters, parameter_type);
    long block = svc_15(object_header, parameters);
    if (delete_event_block(block, initial_records)) {
        report(st_parameter_memory_text);
        return;
    }

    unsigned char *data = st_pointer(block);
    memset(data, 0, initial_records * record_size);
    default_names();
    for (int preset = 0; preset < transform_count; ++preset)
        init_transform_from_event(transform_default, data + transforms + preset * transform_bytes);
    for (int offset = first_map; offset <= last_map; offset += map_size) {
        for (int value = 0; value < map_size; ++value)
            data[offset + value] = (unsigned char)value;
    }
    copy_song_parameter_block(data + saved_parameters);
    for (short object = 2; object < directory_slots; ++object) {
        if (track_parameter_get(type_offset, object) == track_type) {
            set_object_byte(option_offset, object, option_default);
            set_object_byte(mode_byte, object, 2);
            set_object_byte(track_flags, object, flags_default);
        }
    }
}

/* Grows object seven from an older format to target bytes, zero-filling the new part. */
static void extend_parameters(unsigned char *data, long size, long target)
{
    if (size >= target)
        return;

    /* The service counts the header and the trailing event in the length. */
    unsigned char *end = data + (size - object_overhead);
    size_t extra = (size_t)(target - size);
    if ((short)svc_21(end, end + extra)) {
        report(st_parameter_abort_text);
        return;
    }

    if (target == legacy_size)
        data[version] = 1;
    memset(end, 0, extra);
    if (target == legacy_size)
        copy_bytes(text_size, data + message_text, find_text(atari_mem + st_message_key_byte));
}

static void upgrade_track_flags(unsigned char *data)
{
    data[version] = version_31;
    data[format_options] = 3;
    unsigned char *options = st_pointer(svc_14(header_options));
    options[2] = 1;
    options[3] = 3;
    for (short object = 2; object < directory_slots; ++object) {
        if (track_parameter_get(type_offset, object) != track_type)
            continue;
        if (!(*st_pointer(svc_15(track_options, object)) & preserve_flags))
            *st_pointer(svc_15(track_flags, object)) &= flag_mask;
    }
}

static void init_messages(unsigned char *data, bool diagnostics)
{
    if (data[messages]) {
        copy_counted_bytes_entry(settings_size, data + loader_settings, st_cell_pointer(st_song_settings_ptr));
        return;
    }
    if (diagnostics)
        report(st_message_init_text);
    for (int slot = 0; slot < message_count; ++slot) {
        unsigned char *message = data + messages + slot * message_bytes;
        message[0] = message_start;
        message[message_bytes - 1] = message_end;
        if (slot >= message_count / 2)
            message[message_bytes - 2] = continuation;
    }
}

/* 0x113B54 init_song_parameters
   Creates or upgrades object seven and the song format. Holding right Shift
   (st_event_keys_word == 1) shows diagnostic alerts. */
short init_song_parameters(void)
{
    upgrade_song_object_six();
    apply_sync_reference_settings();
    if (song_header_get(tempo_offset) < minimum_tempo)
        song_header_set(tempo_offset, song_header_get(stored_tempo) * tempo_factor);

    bool diagnostics = st_word(st_event_keys_word) == 1;
    long slot = song_header_get(parameter_slot);
    if (song_header_get(directory_offset) == slot)
        create_parameters(diagnostics);

    unsigned char *data = st_pointer(svc_15(object_header, parameters));
    long length = svc_3A(parameters);
    if (diagnostics) {
        draw_parameter_field(length, length_format, length_left, length_top, 0, 0);
        report(st_parameter_length_text);
    }
    extend_parameters(data, length, legacy_size);
    extend_parameters(data, svc_3A(parameters), current_size);

    if ((int8_t)data[version] < 3)
        data[version] = 3;
    if ((short)be_read16(data + timing_value) < minimum_timing) {
        be_write16(data + timing_value, default_timing);
        be_write16(data + timing_limit, default_limit);
    }
    init_list_definitions();
    init_quantize_tables();
    init_object_seven_defaults();
    if ((int8_t)data[version] < version_31)
        upgrade_track_flags(data);
    init_messages(data, diagnostics);

    /* Preserve the final conversion result when the word sum is zero. */
    uint16_t converted = 0;
    short result = 0;
    for (short object = 0; object < directory_slots; ++object) {
        result = convert_song_format(object);
        converted = (uint16_t)(converted + result);
    }
    if (converted) {
        init_export_names();
        result = report(st_song_converted_text);
    }
    uint32_t position = be_read32(data + saved_position);
    if (position)
        be_write32(st_cell_pointer(st_saved_position_ptr), position);
    return result;
}
