/* Double and Half change speed by scaling distances from bar one.
   A song-wide resolution change uses the same operation without
   opening the editor or tagging the tracks. */
#include "song_panel.h"

/* halve_ticks, all_tracks: double_half_command mode bits. resolution_field: song
   header byte with the double resolution flag. header_field: track parameter that
   equals object_header for a valid object. object_limit: first object number past
   the last track. check_from: tick from which a track asks before doubling, as
   its events may then pass the end of the song. locator_count: locator pairs in
   the song header, four bytes each. */
enum {
    halve_ticks = 1, all_tracks = 0x40, last_tick = 0xffff0, maximum_port = 31,
    track_loop = 18, resolution_field = 0x32f, header_field = 2, object_limit = 0x650,
    check_from = 0x7fffd, maximum_bar = 0x3fff, delay_field = 16,
    normal_bias = 32, double_bias = 16, locator_count = 9, locator_bytes = 4,
    grid_offset_in_settings = 10, ticks_in_settings = 8
};

static long scale_time(long value, bool halve)
{
    return halve ? pc_ldiv(value, 2) : (long)((uint32_t)value * 2u);
}

static long scale_position(long tick, bool halve)
{
    long scaled = scale_time(tick - first_bar, halve) + first_bar;
    return scaled > last_tick ? last_tick : scaled;
}

/* A pattern event may be followed by a continuation record holding a position;
   scale that position too. */
static void scale_arrange_offset(bool halve)
{
    decode_at(st_cursor_value() + record_size);
    if (!decoded(st_flags_ptr)) {
        st_set_cursor(st_cursor_value() - record_size);
        return;
    }
    unsigned char *event = st_pointer(st_cursor_value());
    uint32_t packed = be_read32(event);
    long tick = scale_position((long)(packed & tick_mask), halve);
    be_write32(event, (packed & ~(uint32_t)tick_mask) | (uint32_t)tick);
}

static void scale_event(bool halve)
{
    short offset = (short)(decoded(st_port_ptr) - neutral_port);
    short port = (short)(neutral_port + (halve ? offset / 2 : offset * 2));
    if (port < 0 || port > maximum_port)
        port = neutral_port;
    set_decoded(st_port_ptr, port);
    long tick = scale_position(position(), halve);
    set_position(tick < 0 ? 0 : tick);
    st_run_cursor(st_encode_callback);
    if ((decoded(st_status_ptr) & status_mask) == pattern_status)
        scale_arrange_offset(halve);
}

/* 0x10969A double_half_command */
void double_half_command(short object, short mode)
{
    bool single = !(mode & all_tracks);
    bool halve = (mode & halve_ticks) != 0;
    if (single)
        open_object_in_editor(object);
    if (object_edit_phase(1, 0, object))
        return;
    st_put_word(st_skip_extensions_word, 1);
    set_decoded(st_relocate_ptr, edit_lock);
    do {
        if (!decoded(st_flags_ptr))
            scale_event(halve);
    } while (!next_event());
    object_edit_phase(0, 0, 0);
    if (!single)
        return;
    if (track_parameter_get(track_loop, object)) {
        recompute_track_loop_parameter(object);
        if (!st_word(st_editor_open_word)) {
            hide_mouse();
            redraw_parameter_column();
            redraw_track_rows();
        }
    }
    set_decoded(st_relocate_ptr, relocation_mask);
    /* Halving the ticks doubles the speed, hence the "double" tag. */
    set_track_name_tag(object, atari_mem + (halve ? st_double_tag_text : st_half_tag_text));
}

/* 0x106A38 object_has_events_after */
short object_has_events_after(short object, long tick)
{
    if (object_edit_phase(1, 0, object))
        return 0;
    short found = 0;
    do {
        if (position() >= tick && !decoded(st_flags_ptr)) {
            found = 1;
            break;
        }
    } while (!next_event());
    object_edit_phase(0, 0, object);
    return found;
}

static bool confirm_long_tracks(void)
{
    for (short object = undo_object; object < object_limit; ++object) {
        if (track_parameter_get(header_field, object) == object_header
            && object_has_events_after(object, check_from) && object != undo_object) {
            select_track_by_object(object);
            if (alert_from_text(1, atari_mem + st_resolution_limit_key_byte) == 1)
                return false;
        }
    }
    return true;
}

static void scale_tracks(bool halve)
{
    short mode = (short)(all_tracks | (halve ? halve_ticks : 0));
    for (short object = undo_object; object < object_limit; ++object) {
        if (track_parameter_get(header_field, object) != object_header)
            continue;
        if (object_has_data(object)) {
            double_half_command(object, mode);
            unsigned char *delay = st_pointer((uint32_t)svc_15(delay_field, object));
            be_write16(delay, (uint16_t)scale_time((short)be_read16(delay), halve));
        }
        st_put_word(st_edit_interrupt_word, 0);
    }
}

static void scale_locators(bool halve)
{
    /* The right locator is inclusive, so scale the following tick. */
    long bias = (halve ? normal_bias : double_bias) - first_bar;
    for (short index = 0; index < locator_count; ++index) {
        short left = (short)(locator_setting + index * locator_bytes);
        short right = (short)(header_setting + index * locator_bytes);
        header_position_set(left, scale_time(song_header_get(left) + bias, halve));
        header_position_set(right, scale_time(song_header_get(right) + bias + 1, halve) - 1);
    }
}

/* 0x121EC6 set_double_resolution
   Switch the song between normal and double resolution by scaling every track,
   the bar length, the locators and the grid ticks. */
void set_double_resolution(short enabled)
{
    if (enabled == decoded(st_double_rate_ptr) || (enabled && !confirm_long_tracks()))
        return;
    set_decoded(st_double_rate_ptr, enabled);
    song_header_set(resolution_field, enabled);
    long length = song_header_get(bar_length_offset);
    if (!enabled || length < maximum_bar)
        length = scale_time(length, !enabled);
    song_header_set(bar_length_offset, length);
    scale_tracks(!enabled);
    restore_resolution_and_preroll();
    set_tempo_from_header();
    scale_locators(!enabled);
    unsigned char *settings = st_cell_pointer(st_song_settings_ptr);
    short ticks = tick_interval(st_grid_ticks_word, (int8_t)settings[grid_offset_in_settings]);
    be_write16(settings + ticks_in_settings, (uint16_t)ticks);
    st_put_word(st_redraw_depth_word, 1);
    redraw_main_page_callback();
    set_decoded(st_relocate_ptr, relocation_mask);
}

/* 0x1220AE double_resolution_command */
void double_resolution_command(void)
{
    /* Alert button 1 is normal, 2 double; the current setting is the default. */
    short initial = (short)((decoded(st_double_rate_ptr) & 1) + 1);
    set_double_resolution((short)(alert_from_text(initial, atari_mem + st_resolution_change_key_byte) - 1));
}
