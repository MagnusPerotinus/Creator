/* The event editor shares loader slots with the main window and Soft Link. */
#include "song_panel.h"

/* renew_service: key code for svc_0C that recounts where the song's events end; challenge_field: song
   header offset of the dongle check's base; link_* and flags_offset: offsets in the Soft Link block. */
enum {
    reserve_events = 100, free_format = 61, free_item = 5, word_shift = 16,
    even_byte = 0xfe, renew_service = 0x72, editor_bias = 0x216, challenge_field = 900,
    link_start = 0x44, flags_offset = 0x70, link_length = 0x94, link_table = 0x98, link_defaults = 0xa0
};

/* 0x104550 refresh_default_event_pointer */
void refresh_default_event_pointer(void)
{
    unsigned char address[4] = {0};
    read_loader_field_26_address(address);
    uint32_t value = be_read32(address);
    st_put_long(st_default_four_long, (long)value);
    st_put_word(st_default_four_word, (int)((value >> word_shift) & status_mask));
}

static long available_bytes(void)
{
    return (long)(be_read32(st_cell_pointer(st_limit_ptr)) - be_read32(st_cell_pointer(st_events_end_ptr)));
}

/* 0x10B1C0 check_event_reserve */
short check_event_reserve(void)
{
    if (available_bytes() >= reserve_events * record_size)
        return 0;
    alert_from_text(1, atari_mem + st_reserve_key_byte);
    return 2;
}

/* 0x11719A draw_free_events: the free events shown leave out the 100-event reserve. */
void draw_free_events(void)
{
    long available = pc_ldiv(available_bytes(), record_size);
    long displayed = available < reserve_events ? 0 : available - reserve_events;
    draw_main_field_value(displayed, free_format, free_item, 0);
}

/* 0x11EA7C renew_song_and_refresh_cursor */
void renew_song_and_refresh_cursor(short action, short offset, short mode)
{
    short tick = (short)(((short)song_position() + offset) & even_byte);
    int track = st_word(st_selected_track_word) + (st_word(st_selected_pattern_word) + 1) * tracks_per_pattern;
    dongle_low_byte((short)((tick + action + track) & even_byte), tick, mode);
    svc_0C(renew_service);
    set_decoded(st_external_sync_ptr, 0);
    refresh_object_and_redraw();
}

/* 0x11FE5C check_dongle_in_editor */
short check_dongle_in_editor(long base, short offset, void *data)
{
    uint32_t displacement = (uint32_t)(short)(offset - editor_bias);
    long first = (long)(be_read32(data) + displacement);
    short low = (short)svc_05(song_header_get(challenge_field), first);
    long second = (long)(be_read32(data) + displacement + (uint32_t)base * 2u);
    short high = (short)svc_05(song_header_get(challenge_field), second);
    return (short)(low + high);
}

/* 0x1204DE share_event_variables: give the Soft Link block the addresses of the program's input and
   editor variables, so linked programs can read them. */
void share_event_variables(void)
{
    static const enum st_cell shared[] = {
        st_event_key_code_word, st_mouse_x_word, st_mouse_y_word, st_mouse_buttons_word,
        st_event_keys_word, st_event_message_word, st_editor_left_word, st_clicks_word,
        st_list_start_link_ptr, st_preview_enabled_word, st_vdi_left_word
    };
    unsigned char *block = st_cell_pointer(st_softlink_ptr);
    for (size_t index = 0; index < sizeof shared / sizeof shared[0]; ++index)
        st_write_pointer(block + link_start + index * object_slot_bytes, atari_mem + shared[index]);
    /* These two adjacent words are copied by value and also read as one long. */
    be_write16(block + flags_offset, (uint16_t)st_word(st_redraw_tracks_word));
    be_write16(block + flags_offset + 2, (uint16_t)st_word(st_global_position_word));
    st_write_pointer(block + link_length, atari_mem + st_step_length_long);
    st_write_pointer(block + link_table, atari_mem + st_decode_table_long);
    st_write_pointer(block + link_defaults, atari_mem + st_defaults_long);
    st_put_long(st_shared_value_long, (long)be_read32(block + flags_offset));
}
