/* Main-page clicks use GEM item numbers. Keyboard navigation uses the
   index into the 30 descriptors, with the track parameters first. */
#include "song_panel.h"

enum {
    /* Main tree objects of the arrange entry fields and the track delay parameter. */
    offset_item = 0x5e,
    transpose_item = 0x61,
    move_item = 0x64,
    length_item = 0x67,
    delay_item = 0x82,
    double_click = 2,
    toggle_format = 0x50,       /* first two-choice format: an on/off field */
    last_unit = 8,              /* highest signature unit index */
    /* Descriptor indices of the delay fields (song header and track parameter). */
    header_delay_field = 17,
    track_delay_field = 7,
    driver_sync_command = 9,
    /* Kbrate key repeat delay and rate in 20 ms ticks while stepping patterns. */
    key_delay = 11,
    key_repeat = 6
};

/* 0x1240B8 find_parameter_index */
short find_parameter_index(short item)
{
    for (short field = 0; field < main_fields; ++field) {
        if (field_word(st_field_table_word, field) == item)
            return field;
    }
    return -1;
}

/* 0x11F15C main_page_field_click
   Track parameter objects edit the track; other objects edit their song field, if any. */
void main_page_field_click(short item, short step)
{
    if (item >= first_parameter_item && item < first_parameter_item + parameter_rows) {
        edit_track_parameter((short)(item - first_parameter_item), step);
        return;
    }
    short field = find_parameter_index(item);
    if (field >= 0)
        edit_song_field(field, step);
}

/* 0x11F19A edit_field_by_index */
void edit_field_by_index(short field, short step)
{
    if (field < 0)
        field = main_fields - 1;
    else if (field >= main_fields)
        field = 0;
    if (field < parameter_rows)
        edit_track_parameter(field, step);
    else
        edit_song_field(field, step);
}

static long edit_number(long value, short step)
{
    int offset = st_word(st_active_field_word) * field_stride;
    unsigned char *descriptor = atari_mem + st_field_table_word + offset;
    return change_field_value(value, step, (long)st_address(descriptor), 0, 0, 0, 0, 0, 0, 0);
}

static void edit_position(short item, short offset, short step)
{
    long tick = st_word(st_screen_request_word) ? st_long(st_requested_position_long) : song_position();
    long relative = edit_number(tick - first_bar, step);
    if (step) {
        /* Round towards zero on the edited digit's grid, even before bar one. */
        short interval = step < 0 ? (short)-step : step;
        relative = pc_lmul(interval, pc_ldiv(relative, interval));
        tick = relative + first_bar;
        st_put_long(st_requested_position_long, tick);
        song_header_set(offset, tick);
        st_put_word(st_screen_request_word, 1);
        if (st_word(st_arrange_view_word) && !decoded(st_step_mode_ptr))
            scroll_view_to_position(tick);
    }
    if (item == time_item)
        draw_main_field_value(relative, bars_format, bars_item, 0);
    else
        draw_main_field_value(relative, time_format, time_item, 0);
    store_time_signature();
}

static void edit_meter(short item, short offset, short step)
{
    long previous = song_header_get(offset);
    long value = edit_number(previous, step);
    if (item == unit_item) {
        /* The denominator skips odd indices and wraps at either end. */
        if (value == previous) {
            if (!step)
                return;
            value = step < 0 ? last_unit : 0;
        }
        if ((value & 1) && step)
            value += step > 0 ? 1 : -1;
        draw_main_field_value(value, unit_format, unit_item, 0);
        short beats = (short)song_header_get(beats_offset);
        insert_signature_change(song_position(), beats, (short)value, 0);
    }
    if (value == previous)
        return;
    if (item == beats_item) {
        short unit = (short)song_header_get(unit_offset);
        insert_signature_change(song_position(), (short)value, unit, 0);
    }
    song_header_set(offset, value);
    apply_song_transport_settings();
    draw_time_format_label();
    draw_position_fields();
    st_put_word(st_record_finish_word, 1);
    if (st_word(st_editor_open_word) == 1) {
        draw_signature_object(signature_item, editor_tree());
        redraw_editor();
    }
    if (item != resolution_item) {
        long beats = song_header_get(beats_offset);
        short ticks = tick_interval(st_loop_ticks_word, song_header_get(unit_offset));
        song_header_set(bar_length_offset, pc_lmul(beats, ticks));
    }
}

/* After a tempo change, redraws the fields shown in milliseconds, which depend on the tempo. */
static void refresh_tempo_displays(void)
{
    if (st_word(st_midi_panel_word))
        return;
    if (st_word(st_delay_ms_word)) {
        short field = st_word(st_active_field_word);
        st_put_word(st_active_field_word, header_delay_field);
        draw_header_parameter_row();
        st_put_word(st_active_field_word, track_delay_field);
        if (!st_word(st_editor_open_word))
            draw_parameter_row();
        st_put_word(st_active_field_word, field);
        if (!st_word(st_editor_open_word) && field_word(st_field_table_word, st_word(st_parameter_index_word)) == delay_item)
            redraw_track_rows();
    }
    if (st_word(st_display_ms_word)) {
        if (!st_word(st_editor_open_word))
            draw_locators();
        draw_editor_view(0);
    }
}

static void edit_tempo(short offset, short step)
{
    long previous = decoded(st_external_sync_ptr) ? decoded(st_tempo_ptr) * tempo_scale : song_header_get(offset);
    long value = edit_number(previous, step);
    if (value != previous) {
        song_header_set(offset, value);
        set_tempo_value(value);
        draw_position_fields();
        refresh_tempo_displays();
    }
}

static void edit_pattern(short step)
{
    if (decoded(st_external_sync_ptr) || decoded(st_recording_ptr))
        return;
    Kbrate(key_delay, key_repeat);
    select_pattern((short)edit_number(st_word(st_selected_pattern_word), step), 0);
    set_decoded(st_step_mode_ptr, 1);
    if (!decoded(st_run_ptr))
        st_put_word(st_refresh_pending_word, 1);
}

static void edit_sync(short offset, short step)
{
    long value = song_header_get(offset);
    /* Stepping up from the st_init_mode_word value sets -1 instead of stepping. */
    if (value == st_word(st_init_mode_word) && step == 1) {
        value = -1;
        step = 0;
    }
    value = edit_number(value, step);
    st_put_word(st_saved_sync_word, (short)value);
    if (value != song_header_get(offset)) {
        song_header_set(offset, value);
        driver_command(driver_sync_command);
        set_tempo_from_header();
        apply_song_tempo();
        draw_time_format_label();
        draw_position_fields();
    }
}

static void edit_header(short item, short offset, short step)
{
    if (!offset)
        return;
    long value = edit_number(song_header_get(offset), step);
    song_header_set(offset, value);
    set_decoded(st_strength_ptr, st_word(st_playback_units_word) * 2);
    apply_song_transport_settings();
    if (item == cycle_item)
        update_transport_display_state();
    if (song_field_word(st_field_formats_word) == toggle_format && step)
        wait_mouse_release();
}

/* 0x11F1D0 edit_song_field
   Selects the field (a newly selected field is only stepped when its edit word is 1) and applies
   step to it. */
void edit_song_field(short field, short step)
{
    short item = active_item();
    if (st_word(st_clicks_word) == double_click && item != arrange_item)
        st_put_word(st_clicks_word, 1);
    hide_mouse();
    if (field != st_word(st_active_field_word)) {
        object_deselect_and_draw(item);
        item = field_word(st_field_table_word, field);
        st_put_word(st_active_field_word, field);
        main_object_select(item);
        if (song_field_word(st_field_edit_word) != 1)
            step = 0;
    }

    enable_boxed_text();
    short offset = song_field_word(st_field_offsets_word);
    switch (item) {
    case arrange_item: arrange_list_click(step); break;
    case transpose_item: edit_arrange_transpose(step); break;
    case length_item: edit_arrange_entry_length(step); break;
    case move_item: move_arrange_entry(step); break;
    case offset_item: edit_arrange_entry_offset(step); break;
    case time_item:
    case bars_item:
        edit_position(item, offset, step);
        break;
    case left_item:
    case right_item: {
        /* Display the inclusive right edge as the following tick. */
        int adjustment = offset == header_setting;
        long value = edit_number(header_position_get(offset) + adjustment, step);
        header_position_set(offset, value - adjustment);
        apply_song_transport_settings();
        break;
    }
    case resolution_item:
    case beats_item:
    case unit_item:
        edit_meter(item, offset, step);
        break;
    case tempo_item: edit_tempo(offset, step); break;
    case pattern_item: edit_pattern(step); break;
    case sync_item: edit_sync(offset, step); break;
    default: edit_header(item, offset, step); break;
    }
    disable_boxed_text();
    restore_mouse_shape(0);
}
