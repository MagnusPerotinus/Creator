/* Creator keeps a shared GEM path and separate DOS names for each format. */
#ifndef CREATOR_SONG_FILES_H
#define CREATOR_SONG_FILES_H
#include "song_panel.h"
#include <string.h>

enum {
    mask_prefix = 3, file_screen = 16, first_channel_index = 8, handle_bias = 10000, flush_output = 20000,
    file_object_limit = 0x650, file_tracks = 16, file_name_offset = 22,
    file_stop = 53, file_banner = 32000, channel_parameter = 3,
    file_lock = 0x100, file_loaded = 0x300, file_header_size = 44,
    file_object_end = 50, file_command_done = -20000, file_pattern_object = 4,
    file_sync_object = 5, file_settings_object = 7, file_new_song_key = 0x3b9e,
    file_key_offset = 0x3dc, file_data_start = 0x3f4
};

static inline unsigned char *file_path_buffer(void)
{
    return atari_mem + st_file_path_byte;
}

static inline unsigned char *file_song_data(void)
{
    return st_read_pointer(st_cell_pointer(st_loader_ptr));
}

static inline long file_address(const void *pointer)
{
    return (long)st_address(pointer);
}

static inline unsigned char *song_mask(void)
{
    return atari_mem + st_song_extension_text + mask_prefix;
}

static inline void file_screen_if_needed(void)
{
    if (!st_word(st_screen_flags_word)) {
        st_put_word(st_screen_flags_word, file_screen);
        save_page_screen();
    }
}

static inline void file_cursor(uint32_t address)
{
    st_set_cursor(address);
    st_run_cursor(st_decode_callback);
}

bool midi_read_length(long *remaining, uint32_t *number);

#endif
