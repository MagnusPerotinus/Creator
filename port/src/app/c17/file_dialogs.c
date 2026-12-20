/* Prompts and drive information for the file menu. Drives A and B
   use the original floppy disk space checks. */
#include "song_files.h"

/* drive_letter, size_start/size_end and backup_label are character positions in the alert texts that get
   patched; keep_backup and cancel are alert buttons (button 2 replaces the file without a backup). */
enum {
    spare_space = 1024, decimal_kb = 1000, drive_letter = 34, size_width = 5, size_start = 4, size_end = 9,
    backup_label = 33, max_filename = 12, suffix_size = 3, keep_backup = 3, cancel = 1,
    filename_bytes = 128, circle_radius = 78, circle_x = 320, circle_rows = 11,
    progress_left = 200, progress_top = 5, progress_inset = 260, progress_rows = 8
};

/* 0x114750 backup_existing_file */
/* Before saving over an existing file, ask whether to keep it as a backup: the first letter of its
   extension becomes 'B' (SONG.SON -> SONG.BON). Returns 1 when the user cancels. */
short backup_existing_file(void *path, void *filename)
{
    if (file_size(path, filename) == -1)
        return 0;
    char *text = find_text(atari_mem + st_file_key_bd_byte);
    char backup[max_filename + suffix_size + 1] = {0};
    const char *name = filename;
    int dot = 0;
    while (dot < max_filename && name[dot] && name[dot] != '.')
        ++dot;
    if (dot == max_filename || name[dot] != '.')
        return 0;
    for (int index = 0; index <= dot + suffix_size && name[index]; ++index)
        backup[index] = name[index];
    backup[dot + 1] = 'B';
    for (int index = 0; index <= dot + suffix_size; ++index)
        text[backup_label + index] = backup[index] ? backup[index] : ' ';
    short answer = form_alert(keep_backup, text);
    if (answer == cancel)
        return 1;
    if (answer == keep_backup) {
        delete_file(path, backup);
        rename_file(path, filename, file_address(backup));
    } else {
        delete_file(path, filename);
    }
    return 0;
}

/* 0x114B7E check_disk_space */
short check_disk_space(long count, void *path)
{
    short drive = Dgetdrv();
    if (drive != 0 && drive != 1) /* only the floppy drives A and B are checked */
        return 0;
    long free_bytes = disk_free_bytes(path);
    if (free_bytes < 0)
        return 1;
    if (count <= free_bytes - spare_space)
        return 0;
    alert_from_text(1, atari_mem + st_file_key_be_byte);
    return 1;
}

/* 0x12CBDA show_disk_free */
short show_disk_free(void *path)
{
    char *text = find_text(atari_mem + st_file_key_o1_byte);
    short drive = Dgetdrv();
    if (drive != 0 && drive != 1)
        return (short)(drive - 1);
    long free_bytes = disk_free_bytes(path);
    if (free_bytes < 0)
        return (short)free_bytes;
    memset(text + size_start, ' ', size_end - size_start + 1);
    short_to_text((short)pc_ldiv(free_bytes, decimal_kb), size_width, text + size_start - 1);
    text[size_end] = ' ';
    text[drive_letter] = (char)('A' + drive);
    return form_alert(1, text);
}

/* 0x11516A delete_file_command */
void delete_file_command(void)
{
    char name[filename_bytes] = {0};
    unsigned char *path = file_path_buffer();
    bool deleted = false;
    stop_before_file_operation();
    short mouse = save_page_screen();
    for (;;) {
        restore_mouse_shape(mouse);
        if (select_file(atari_mem + st_any_file_text, path, file_address(name))) {
            if (deleted)
                show_disk_free(path);
            return;
        }
        if (file_size(path, name) == -1) {
            alert_from_text(1, atari_mem + st_file_key_b3_byte);
            return;
        }
        if (alert_from_text(1, atari_mem + st_file_key_bk_byte) != 2)
            return;
        show_busy_mouse();
        deleted = true;
        delete_file(path, name);
        mouse = show_arrow_mouse();
    }
}

/* 0x1139FC format_disk_command */
void format_disk_command(void)
{
    if (alert_from_text(1, atari_mem + st_file_key_b5_byte) != 2)
        return;
    short choice = alert_from_text(1, atari_mem + st_file_key_b6_byte);
    if (choice != 2 && choice != 3)
        return;
    st_put_word(st_saved_page_word, 0);
    hide_mouse();
    short handle = st_word(st_vdi_word);
    short height = st_word(st_font_height_word);
    v_circle(handle, (short)(st_word(st_work_x_word) + circle_x),
             (short)(st_word(st_work_y_word) + height * circle_rows), circle_radius);
    vsf_interior(handle, 0);
    show_busy_mouse();
    short result = format_floppy(0, (short)(choice - 1), st_cell_pointer(st_saved_screen_ptr));
    vsf_interior(handle, 1);
    show_arrow_mouse();
    Dsetdrv(0);
    char *path = (char *)file_path_buffer();
    path[0] = (char)(Dgetdrv() + 'A');
    path[1] = ':';
    Dgetpath(path + 2, 0);
    pc_strcat(path, (const char *)atari_mem + st_any_file_text);
    if (result)
        alert_from_text(1, atari_mem + st_file_key_b7_byte);
    else
        show_disk_free(path);
    short left = (short)(st_word(st_work_x_word) + progress_left);
    short top = (short)(st_word(st_work_y_word) + height * progress_top);
    short width = (short)(st_word(st_work_width_word) - progress_inset);
    draw_work_area(left, top, width, (short)(st_word(st_work_height_word) - height * progress_rows));
}
