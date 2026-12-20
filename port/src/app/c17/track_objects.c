/* Song directory repairs and the two versioned settings objects. */
#include "song_panel.h"

#include <string.h>

/* header_length: track parameter holding the object header size.
   saved_directory: song offset of a copy of directory entry 0, restored when
   object 1 lies below object 0. legacy_*: byte offsets in the data of object 6;
   byte legacy_version is 0 before the upgrade. settings_version: byte offset of
   the version byte in the settings object (7). */
enum {
    parameter_bytes = 512, header_length = 2, saved_directory = 0x1000,
    legacy_object = 6, legacy_version = 9, first_unused = 0x10a, legacy_tail = 0x16a,
    legacy_start = 0xfc, legacy_limit = 0x18e, legacy_end = 400, settings_version = 0x283b
};

static unsigned char *song_data(void)
{
    return st_read_pointer(st_cell_pointer(st_loader_ptr));
}

/* 0x100198 copy_song_parameter_block */
void copy_song_parameter_block(void *destination)
{
    const unsigned char *parameters = st_cell_pointer(st_note_names_ptr);
    unsigned char *copy = destination;
    for (int index = 0; index < parameter_bytes; ++index)
        copy[index] = parameters[index];
}

/* 0x113246 set_object_two_offset */
void set_object_two_offset(long object_address)
{
    unsigned char *song = song_data();
    be_write32(song + directory_offset + undo_object * object_slot_bytes, (uint32_t)object_address - st_address(song));
}

/* 0x114A0C repair_object_header */
long repair_object_header(short object)
{
    if (object == legacy_object || object == settings_object)
        return object - legacy_object;
    if (!object) {
        long first = svc_15(object_header, 1);
        if (first < svc_15(object_header, 0)) {
            unsigned char *song = song_data();
            be_write32(song + directory_offset, be_read32(song + saved_directory));
        }
    }
    if (track_parameter_get(header_length, object) == object_header)
        return object_header;
    track_parameter_set(header_length, object, object_header);
    return header_length; /* D0 holds the parameter number after the write. */
}

/* 0x12786E upgrade_song_object_six */
void upgrade_song_object_six(void)
{
    if (!object_has_data(legacy_object))
        return;
    unsigned char *data = st_pointer((uint32_t)svc_15(object_header, legacy_object));
    if (data[legacy_version])
        return;
    data[legacy_version] = 1;
    svc_21(data + legacy_start, data + legacy_limit);
    memset(data + first_unused, UINT8_MAX, legacy_tail - first_unused);
    memset(data + legacy_tail, 0, legacy_end - legacy_tail);
}

/* 0x129998 init_object_seven_defaults */
long init_object_seven_defaults(void)
{
    uint32_t address = (uint32_t)svc_15(object_header, settings_object);
    unsigned char *data = st_pointer(address);
    /* The version test replaces only the low byte of the address in D0. */
    if (data[settings_version])
        return (long)((address & ~(uint32_t)UINT8_MAX) | data[settings_version]);
    data[settings_version] = 2;
    /* Gaps belong to existing settings and must survive the upgrade. */
    static const struct { uint16_t offset; unsigned char value; } defaults[] = {
        {0x27b0, 1}, {0x27b1, 1}, {0x27b2, 1}, {0x27b4, 2}, {0x27b5, 2}, {0x27b6, 3},
        {0x27b7, 1}, {0x27b8, 1}, {0x2810, 1}, {0x2811, 1}, {0x2813, 1}, {0x2814, 1},
        {0x2826, 30}, {0x2827, 15}, {0x2836, 1}, {0x2837, 2}
    };
    for (size_t index = 0; index < sizeof defaults / sizeof defaults[0]; ++index)
        data[defaults[index].offset] = defaults[index].value;
    return 1;
}
