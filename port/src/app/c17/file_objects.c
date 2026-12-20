/* Arrangements, sync references, patterns and sequences share a
   temporary object. Preserve both working headers across a load. */
#include "song_files.h"

/* invalid_link, before_directory and after_directory are load error codes left in the loader status word;
   size_parameter is the track parameter holding the header size: older files have original_size (32)
   and get added_bytes inserted to reach file_header_size. */
enum {
    object_screen = 4, invalid_link = 41, before_directory = 42, after_directory = 43,
    link_field = 20, size_parameter = 2, original_size = 32, added_bytes = 12,
    loading_x = 250, loading_y = 100, number_x = 378, number_format = 3,
    scratch_headers = file_header_size * 2, clear_parameter = 30, marker_spacing = 8
};

static void check_directory(short object)
{
    unsigned char *directory = file_song_data() + directory_offset;
    long first = (long)be_read32(directory);
    long limit = (long)be_read32(directory + object_slot_bytes);
    unsigned char *entry = directory + object * object_slot_bytes;
    if ((long)be_read32(entry) < first) {
        be_write32(entry, (uint32_t)first);
        set_decoded(st_loader_status_ptr, before_directory);
    }
    if ((long)be_read32(entry) >= limit) {
        be_write32(entry, (uint32_t)first);
        set_decoded(st_loader_status_ptr, after_directory);
    }
}

/* 0x113FC0 convert_song_format */
short convert_song_format(short object)
{
    if (object > 1)
        check_directory(object);
    short link = track_parameter_get(link_field, object);
    if (link < 0 || link >= file_object_limit) {
        if (!decoded(st_loader_status_ptr))
            set_decoded(st_loader_status_ptr, invalid_link);
        track_parameter_set(link_field, object, 0);
    }
    short size = track_parameter_get(size_parameter, object);
    if (size == file_header_size || size < 0)
        return 0;
    draw_text_fast(loading_x, loading_y, atari_mem + st_converting_text);
    draw_parameter_field(object, number_format, number_x, loading_y, 0, 0);
    if (size > file_header_size) {
        if (st_word(st_edit_interrupt_word) != -2)
            alert_from_text(1, atari_mem + st_file_key_b9_byte);
        st_put_word(st_edit_interrupt_word, -2);
        return 0;
    }
    if (size < original_size)
        size = original_size;
    track_parameter_set(size_parameter, object, file_header_size);
    unsigned char *insert = st_pointer((uint32_t)svc_15(size, object));
    svc_21(insert, insert + added_bytes);
    memset(insert, 0, added_bytes);
    init_object_header_bytes(object);
    return 1;
}

/* The file was read into object 1: end it with three end markers, bring its header up to date, let the
   loader take it as `object` (svc_0B) and restore the two working headers. */
static void finish_object(short object, uint32_t end, const unsigned char *saved)
{
    end &= ~1u;
    be_write32(st_cell_pointer(st_events_end_ptr), end);
    for (int index = 0; index < 3; ++index)
        be_write32(st_pointer(end + (uint32_t)(index * marker_spacing)), tick_mask);
    convert_song_format(1);
    track_parameter_set(clear_parameter, 1, 0);
    copy_object_header(1, 0);
    svc_0B(object);
    set_decoded(st_relocate_ptr, relocation_mask);
    set_decoded(st_move_depth_ptr, 0);
    memcpy(st_pointer((uint32_t)svc_15(0, 0)), saved, scratch_headers);
    copy_object_header(0, 1);
}

/* 0x11483E load_object_file */
short load_object_file(short object, short mode, void *name, void *mask)
{
    renew_song_and_wait_for_header(object, mode);
    unsigned char saved[scratch_headers];
    memcpy(saved, st_pointer((uint32_t)svc_15(0, 0)), sizeof saved);
    if (!st_word(st_screen_flags_word)) {
        st_put_word(st_screen_flags_word, object_screen);
        save_page_screen();
    }
    void *path = file_path_buffer();
    short cancelled = select_file(mask, path, file_address(name));
    if (st_word(st_editor_open_word) == 1 && st_word(st_screen_flags_word))
        save_page_below_menu();
    if (cancelled)
        return -1;
    long size = file_size(path, name);
    if (size < 0) {
        alert_from_text(1, atari_mem + st_file_key_b3_byte);
        return -1;
    }
    long start = svc_15(0, 1);
    if (size > LONG_MAX - start || check_song_memory_limit(start + size))
        return -1;
    show_busy_mouse();
    set_decoded(st_move_depth_ptr, 1);
    set_decoded(st_relocate_ptr, file_lock);
    long read = read_file_part(0, size, path, name, start);
    show_arrow_mouse();
    if (read != -1) {
        finish_object(object, (uint32_t)(start + size), saved);
        return 0;
    }
    renew_song_and_wait_for_header(alert_from_text(1, atari_mem + st_file_key_b4_byte), 0);
    set_decoded(st_relocate_ptr, relocation_mask);
    set_decoded(st_move_depth_ptr, 0);
    return -1;
}

/* 0x114114 load_arrange_command */
void load_arrange_command(short mode)
{
    load_object_file(arrange_object, mode, atari_mem + st_arrange_file_name_byte, atari_mem + st_arrange_mask_text);
    check_track_data(arrange_object, 0);
    st_set_cursor((uint32_t)st_long(st_object_events_ptr));
    check_arrange_data(0);
}

/* 0x1141E8 load_sync_reference */
void load_sync_reference(short mode)
{
    load_object_file(file_sync_object, mode, atari_mem + st_sync_file_name_byte, atari_mem + st_sync_mask_text);
    apply_sync_reference_settings();
}

/* 0x11481C load_sequence_command */
void load_sequence_command(short object, short mode)
{
    load_object_file(object, mode, atari_mem + st_sequence_file_name_byte, atari_mem + st_sequence_mask_text);
    check_track_data(object, 0);
}

static void save_object(short object, void *name, unsigned char *mask)
{
    void *path = file_path_buffer();
    save_page_screen();
    short cancelled = select_file(mask, path, file_address(name));
    if (object == file_sync_object && st_word(st_editor_open_word) == 1)
        save_page_below_menu();
    if (cancelled)
        return;
    unsigned char *extension = mask == atari_mem + st_sequence_mask_text
                                   ? atari_mem + st_sequence_extension_text : mask + mask_prefix;
    set_file_extension(name, extension);
    long start = svc_15(0, object);
    unsigned char end[4] = {0};
    locate_object_end_after_marker(object, end);
    long count = (long)be_read32(end) - start;
    if (check_disk_space(count, path) || backup_existing_file(path, name))
        return;
    show_busy_mouse();
    long written = write_whole_file(count, path, name, start);
    show_arrow_mouse();
    if (object == arrange_object || written == count)
        show_disk_free(path);
}

/* The historical export name is misleading. This is Save Arrange. */
/* 0x114144 load_arrange */
void load_arrange(void)
{
    save_object(arrange_object, atari_mem + st_arrange_file_name_byte, atari_mem + st_arrange_mask_text);
}

/* 0x114204 save_sync_reference */
void save_sync_reference(void)
{
    renew_song_and_wait_for_header(file_result_passthrough(0), 0);
    if (!object_has_data(file_sync_object))
        alert_from_text(1, atari_mem + st_file_key_ba_byte);
    else
        save_object(file_sync_object, atari_mem + st_sync_file_name_byte, atari_mem + st_sync_mask_text);
}

/* 0x114636 sequence_file_command */
void sequence_file_command(short object)
{
    short result = file_result_passthrough((short)repair_object_header(object));
    renew_song_and_wait_for_header(result, 0);
    if (!object_has_data(object)) {
        alert_from_text(1, atari_mem + st_file_key_bc_byte);
        return;
    }
    char *name = (char *)atari_mem + st_sequence_file_name_byte;
    if (*st_pointer((uint32_t)svc_15(file_name_offset, object)) != '*') {
        pc_strcpy(name, (const char *)st_pointer((uint32_t)svc_15(file_name_offset, object)));
        make_dos_file_name(name, atari_mem + st_sequence_extension_text);
    }
    save_object(object, name, atari_mem + st_sequence_mask_text);
}
