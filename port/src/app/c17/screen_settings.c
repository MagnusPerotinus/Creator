/* Compact field records used by the Options and Functions menus. */
#include "page_focus.h"
#include <string.h>

/* *_dialog: resource tree numbers. *_fields: byte offsets of a dialog's field table in
   st_length_fields_words or st_slot_fields_words. capture_apply: exit button that applies;
   capture_menu: quantize menu item; capture_button: main page button run afterwards.
   thru_port .. thru_display: byte offsets in the thru dialog's page data. count_label: offset of
   ob_spec of object 5 (5 * 24 + 12) in the count-in tree. settings_offset/settings_length: the
   block of the settings object compared with the copy at st_transform_work_long.
   steady_eye_command/id: driver command and accessory id of the Steady Eye interface. */
enum {
    capture_dialog = 16, capture_fields = 0x140, capture_apply = 8, capture_menu = 90,
    capture_button = 136, capture_limit = 9, full_percent = 100, capture_mode = 2,
    thru_port = 4, click_bytes = 6, remote_limit = 10, remote_mode = 12, thru_display = 14,
    all_channels = 255, count_dialog = 9, count_fields = 0x31c, count_label = 0x84,
    link_dialog = 23, link_fields = 14, link_flags = 34, link_count = 8,
    input_dialog = 20, input_fields = 126, settings_offset = 0x2650, settings_length = 352,
    steady_eye_command = 11, steady_eye_id = 0x81
};

/* 0x115694 edit_capture_parameters
   Edits the capture window and the quantize strength (shown as 100 - residual percent). */
void edit_capture_parameters(void)
{
    unsigned char data[4];
    be_write16(data, (uint16_t)st_word(st_capture_word));
    be_write16(data + 2, (uint16_t)(full_percent - st_word(st_residual_word)));
    short result = run_dialog_default(capture_dialog, 0, 0, atari_mem + st_length_fields_words + capture_fields, data, 2);
    st_put_word(st_capture_word, (short)be_read16(data));
    st_put_word(st_residual_word, full_percent - (short)be_read16(data + 2));
    if (result != capture_apply)
        return;
    if (st_word(st_selected_mode_word) != capture_mode) {
        update_file_menu_texts(capture_menu, (long)be_read32(data));
        select_quantize_mode(capture_mode, capture_menu);
    }
    if (st_word(st_capture_grid_word) > capture_limit)
        st_put_word(st_capture_grid_word, 4);
    main_button_command(capture_button);
}

/* 0x115746 apply_thru_dialog_settings */
void apply_thru_dialog_settings(long value, short index, void *field, void *page, long context)
{
    (void)value;
    (void)index;
    (void)field;
    (void)page;
    (void)context;
    unsigned char *data = st_cell_pointer(st_page_data_long);
    st_put_word(st_thru_display_word, descriptor_word(data, thru_display));
    memcpy(st_cell_pointer(st_click_port_ptr), data + thru_port, click_bytes);
    set_decoded(st_svc12_58_ptr, descriptor_word(data, remote_limit));
    set_decoded(st_remote_mode_ptr, descriptor_word(data, remote_mode));
    set_remote_note_limit();
    if (descriptor_word(data, 2) > tracks_per_pattern)
        be_write16(data + 2, 1);
    /* Word 0 enables the transport mode; word 2 is its channel, 0 meaning all channels (255). */
    short channel = descriptor_word(data, 2);
    short mode = 0;
    if (be_read16(data))
        mode = channel ? channel : all_channels;
    set_decoded(st_transport_mode_ptr, mode);
    song_header_set(mode_offset, mode);
}

/* 0x11586E edit_count_in */
void edit_count_in(void)
{
    unsigned char *tree = get_tree_address(count_dialog);
    long song = (long)be_read32(st_cell_pointer(st_loader_ptr));
    short grid = (short)svc_05(song, grid_offset);
    short unit = (short)svc_05(song, unit_offset);
    format_signature_and_resolution(unit, grid, st_read_pointer(st_read_pointer(tree + count_label)));
    long beats = song_header_get(beats_offset);
    long denominator = song_header_get(unit_offset);
    st_put_long(st_header_bar_long, pc_lmul(beats, tick_interval(st_loop_ticks_word, denominator)));
    run_dialog_default(count_dialog, 0, 0, atari_mem + st_length_fields_words + count_fields,
                       st_read_pointer(st_cell_pointer(st_loader_ptr)), 1);
}

/* 0x12A850 edit_soft_link_settings */
void edit_soft_link_settings(void)
{
    unsigned char *data = st_read_pointer(st_cell_pointer(st_loader_f8_ptr));
    run_dialog_default(link_dialog, 0, 0, atari_mem + st_slot_fields_words + link_fields, data, link_count);
    /* Mirror bit one into the enable bit. */
    unsigned flags = data[link_flags];
    data[link_flags] = (unsigned char)((flags & ~1u) | ((flags >> 1) & 1u));
}

/* 0x12B374 edit_input_handling */
void edit_input_handling(void)
{
    void *settings = st_pointer((uint32_t)svc_15(object_header, settings_object));
    run_dialog_default(input_dialog, 0, 0, atari_mem + st_slot_fields_words + input_fields, settings, 3);
    apply_song_transport_settings();
}

/* 0x127FA4 alert_steady_eye_needed */
void alert_steady_eye_needed(short show)
{
    driver_command(steady_eye_command);
    if (show && decoded(st_accessory_ptr) != steady_eye_id)
        form_alert(1, (const char *)atari_mem + st_steady_eye_text);
}

/* The original program provides empty callback entries for these slots. */
/* 0x128EBE frame_check_compatibility_hook */
void frame_check_compatibility_hook(short value)
{
    (void)value;
}

/* 0x129992 unchanged_settings_hook */
void unchanged_settings_hook(void)
{
}

/* 0x129994 changed_settings_hook */
void changed_settings_hook(void)
{
}

/* 0x129996 unused_softlink_hook */
void unused_softlink_hook(void)
{
}

/* 0x129944 compare_song_settings_block */
void compare_song_settings_block(void)
{
    const unsigned char *settings = st_pointer((uint32_t)svc_15(object_header, settings_object));
    if (memcmp(settings + settings_offset, atari_mem + st_transform_work_long, settings_length))
        changed_settings_hook();
    else
        unchanged_settings_hook();
}
