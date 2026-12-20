/* A pattern file packages up to sixteen tracks. Each embedded track
   starts with a marker, its index and a copy of the object header. */
#include "song_files.h"

/* Each track in a pattern file starts with an event at position 0xFFFFE (status 0, data 1 0x45, data 2 =
   track index), an extension record, then eight records (48 bytes) holding the 44-byte object header.
   track_number_offset/after_number are character positions in the "track occupied" alert text;
   extract_end is the result of finish_embedded_track_extraction when no track follows. */
enum {
    embedded_marker = 0x45, embedded_tick = 0xffffe, header_records = 8,
    edit_pattern = 0x101, track_number_offset = 15, after_number = 21,
    display_width = 4, extract_end = -2
};

/* 0x10B99E rebuild_object_for_pattern_save */
/* Append track `object` as an embedded track (marker, header copy, events) to the list written out by
   write_pattern. Returns 1 when added, 0 when object_edit_phase skips it, -1 when editing is not allowed. */
short rebuild_object_for_pattern_save(short object, short index)
{
    if (check_edit_allowed())
        return -1;
    if (object_edit_phase(edit_pattern, 0, object))
        return 0;
    long depth = st_long(st_move_depth_ptr);
    st_put_long(st_move_depth_ptr, depth + 2);
    set_decoded(st_flags_ptr, 0);
    set_position(embedded_tick);
    set_decoded(st_status_ptr, 0);
    set_decoded(st_note_ptr, embedded_marker);
    set_decoded(st_velocity_ptr, index);
    svc_2B();
    set_decoded(st_flags_ptr, 1);
    svc_2B();
    unsigned char *header = st_read_pointer(st_cell_pointer(st_events_end_ptr));
    for (int index = 0; index < header_records; ++index)
        svc_2B();
    memcpy(header, st_pointer((uint32_t)svc_15(0, object)), file_header_size);
    st_run_cursor(st_decode_callback);
    if (position() < tick_mask || decoded(st_flags_ptr)) {
        do {
            svc_2B();
        } while (!check_panic_key());
    }
    st_put_long(st_move_depth_ptr, depth);
    object_edit_phase(2, 0, object);
    return 1;
}

/* 0x1142EA load_pattern_command */
void load_pattern_command(void)
{
    svc_28(file_pattern_object);
    load_pattern(file_pattern_object, 0);
    svc_28(file_pattern_object);
}

/* An extraction result below extract_end is minus the object that could not take the track. */
static void warn_occupied(short result)
{
    if (result < 1 - file_object_limit)
        result = file_object_limit - 1;
    unsigned char track[2] = {0};
    unsigned char pattern[2] = {0};
    object_to_track_and_pattern((short)-result, track, pattern);
    char *warning = (char *)atari_mem + st_track_warning_text;
    short_to_text((short)(be_read16(track) + 1), display_width, warning + track_number_offset);
    warning[after_number] = ' ';
    form_alert(1, warning);
}

/* 0x114314 load_pattern */
void load_pattern(short object, short mode)
{
    void *name = atari_mem + st_pattern_file_name_byte;
    if (load_object_file(object, mode, name, atari_mem + st_pattern_mask_text))
        return;
    copy_bytes(name_width, pattern_name_address(st_word(st_selected_pattern_word)), name);
    pad_text_to_width(name_width, ' ', '.', pattern_name_address(st_word(st_selected_pattern_word)));
    bool empty = true;
    for (int index = 0; index < file_tracks; ++index) {
        short result = finish_embedded_track_extraction(object, -1);
        st_put_word(st_edit_interrupt_word, file_command_done);
        if (!result || result == extract_end)
            break;
        if (result > 0 || result < extract_end)
            empty = false;
        if (result < extract_end)
            warn_occupied(result);
    }
    init_song_parameters();
    if (empty)
        alert_from_text(1, atari_mem + st_file_key_bb_byte);
}

/* 0x11444A save_pattern_command */
void save_pattern_command(void)
{
    renew_object_and_end_song_move(save_pattern(), 0);
}

static short write_pattern(void *name)
{
    set_decoded(st_flags_ptr, 0);
    set_position(tick_mask);
    svc_2B();
    long start = svc_15(0, 1);
    unsigned char end[4] = {0};
    locate_object_end_after_marker(1, end);
    long size = (long)be_read32(end) - start;
    void *path = file_path_buffer();
    short result = check_disk_space(size, path);
    if (!result)
        result = backup_existing_file(path, name);
    if (result)
        return result;
    show_busy_mouse();
    long written = write_whole_file(size, path, name, start);
    renew_and_end_song_move(show_arrow_mouse(), 0);
    return written == size ? show_disk_free(path) : 0;
}

/* 0x114458 save_pattern */
short save_pattern(void)
{
    short result = check_edit_allowed();
    if (result)
        return result;
    void *name = atari_mem + st_pattern_file_name_byte;
    unsigned char *mask = atari_mem + st_pattern_mask_text;
    copy_bytes(name_width, name, pattern_name_address(st_word(st_selected_pattern_word)));
    make_dos_file_name(name, mask + mask_prefix);
    save_page_screen();
    result = select_file(mask, file_path_buffer(), file_address(name));
    if (result)
        return result;
    renew_song_and_wait_for_header(begin_song_move(set_file_extension(name, mask + mask_prefix)), 0);
    short first = (short)((st_word(st_selected_pattern_word) + 1) * file_tracks);
    int stored = 0;
    for (short index = 0; index < file_tracks; ++index) {
        short track = (short)(first + index);
        repair_object_header(track);
        set_decoded(st_move_depth_ptr, 1);
        short added = rebuild_object_for_pattern_save(track, index);
        if (added < 0)
            return added;
        stored += added;
        st_put_word(st_edit_interrupt_word, file_command_done);
    }
    if (!stored)
        return alert_from_text(1, atari_mem + st_file_key_bc_byte);
    return write_pattern(name);
}
