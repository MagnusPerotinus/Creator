/* Transfer the song header and object seven settings to and from the
   active loader. Header bytes are signed when read by song_header_get. */
#include "song_panel.h"
#include "menu_items.h"

/* Values passed to song_header_get/set are song header offsets; loader_settings .. extra_offset
   (0x1258 and up) are offsets in the settings object; *_word values index loader tables. The channel_* tables hold 16 per-channel bytes. click_high_byte keeps the high
   byte of the click velocity word. The default_* values are filled into songs that lack them. */
enum {
    option_flags = 0x32b, capture_offset = 0x32d, residual_offset = 0x32e, rate_offset = 0x32f,
    channel_defaults = 0x330, channel_limit = 0x340, channel_note = 0x350, channel_level = 0x360,
    click_output = 0x370, click_note = 0x371, click_velocity = 0x372, remote_note = 0x373,
    remote_mode = 0x374, clock_setting = 0x375, click_high_byte = 0x378,
    first_value = 0x5c, second_value = 0x5e, second_word = 34,
    clock_word = 10, click_word = 18, dynamic_word = 0xa8, remote_span = 11,
    click_words = 3, high_shift = 8, byte_range = 256, low_byte = 0xff, sign_bit = 0x80,
    pattern_check = 0x28, base_adjustment = 12, default_limit = 99, default_note = 48,
    default_level = 100, default_offset = 0x40, default_value = 50, format_offset = 0x5a,
    format_mask = 0xf00, default_format = 0x3315, length_offset = 0x3e4, default_length = 0xc00,
    meter_shift = 24, meter_offset = 0x3e8, default_meter = 0x1000104,
    loader_settings = 0x1258, loader_bytes = 32, saved_position = 0x1278, row_counts = 0x127c,
    display_modes = 5, view_flags = 0x1282, zoom_offset = 0x1283, sync_value = 0x1284,
    timing_offset = 0x1288, timing_bytes = 10, extra_offset = 0x2a1c, extra_bytes = 1000,
    signature_object = 15
};

enum header_option {
    paired_tracks_bit = 1, position_ms_bit = 2, delay_ms_bit = 4, mute_click_bit = 8,
    thru_display_bit = 16, true_program_bit = 32, true_volume_bit = 64, key_remote_bit = 128
};

enum view_option {
    score_off_bit = 2, option_off_bit = 4, arrange_view_bit = 8, key_command_bit = 16,
    dynamic_off_bit = 32
};

static unsigned char *transport_word(int offset)
{
    return st_cell_pointer(st_transport_options_ptr) + offset;
}

static unsigned char *parameter_data(void)
{
    return st_pointer(svc_15(object_header, settings_object));
}

static unsigned char *loader_table(enum st_cell cell)
{
    return st_read_pointer(st_cell_pointer(cell));
}

static short pack_options(void)
{
    unsigned flags = decoded(st_paired_tracks_ptr) & 1;
    if (st_word(st_display_ms_word) & 1)
        flags |= position_ms_bit;
    if (st_word(st_delay_ms_word) & 1)
        flags |= delay_ms_bit;
    if (!(be_read16(transport_word(click_word)) & 1))
        flags |= mute_click_bit;
    if (st_word(st_thru_display_word) & 1)
        flags |= thru_display_bit;
    if (decoded(st_scrub_70_ptr) & 1)
        flags |= true_program_bit;
    if (decoded(st_scrub_72_ptr) & 1)
        flags |= true_volume_bit;
    if (decoded(st_remote_key_ptr) & 1)
        flags |= key_remote_bit;
    return (short)flags;
}

static unsigned char pack_view(void)
{
    unsigned flags = decoded(st_svc12_7c_ptr) & 1;
    if (!st_word(st_score_active_word))
        flags |= score_off_bit;
    if (!decoded(st_option_ptr))
        flags |= option_off_bit;
    if (st_word(st_arrange_view_word))
        flags |= arrange_view_bit;
    if (st_word(st_command_option_word))
        flags |= key_command_bit;
    if (!be_read16(st_cell_pointer(st_external_sync_ptr) + dynamic_word))
        flags |= dynamic_off_bit;
    return (unsigned char)flags;
}

/* 0x120590 store_song_settings
   Copies the current loader and display settings into the song header and the settings object. */
void store_song_settings(void)
{
    song_header_set(option_flags, pack_options());
    short clock = (short)song_header_get(clock_setting);
    short disabled = (short)!(be_read16(transport_word(clock_word)) & 1);
    song_header_set(clock_setting, (short)((clock & ~1) | disabled));

    unsigned char *values = loader_table(st_loader_f8_ptr);
    song_header_set(first_value, (short)be_read16(values));
    song_header_set(second_value, (short)be_read16(values + second_word));
    song_header_set(capture_offset, st_word(st_capture_word));
    song_header_set(residual_offset, st_word(st_residual_word));
    for (short index = 0; index < click_words; ++index) {
        short value = (short)be_read16(st_cell_pointer(st_click_port_ptr) + index * 2);
        song_header_set((short)(click_output + index), value);
    }
    short velocity = (short)be_read16(st_cell_pointer(st_click_port_ptr) + 4);
    song_header_set(click_high_byte, velocity >> high_shift);
    song_header_set(remote_note, decoded(st_svc12_58_ptr));
    song_header_set(remote_mode, decoded(st_remote_mode_ptr));
    song_header_set(rate_offset, decoded(st_double_rate_ptr));

    unsigned char *data = parameter_data();
    copy_counted_bytes_entry(loader_bytes, st_cell_pointer(st_song_settings_ptr), data + loader_settings);
    be_write32(data + saved_position, be_read32(st_cell_pointer(st_saved_position_ptr)));
    for (int mode = 0; mode < display_modes; ++mode)
        data[row_counts + mode] = (unsigned char)tick_interval(st_mode_rows_word, mode);
    data[view_flags] = pack_view();
    data[zoom_offset] = atari_mem[st_arrange_zoom_byte];
    copy_bytes(extra_bytes, data + extra_offset, loader_table(st_loader_13c_ptr));
    copy_bytes(timing_bytes, data + timing_offset, st_cell_pointer(st_svc12_d0_ptr));
    be_write32(data + sync_value, (uint32_t)st_long(st_sync_reference_long));
}

/* 0x120B5C header_value_to_word */
void header_value_to_word(short offset, void *destination)
{
    /* Zero leaves the current loader setting in effect. */
    short value = (short)song_header_get(offset);
    if (value)
        be_write16(destination, (uint16_t)(value < 0 ? value + byte_range : value));
}

/* 0x113598 set_remote_note_limit */
void set_remote_note_limit(void)
{
    set_decoded(st_svc12_5a_ptr, decoded(st_svc12_58_ptr) + remote_span);
}

static void apply_click_and_remote(void)
{
    unsigned output = (unsigned)song_header_get(click_output);
    /* A negative (sign-extended) output byte keeps only its channel bits. */
    set_decoded(st_click_port_ptr, (int)(output & ((output & sign_bit) ? channel_mask : low_byte)));
    header_value_to_word(click_note, st_cell_pointer(st_click_port_ptr) + 2);
    header_value_to_word(click_velocity, st_cell_pointer(st_click_port_ptr) + 4);
    uint16_t high = (uint16_t)song_header_get(click_high_byte);
    unsigned char *velocity = st_cell_pointer(st_click_port_ptr) + 4;
    be_write16(velocity, (uint16_t)((high << high_shift) | be_read16(velocity)));
    header_value_to_word(remote_note, st_cell_pointer(st_svc12_58_ptr));
    header_value_to_word(remote_mode, st_cell_pointer(st_remote_mode_ptr));
    set_remote_note_limit();
}

static void check_loader_option(enum st_cell slot, short item, bool enabled)
{
    set_decoded(slot, enabled);
    set_menu_check(enabled, item);
}

static void apply_options(void)
{
    unsigned flags = (unsigned)song_header_get(option_flags);
    bool click = !(flags & mute_click_bit);
    be_write16(transport_word(click_word), (uint16_t)click);
    set_menu_check(click, menu_midi_click);
    check_loader_option(st_paired_tracks_ptr, menu_paired_tracks, flags & paired_tracks_bit);
    st_put_word(st_display_ms_word, (flags & position_ms_bit) != 0);
    set_menu_check(st_word(st_display_ms_word), menu_position_ms);
    st_put_word(st_delay_ms_word, (flags & delay_ms_bit) != 0);
    set_menu_check(st_word(st_delay_ms_word), menu_delay_ms);
    st_put_word(st_thru_display_word, (flags & thru_display_bit) != 0);
    check_loader_option(st_scrub_70_ptr, menu_true_program, flags & true_program_bit);
    check_loader_option(st_scrub_72_ptr, menu_true_volume, flags & true_volume_bit);
    check_loader_option(st_remote_key_ptr, menu_key_remote, flags & key_remote_bit);
    set_text_metrics();
    if (st_word(st_selected_track_word) > st_word(st_last_row_word))
        st_put_word(st_selected_track_word, st_word(st_last_row_word));

    /* Dongle check: the loader's first long (svc_0E block) is adjusted by 12 minus the answer. */
    short result = dongle_low_byte(st_word(st_initial_pattern_word), pattern_check, 0);
    short adjustment = (short)(base_adjustment - result);
    unsigned char *loader = st_pointer(svc_0E());
    be_write32(loader, be_read32(loader) + (uint32_t)adjustment);
    bool clock = !(song_header_get(clock_setting) & 1);
    be_write16(transport_word(clock_word), (uint16_t)clock);
    set_menu_check(clock, menu_clock_out);
    set_menu_check((short)song_header_get(play_click_offset), menu_play_click);
    count_events();
    st_put_word(st_capture_word, (short)song_header_get(capture_offset));
    st_put_word(st_residual_word, (short)song_header_get(residual_offset));
}

static void apply_header_defaults(void)
{
    if (song_header_get(channel_limit) < 1) {
        for (short channel = 0; channel < tracks_per_pattern; ++channel) {
            song_header_set((short)(channel_defaults + channel), channel);
            song_header_set((short)(channel_limit + channel), default_limit);
            song_header_set((short)(channel_note + channel), default_note);
            song_header_set((short)(channel_level + channel), default_level);
        }
    }

    unsigned char *values = loader_table(st_loader_f8_ptr);
    be_write16(values, (uint16_t)song_header_get(first_value));
    be_write16(values + second_word, (uint16_t)song_header_get(second_value));
    /* Creator reads the first word again twice through the live loader pointer. */
    for (int repeat = 0; repeat < 2; ++repeat) {
        uint16_t value = (uint16_t)song_header_get(first_value);
        be_write16(loader_table(st_loader_f8_ptr), value);
    }
    if (!song_header_get(default_offset))
        song_header_set(default_offset, default_value);
    if (!(song_header_get(format_offset) & format_mask))
        song_header_set(format_offset, default_format);
    if (!((uint32_t)song_header_get(meter_offset) >> meter_shift)) {
        song_header_set(length_offset, default_length);
        song_header_set(meter_offset, default_meter);
    }
}

static void apply_view(void)
{
    unsigned char *data = parameter_data();
    unsigned flags = data[view_flags];
    set_decoded(st_option_ptr, !(flags & option_off_bit));
    st_put_word(st_arrange_view_word, (flags & arrange_view_bit) != 0);
    atari_mem[st_arrange_zoom_byte] = data[zoom_offset];
    int zoom = (int8_t)atari_mem[st_arrange_zoom_byte];
    st_put_word(st_arrange_scale_word, tick_interval(st_grid_ticks_word, zoom));
    update_bar_zoom_label();
    bool dynamic = !(flags & dynamic_off_bit);
    be_write16(st_cell_pointer(st_external_sync_ptr) + dynamic_word, (uint16_t)dynamic);
    set_menu_check(dynamic, menu_dynamic_mouse);
    st_put_word(st_command_option_word, (flags & key_command_bit) != 0);
    copy_bytes(extra_bytes, loader_table(st_loader_13c_ptr), data + extra_offset);
    copy_bytes(timing_bytes, st_cell_pointer(st_svc12_d0_ptr), data + timing_offset);
    st_put_long(st_sync_reference_long, (long)be_read32(data + sync_value));
    st_put_word(st_signature_changes_word, object_has_data(signature_object));
    set_menu_check(st_word(st_signature_changes_word), signature_menu);
}

/* 0x1207BE apply_song_settings
   The reverse of store_song_settings: loads the song's settings into the loader, menus and display. */
short apply_song_settings(void)
{
    apply_options();
    apply_click_and_remote();
    apply_header_defaults();
    apply_view();
    apply_song_tempo();
    restore_resolution_and_preroll();
    st_put_word(st_saved_sync_word, (short)song_header_get(sync_offset));
    apply_sync_reference_settings();
    return set_tempo_from_header();
}
