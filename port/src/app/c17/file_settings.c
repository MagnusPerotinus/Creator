/* Read selected regions from the SON header and the settings object.
   The switches are inverted. A nonzero switch consumes the same bytes
   without replacing those settings. */
#include "song_files.h"

/* settings_dialog is the resource tree of the Load Settings dialog with its eleven switches; dialog_choice is
   its load button and accept_default (-99) the result when the field page ended with Return. The other
   values are byte offsets and counts in a .SON file and in the settings object (object 7): the song header
   from header_start, then at version_offset past the data start the settings version (0 = none, 1 = old,
   short tables, else full). */
enum {
    settings_offset = 0x2650, compare_size = 0x160, name_size = 128,
    settings_dialog = 22, dialog_choice = 12, accept_default = -99,
    table_offset = 20, switch_count = 11, header_start = 100, header_count = 0x280,
    table_gap = 0xb8, short_table = 0x200, full_table = 0x800, first_table = 0x1310,
    second_table = 0x1b10, presets = 0x1d10, preset_bytes = 0x100, preset_option = 6,
    header_gap = 0x138, version_offset = 255
};

/* 0x129918 load_settings_block */
void load_settings_block(void)
{
    uint32_t object = (uint32_t)svc_15(object_header, file_settings_object);
    copy_bytes(compare_size, atari_mem + st_transform_work_long, st_pointer(object + settings_offset));
}

/* 0x1134D4 read_file_skip_bytes */
void read_file_skip_bytes(char skip, short gap, short count, short offset)
{
    skip_file_bytes(gap);
    unsigned char *destination = st_cell_pointer(st_file_settings_ptr);
    for (short index = 0; index < count; ++index) {
        short byte = read_file_buffered(0);
        if (byte >= 0 && !skip)
            destination[offset + index] = (unsigned char)byte;
    }
}

/* Read the settings object's parts from the file in order. Each region: dialog switch that skips it, bytes
   to pass over first, byte count, offset in the settings object. */
static void load_regions(const char *skip, int version)
{
    struct region { short option, gap, count, offset; };
    static const struct region common[] = {
        {0, 1000, 0x100, 0x4e8}, {1, 0, 0x370, 0x5e8}, {3, 0, 0x200, 0x958},
        {4, 0, 0x300, 0xb58}, {5, 0, 0x400, 0xe58}
    };
    static const struct region extended[] = {
        {7, 0, 0x840, 0x1e10}, {8, 0, 0x1d6, 0x2650},
        {9, 0x16, 0x1e0, 0x283c}, {10, 0, 4000, 0x2a1c}
    };
    st_put_long(st_file_settings_ptr, svc_15(object_header, file_settings_object));
    for (size_t index = 0; index < sizeof common / sizeof common[0]; ++index) {
        const struct region *part = &common[index];
        read_file_skip_bytes(skip[part->option], part->gap, part->count, part->offset);
    }
    if (!version) {
        alert_from_text(1, atari_mem + st_file_key_b1_byte);
        return;
    }
    read_file_skip_bytes(skip[2], table_gap, version == 1 ? short_table : full_table, first_table);
    read_file_skip_bytes(skip[2], version == 1 ? full_table - short_table : 0, short_table, second_table);
    read_file_skip_bytes(skip[preset_option], 0, preset_bytes, presets);
    if (version == 1) {
        alert_from_text(1, atari_mem + st_file_key_b2_byte);
        return;
    }
    for (size_t index = 0; index < sizeof extended / sizeof extended[0]; ++index) {
        const struct region *part = &extended[index];
        read_file_skip_bytes(skip[part->option], part->gap, part->count, part->offset);
    }
}

/* 0x11325E load_song_settings_file */
void load_song_settings_file(void *options)
{
    char name[name_size] = {0};
    short file = open_read_file(song_mask(), file_path_buffer(), file_address(name));
    if (file < 0)
        return;
    load_settings_block();
    st_write_pointer(atari_mem + st_file_settings_ptr, file_song_data());
    read_file_skip_bytes(*(char *)options, header_start, header_count, header_start);
    skip_file_bytes(header_gap);
    unsigned char address[4];
    if (read_file_bytes(4, address)) {
        long offset = (long)be_read32(address);
        unsigned char version = 0;
        if (offset >= file_data_start && skip_file_bytes(offset - file_data_start)
            && skip_file_bytes(version_offset) && read_file_bytes(1, &version))
            load_regions(options, version);
    }
    close_read_file(file);
    compare_song_settings_block();
}

/* 0x113518 load_settings_command */
void load_settings_command(void)
{
    void *options = atari_mem + st_settings_file_buffer_byte;
    short choice = run_dialog_default(settings_dialog, 0, 0, atari_mem + st_settings_fields_words + table_offset,
                                      options, switch_count);
    if (choice == dialog_choice || choice == accept_default)
        load_song_settings_file(options);
}
