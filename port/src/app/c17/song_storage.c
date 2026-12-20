/* The active song can be replaced while stopped. During playback a
   second copy waits above the event pool until the user or loader
   requests the change. */
#include "song_files.h"

/* metadata_field: song header field that receives the program version word.
   version_offset, key_offset: version word and key long in the block at st_desk_source_ptr.
   spare_bytes: gap left above the end of the event pool for a song loaded during playback.
   request_byte, request_mask: byte of the loader's song change request whose upper seven bits give the mode.
   play_button: main page Play button (0x3b in main_buttons.h).
   short_song: a damaged file shorter than this leaves no usable song, so a new one is made. */
enum {
    metadata_field = 2, version_offset = 6, key_offset = 8, spare_bytes = 60,
    request_byte = 4, request_mask = 0xfe, play_button = 59, short_song = 0x1da4
};

/* 0x114C1A save_song_command */
void save_song_command(void)
{
    save_song(song_header_set(0, file_new_song_key), 0);
}

/* 0x114A86 save_song */
void save_song(short result, short last)
{
    for (short object = 0; object < file_object_limit; ++object) {
        result = (short)repair_object_header(object);
        last = object;
    }
    renew_song_and_wait_for_header(result, last);
    file_result_passthrough(0);
    unsigned char *name = atari_mem + st_song_name_byte;
    void *path = file_path_buffer();
    save_page_screen();
    do {
        if (select_file(song_mask(), path, file_address(name)))
            return;
    } while (set_file_extension(name, song_mask() + mask_prefix));
    long end = svc_15(file_object_end, 1);
    long size = end - file_address(file_song_data());
    song_header_set(metadata_field, (short)be_read16(st_cell_pointer(st_desk_source_ptr) + version_offset));
    song_header_set(file_key_offset, (long)be_read32(st_cell_pointer(st_desk_source_ptr) + key_offset));
    if (size < 0 || check_disk_space(size, path) || backup_existing_file(path, name))
        return;
    show_busy_mouse();
    long written = write_whole_file(size, path, name, file_address(file_song_data()));
    show_arrow_mouse();
    if (written == size)
        show_disk_free(path);
}

/* 0x114C2E select_song_file */
long select_song_file(void)
{
    file_screen_if_needed();
    void *path = file_path_buffer();
    void *name = atari_mem + st_song_name_byte;
    if (select_file(song_mask(), path, file_address(name)))
        return -1;
    long size = file_size(path, name);
    if (size < 0) {
        alert_from_text(1, atari_mem + st_file_key_b3_byte);
        return -1;
    }
    renew_song_and_wait_for_header((short)size, -1);
    return size;
}

/* The first header long must equal the song key derived from the stored file key. */
static bool valid_header(void)
{
    short key = check_song_key(song_header_get(file_key_offset));
    long expected = (short)(key + file_new_song_key - 1);
    return song_header_get(0) == expected && check_song_key(song_header_get(file_key_offset));
}

static bool fits_song(long size)
{
    long base = file_address(file_song_data());
    return size >= 0 && size <= LONG_MAX - base && !check_song_memory_limit(base + size);
}

static void show_progress(enum st_cell message)
{
    update_file_menu_texts(file_banner, file_address(find_text(atari_mem + message)));
}

/* Mode 0 asks the user for a file; other modes reload the current song name
   from the current path, which is only done during playback. Returns the size or -1. */
static long choose_song(short mode, bool playing)
{
    if (!mode) {
        long size = select_song_file();
        if (size >= 0)
            st_put_word(st_load_pending_word, 1);
        return size;
    }
    if (!playing)
        return -1;
    show_progress(st_file_key_bf_byte);
    build_current_path(file_path_buffer(), atari_mem + st_any_file_text);
    long size = file_size(file_path_buffer(), atari_mem + st_song_name_byte);
    if (size < 0)
        alert_from_text(1, atari_mem + st_file_key_b3_byte);
    return size;
}

/* Decide whether the song loaded during playback replaces the active one. Mode 0
   asks with an alert; other modes wait until the loader posts a song request,
   which also sets the new mode. The answer is kept in the mouse button word;
   2 (second alert button, or a loader request) means change. */
static bool confirm_change(short *mode)
{
    if (!*mode) {
        st_put_word(st_mouse_buttons_word, alert_from_text(2, atari_mem + st_file_key_bi_byte));
    } else {
        show_progress(st_file_key_bh_byte);
        do {
            unsigned char *request = st_read_pointer(st_cell_pointer(st_song_request_ptr));
            if (request) {
                *mode = (short)((request[request_byte] & request_mask) + 1);
                be_write32(st_cell_pointer(st_song_request_ptr), 0);
                st_put_word(st_mouse_buttons_word, 2);
            } else {
                st_put_word(st_mouse_buttons_word, 1);
                update_screen();
                poll_return_key();
            }
        } while (!st_word(st_mouse_buttons_word));
    }
    return st_word(st_mouse_buttons_word) == 2;
}

/* Make the newly read song active: reset the position, check that the read size
   matches the object directory, then start it according to mode (0 marks a song
   load, 1 points the cursor at the arrangement, 2 and above also press Play). */
static void activate_song(short mode, long read)
{
    set_decoded(st_relocate_ptr, file_lock);
    be_write32(st_cell_pointer(st_song_position_ptr), first_bar);
    set_decoded(st_relocate_ptr, file_loaded);
    refresh_record_header();
    set_decoded(st_move_depth_ptr, 0);
    long end = svc_15(file_object_end, 1);
    if (read != end - file_address(file_song_data()) && track_parameter_get(2, 0) == file_header_size) {
        show_song_load_error();
        if (read < short_song)
            new_song();
        return;
    }
    renew_song_and_wait_for_header(init_song_parameters(), 0);
    compare_song_settings_block();
    if (!mode) {
        st_put_word(st_loading_song_word, 1);
    } else {
        st_put_long(st_object_events_ptr, svc_15(object_header, arrange_object));
        st_set_cursor((uint32_t)st_long(st_object_events_ptr));
        if (mode > 1)
            main_button_command(play_button);
    }
    check_track_data(arrange_object, 1);
    st_set_cursor((uint32_t)st_long(st_object_events_ptr));
    check_arrange_data(0);
}

/* 0x114CD0 load_song_command */
void load_song_command(short mode)
{
    bool playing = decoded(st_run_ptr) != 0;
    long size = choose_song(mode, playing);
    if (!fits_song(size))
        return;
    long destination = file_address(file_song_data());
    if (playing) {
        /* Read into free memory above the event pool so playback continues. */
        st_put_word(st_event_keys_word, 0);
        destination = (long)be_read32(st_cell_pointer(st_events_end_ptr)) + spare_bytes;
        long limit = (long)be_read32(st_cell_pointer(st_limit_ptr));
        if (destination >= limit || size >= limit - destination) {
            alert_from_text(1, atari_mem + st_file_key_bg_byte);
            return;
        }
    }
    load_settings_block();
    show_busy_mouse();
    set_decoded(st_move_depth_ptr, 1);
    if (!playing)
        set_decoded(st_relocate_ptr, file_lock);
    long read = read_file_part(0, size, file_path_buffer(), atari_mem + st_song_name_byte, destination);
    show_arrow_mouse();
    if (read == -1) {
        alert_from_text(1, atari_mem + st_file_key_b4_byte);
        if (!playing)
            new_song();
        set_decoded(st_relocate_ptr, relocation_mask);
        set_decoded(st_move_depth_ptr, 0);
        return;
    }
    if (playing) {
        if (!confirm_change(&mode)) {
            set_decoded(st_move_depth_ptr, 0);
            return;
        }
        st_put_word(st_mouse_buttons_word, 1);
        stop_before_file_operation();
        memmove(file_song_data(), st_pointer((uint32_t)destination), (size_t)read);
        read_mouse();
        if (st_word(st_mouse_buttons_word) == 2) {
            activate_song(mode, read);
            return;
        }
    }
    if (valid_header()) {
        activate_song(mode, read);
        return;
    }
    new_song();
    set_decoded(st_relocate_ptr, file_loaded);
    set_decoded(st_move_depth_ptr, 0);
    alert_from_text(1, atari_mem + st_file_key_bj_byte);
}

/* 0x115006 load_autoload_song */
void load_autoload_song(void)
{
    void *path = file_path_buffer();
    void *name = atari_mem + st_autoload_text;
    build_current_path(path, atari_mem + st_any_file_text);
    load_settings_block();
    if (decoded(st_run_ptr))
        return;
    long size = file_size(path, name);
    if (!fits_song(size))
        return;
    renew_song_and_wait_for_header(0, 0);
    set_decoded(st_move_depth_ptr, 1);
    set_decoded(st_relocate_ptr, file_lock);
    long read = read_file_part(0, size, path, name, file_address(file_song_data()));
    if (read == -1) {
        alert_from_text(1, atari_mem + st_file_key_b4_byte);
        new_song();
    } else if (!valid_header()) {
        new_song();
    } else {
        long end = svc_15(file_object_end, 1);
        if (read != end - file_address(file_song_data())) {
            show_song_load_error();
            new_song();
        }
        set_decoded(st_relocate_ptr, relocation_mask);
        refresh_record_header();
        short result = init_song_parameters();
        set_decoded(st_relocate_ptr, relocation_mask);
        renew_song_and_wait_for_header(result, 0);
        set_decoded(st_move_depth_ptr, 0);
        st_put_word(st_loading_song_word, 1);
        return;
    }
    set_decoded(st_relocate_ptr, relocation_mask);
    set_decoded(st_move_depth_ptr, 0);
}
