/* Copy song settings to the loader and handle changes of clock source,
   playback position and metronome state. */
#include "song_panel.h"

enum {
    minimum_tempo = 250000,     /* 25 BPM in 1/10000 BPM */
    default_tempo = 1200000,    /* 120 BPM */
    whole_bpm = 10000,
    tempo_status = 0x70,        /* status byte of an inserted tempo change event */
    tempo_note = 1,
    all_outputs = 0xff,
    locate_command = 11,        /* send_unitor_command code: send the requested position */
    stop_request = 0x2e,        /* svc_0C transport key code used here to stop playback */
    begin_relocation = 0x100,   /* st_relocate_ptr values around a position change */
    finish_relocation = 0x300,
    last_tick = 0xffff0,
    second_option = 4,          /* byte offsets of the 2nd and 3rd setting in the settings object */
    third_option = 8,
    sync_display_offset = 6,    /* words in the transport options block */
    record_display_offset = 8,
    track_channel_mask = 0x1f,
    sync_button = 0x2f,         /* main page Record button (record_button in main_buttons.h) */
    sync_format = 0x14
};

/* 0x11FD4E apply_song_transport_settings */
void apply_song_transport_settings(void)
{
    be_write32(st_cell_pointer(st_left_locator_ptr), (uint32_t)song_header_get(locator_setting));
    be_write32(st_cell_pointer(st_right_locator_ptr), (uint32_t)song_header_get(header_setting));
    /* Loader cycle flags: bit 0 cycle, bit 1 autodrop. */
    set_decoded(st_cycle_flags_ptr, (short)song_header_get(cycle_offset));
    short second = (short)song_header_get(second_cycle_offset);
    set_decoded(st_cycle_flags_ptr, decoded(st_cycle_flags_ptr) | (second * 2));
    song_header_set(position_offset, song_position());
    song_header_set(pattern_offset, st_word(st_selected_pattern_word));
    set_decoded(st_transport_mode_ptr, (short)song_header_get(mode_offset));
    if (st_word(st_midi_panel_word))
        set_decoded(st_transport_mode_ptr, all_outputs);

    /* Each of the three settings is a word followed by two spare bytes. */
    unsigned char *options = st_pointer((uint32_t)svc_15(object_header, settings_object));
    mirror_bit_one_to_zero(options);
    mirror_bit_one_to_zero(options + second_option);
    mirror_bit_one_to_zero(options + third_option);
    set_decoded(st_play_option_ptr, be_read16(options));
    set_decoded(st_option_9c_ptr, be_read16(options + second_option));
    set_decoded(st_option_9e_ptr, be_read16(options + third_option));
    set_decoded(st_click_ticks_ptr, tick_interval(st_loop_ticks_word, song_header_get(unit_offset)));
    st_put_long(st_matrix_grid_long, tick_interval(st_grid_ticks_word, song_header_get(grid_offset)));
    send_unitor_position();
}

/* The header stores 1/10000 BPM. The loader keeps hundredths and
   the remaining two digits separately. */
static short publish_tempo(long value)
{
    short tempo = (short)(value / tempo_scale);
    short fraction = (short)(value % tempo_scale);
    st_put_word(st_tempo_word, tempo);
    set_decoded(st_tempo_ptr, tempo);
    set_decoded(st_tempo_override_ptr, tempo);
    set_decoded(st_tempo_fraction_ptr, fraction);
    return fraction;
}

/* 0x11FEBE set_tempo_value */
void set_tempo_value(long value)
{
    publish_tempo(value);
    if (!decoded(st_external_sync_ptr) || !st_word(st_screen_record_word))
        return;
    if (st_long(st_digit_step_long) < whole_bpm)
        svc_39();
    else
        insert_event_at_song_position(tempo_status, tempo_note, (short)(st_word(st_tempo_word) / tempo_scale));
}

/* 0x11FF34 set_tempo_from_header */
short set_tempo_from_header(void)
{
    long value = song_header_get(tempo_offset);
    if (value < minimum_tempo) {
        value = default_tempo;
        song_header_set(tempo_offset, value);
    }
    return publish_tempo(value);
}

/* 0x123EF6 set_song_position */
void set_song_position(long tick)
{
    if (tick == song_position())
        return;
    /* Preserve the original request even when the loader must clamp it. */
    st_put_long(st_requested_position_long, tick);
    if (send_unitor_command(locate_command) && decoded(st_run_ptr))
        svc_0C(stop_request);
    set_decoded(st_relocate_ptr, begin_relocation);
    if (tick > last_tick)
        tick = last_tick;
    if (tick < 0)
        tick = 0;
    be_write32(st_cell_pointer(st_song_position_ptr), (uint32_t)tick);
    set_decoded(st_relocate_ptr, finish_relocation);
}

/* 0x123F5E update_transport_display_state */
void update_transport_display_state(void)
{
    const unsigned char *options = st_cell_pointer(st_transport_options_ptr);
    bool active = ((decoded(st_external_sync_ptr) & 3) && be_read16(options + sync_display_offset)) ||
                  (decoded(st_recording_ptr) && be_read16(options + record_display_offset));
    bool cycle = active && song_header_get(cycle_offset);
    st_put_word(st_transport_display_word, cycle);
    set_decoded(st_record_select_ptr, cycle && (track_parameter_get(3, 1) & track_channel_mask));
    update_transport_menu_text();
}

/* 0x123FCA update_play_click_state */
long update_play_click_state(void)
{
    long source = (uint16_t)decoded(st_external_sync_ptr);
    bool automatic = source || decoded(st_recording_ptr);
    if (!automatic)
        source = song_header_get(play_click_offset);
    set_decoded(st_click_on_ptr, automatic || source);
    return source;
}

/* 0x11E4C6 set_song_sync_mode */
void set_song_sync_mode(short mode)
{
    song_header_set(sync_offset, mode);
    apply_song_tempo();
    if (!st_word(st_key_pending_word))
        draw_main_field_value(mode, sync_format, sync_item, 0);
}

/* 0x11E4AE select_internal_sync */
void select_internal_sync(void)
{
    set_song_sync_mode(0);
}

/* 0x11E4B8 restore_sync_mode */
void restore_sync_mode(void)
{
    set_song_sync_mode(st_word(st_saved_sync_word));
}

/* 0x11E4FE start_sync_learning */
void start_sync_learning(short mode)
{
    set_song_sync_mode(mode);
    /* Simulate a left click with the first event key flag on the Record button. */
    st_put_word(st_mouse_buttons_word, 1);
    st_put_word(st_event_keys_word, 1);
    main_button_command(sync_button);
}
