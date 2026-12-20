/* Loader notifications and resource operations used from the file and input paths. */
#include "song_files.h"

enum {
    interval_command = 2, interval_delay = 150, interval_repeat = 800, interval_reset = 1000,
    first_export = 17, last_export = 64, export_stride = 9, export_offset = 100,
    default_port = 7, click_port = 0x32c, click_time = 0x32d, click_duration = 24, send_key = 10,
    key_mask = 15, key_shift = 4, scan_shift = 8, query_step = 16, load_only = 3,
    menu_bytes = 0x640, body_longs = 0x1e70
};

/* 0x1045E6 read_loader_field_26_address */
void read_loader_field_26_address(void *address)
{
    be_write32(address, (uint32_t)st_long(st_preview_track_ptr));
}

/* 0x11E518 begin_input_driver_interval */
void begin_input_driver_interval(void)
{
    svc_35(interval_command, interval_delay, interval_repeat);
}

/* 0x11E532 end_input_driver_interval */
short end_input_driver_interval(void)
{
    return (short)svc_35(interval_command, interval_reset, 1);
}

/* 0x120C36 init_export_names */
void init_export_names(void)
{
    song_header_set(click_port, default_port);
    song_header_set(click_time, click_duration);
    for (short port = first_export; port <= last_export; ++port) {
        char *destination = (char *)st_pointer((uint32_t)svc_14((short)(port * export_stride + export_offset)));
        pc_strcpy(destination, (const char *)atari_mem + st_export_name_text);
    }
}

/* 0x122B20 post_key_message_to_loader */
void post_key_message_to_loader(void *message)
{
    st_write_pointer(st_cell_pointer(st_loader_164_ptr), message);
    set_decoded(st_transpose_ptr, send_key);
}

/* 0x122B54 forward_key_to_loader */
void forward_key_to_loader(void)
{
    if (!st_word(st_forward_keys_word) || st_word(st_field_input_word) != 2)
        return;
    short key = st_word(st_key_code_word);
    unsigned scan = (uint16_t)st_word(st_scan_word) >> scan_shift;
    atari_mem[st_key_message_byte] = 2;
    int context = st_word(st_editor_open_word) | (2 * st_word(st_midi_panel_word));
    atari_mem[st_key_message_context_byte] = (unsigned char)context;
    atari_mem[st_key_message_character_low_byte] = (unsigned char)(key & key_mask);
    atari_mem[st_key_message_character_high_byte] = (unsigned char)(key >> key_shift);
    atari_mem[st_key_message_scan_low_byte] = (unsigned char)(scan & key_mask);
    atari_mem[st_key_message_scan_high_byte] = (unsigned char)(scan >> key_shift);
    atari_mem[st_key_message_modifiers_byte] = (unsigned char)st_word(st_event_keys_word);
    start_wait_timer();
    post_key_message_to_loader(atari_mem + st_key_forward_sysex_byte);
    wait_timer_passed(2);
}

/* 0x1278DE call_loader_when_song_allocated */
void call_loader_when_song_allocated(short service, short mode)
{
    if (st_long(st_song_block_ptr) > 0)
        clab_trap8(service, mode);
}

/* 0x12EB3C load_par_tab */
void load_par_tab(void)
{
    st_put_long(st_par_tab_long, Pexec(load_only, (char *)atari_mem + st_par_tab_text, NULL, NULL));
}

/* 0x12EB6E driver_command */
short driver_command(short command)
{
    if (command == query_step)
        return (short)(st_word(st_driver_result_word) & UINT8_MAX);
    return (short)svc_35(command, 0, 0);
}

/* 0x12EFCE save_work_area */
void save_work_area(void)
{
    st_put_word(st_saved_work_x_word, st_word(st_work_x_word));
    st_put_word(st_saved_work_y_word, st_word(st_work_y_word));
    st_put_word(st_saved_work_width_word, st_word(st_work_width_word));
    st_put_word(st_saved_work_height_word, st_word(st_work_height_word));
}

/* 0x12F1DC load_second_resource */
short load_second_resource(void *filename)
{
    st_put_word(st_second_resource_word, 0);
    short loaded = rsrc_load(filename);
    graf_mouse(0, st_pointer(1));
    if (loaded)
        return 0;
    form_alert(1, (const char *)atari_mem + st_missing_resource_text);
    quit_program(0);
    return 1;
}

/* 0x12F950 copy_saved_screen_area */
void copy_saved_screen_area(void)
{
    hide_mouse();
    copy_screen_longwords(body_longs, st_cell_pointer(st_saved_screen_ptr) + menu_bytes,
                          st_cell_pointer(st_page_screen_ptr) + menu_bytes);
}
