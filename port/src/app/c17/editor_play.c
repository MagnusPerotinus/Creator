/* Song position, preview notes and temporary tempo overrides during scrubbing. */
#include "song_panel.h"

/* play_control: main page button 0x3D (pause_button in main_buttons.h); tempos are hundredths of
   BPM (30 to 240 BPM, one BPM per pixel); channel_field: object header byte 3, port and channel. */
enum {
    play_control = 61, tempo_step = 100, slowest = 3000, fastest = 24000,
    channel_field = 3, channel_bits = 31, port_bits = 0xe0, preview_wait = 20000
};

/* 0x109524 shift_events_by */
void shift_events_by(long delta)
{
    for (;;) {
        st_run_cursor(st_decode_callback);
        if (!decoded(st_flags_ptr)) {
            if (position() >= tick_mask)
                return;
            move_event_with_note_off(position() + delta);
        }
        st_set_cursor(st_cursor_value() + record_size);
    }
}

/* 0x10DAD0 locate_song_at_cursor */
void locate_song_at_cursor(void)
{
    st_run_cursor(st_decode_callback);
    if (decoded(st_flags_ptr) || position() >= tick_mask)
        return;
    long offset = st_word(st_editor_open_word) == 1 ? st_long(st_tick_offset_long) : 0;
    set_song_position(position() + offset);
}

static short drag_tempo(short initial, short top)
{
    short tempo = (short)(initial + (top - st_word(st_mouse_y_word)) * tempo_step);
    if (tempo > fastest)
        return fastest;
    return tempo < slowest ? slowest : tempo;
}

/* 0x10DB20 scrub_from_editor_cursor: right button held on the cursor: play from the cursor event
   under internal sync, mouse up/down changes the tempo; on release the old tempo and sync return. */
void scrub_from_editor_cursor(void)
{
    select_internal_sync();
    locate_song_at_cursor();
    bool start_playback = !decoded(st_run_ptr);
    if (start_playback)
        main_button_command(play_control);
    short top = st_word(st_mouse_y_word);
    short initial = decoded(st_tempo_ptr);
    graf_mouse(2, NULL);   /* BUSY_BEE */
    set_decoded(st_step_mode_ptr, 0);
    update_play_click_state();
    short current = initial;
    do {
        short tempo = drag_tempo(initial, top);
        if (current != tempo) {
            set_decoded(st_tempo_override_ptr, tempo);
            current = tempo;
        }
        update_screen();
        st_put_word(st_edit_interrupt_word, 0);
        read_mouse();
    } while (st_word(st_mouse_buttons_word) == 2);

    if (start_playback)
        main_button_command(play_control);
    set_decoded(st_tempo_override_ptr, initial);
    set_decoded(st_tempo_ptr, initial);
    graf_mouse(0, NULL);
    short preview = st_word(st_preview_enabled_word);
    st_put_word(st_preview_enabled_word, 0);
    long tick = song_position();
    if (st_word(st_editor_open_word) == 1)
        tick -= st_long(st_tick_offset_long);
    for (int pass = 0; pass < 3; ++pass)
        follow_play_position(tick);
    st_put_word(st_preview_enabled_word, preview);
    restore_sync_mode();
}

/* 0x117708 request_midi_event_preview: let the loader play one event through the preview object's
   port. The track's channel, if set, replaces `channel`; its channel bits are cleared meanwhile. */
void request_midi_event_preview(short status, short channel, short note, char velocity)
{
    uint32_t cursor = st_cursor_value();
    unsigned char *routing = st_pointer((uint32_t)svc_15(channel_field, decoded(st_preview_object_ptr)));
    unsigned char saved = *routing;
    *routing = saved & port_bits;
    if (saved & channel_bits)
        channel = (short)((saved & channel_bits) - 1);
    atari_mem[st_preview_packet_long] = (unsigned char)note;
    atari_mem[st_preview_packet_long + 1] = (unsigned char)status;
    atari_mem[st_preview_value_byte] = (unsigned char)(velocity * 2);
    atari_mem[st_preview_channel_byte] = (unsigned char)channel;
    st_set_cursor(st_address(atari_mem + st_preview_packet_long));
    set_decoded(st_preview_request_ptr, 1);
    /* The timer can consume the request during this bounded wait. */
    for (int poll = 0; poll <= preview_wait; ++poll) {
        if (!decoded(st_preview_request_ptr))
            break;
    }
    *routing = saved;
    st_set_cursor(cursor);
}

/* 0x12B03E cursor_to_list_start */
void cursor_to_list_start(void)
{
    decode_at((uint32_t)st_long(st_object_events_ptr));
}
