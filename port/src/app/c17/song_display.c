/* Numeric fields shared by the main page and transport. */
#include "song_panel.h"

enum {
    tempo_format = 0xa4,        /* tempo_digits: drawn as value / 10000 with decimals */
    unscaled_tempo = 3,         /* sync mode in which the tempo's last two digits and fraction are dropped */
    sync_format_bit = 0x20,     /* sync mode bit: show the time field as sync timecode */
    sync_time_format = 0x32,    /* minute_format: SMPTE timecode */
    quality_limit = 0x50,       /* below this sync quality the timecode is shown rounded */
    mouse_left_margin = 32,
    mouse_right_margin = 16,
    /* atari_mem offsets (ST 0x133768, 0x13377A) of the time field labels. */
    frames_label = 0x33768,
    milliseconds_label = 0x3377a
};

/* 0x1171D6 draw_tempo_value */
void draw_tempo_value(void)
{
    long value = decoded(st_tempo_ptr);
    if (decoded(st_sync_mode_ptr) == unscaled_tempo)
        value = (value / tempo_scale) * tempo_scale * tempo_scale;
    else
        value = value * tempo_scale + decoded(st_tempo_fraction_ptr);
    draw_main_field_value(value, tempo_format, tempo_item, 0);
}

/* Draws the bars position (or, secondary, the time / timecode field), hiding the mouse while it
   is over the field. The right and bottom limits are absolute coordinates. */
static void draw_position(bool secondary)
{
    short left = st_word(secondary ? st_secondary_left_word : st_position_left_word);
    short top = st_word(secondary ? st_secondary_top_word : st_position_top_word);
    short right = st_word(secondary ? st_secondary_right_word : st_position_right_word);
    short bottom = st_word(secondary ? st_secondary_bottom_word : st_position_bottom_word);
    short mouse_x = st_word(st_mouse_x_word);
    short mouse_y = st_word(st_mouse_y_word);
    bool inside = mouse_x > (short)(left - mouse_left_margin) && mouse_x < (short)(right + mouse_right_margin) &&
                  mouse_y > (short)(top - 2 * st_word(st_font_height_word)) && mouse_y < bottom;
    if (active_item() == (secondary ? time_item : bars_item))
        enable_boxed_text();
    if (inside)
        hide_mouse();
    short format = secondary ? time_format : bars_format;
    long value = song_position() - first_bar;
    if (secondary && (decoded(st_sync_mode_ptr) & sync_format_bit)) {
        format = sync_time_format;
        value = (long)be_read32(st_cell_pointer(st_sync_position_ptr)) - st_long(st_sync_reference_long);
    }
    short result = draw_parameter_field(value, format, left, top, 0, 0);
    if (inside)
        restore_mouse_shape(result);
}

/* 0x11723E draw_position_fields */
void draw_position_fields(void)
{
    draw_position(false);
    long start = pc_lmul(st_word(st_display_bars_word), st_long(st_bar_ticks_long)) + first_bar;
    be_write32(st_cell_pointer(st_display_start_ptr), (uint32_t)start);
    disable_boxed_text();
    store_time_signature();

    if (decoded(st_sync_source_ptr) && decoded(st_sync_quality_ptr) < quality_limit)
        st_put_word(st_drawing_position_word, 1);
    draw_position(true);
    disable_boxed_text();
    st_put_word(st_drawing_position_word, 0);
}

/* 0x11745E store_time_signature */
void store_time_signature(void)
{
    short beats = st_word(st_signature_numerator_word);
    if (beats != song_header_get(beats_offset)) {
        song_header_set(beats_offset, beats);
        hide_mouse();
        restore_mouse_shape(draw_main_field_value(beats, 1, beats_item, 0));
    }
    short unit = st_word(st_signature_unit_word);
    if (unit != song_header_get(unit_offset)) {
        song_header_set(unit_offset, unit);
        hide_mouse();
        draw_main_field_value(unit, unit_format, unit_item, 0);
        set_decoded(st_click_ticks_ptr, tick_interval(st_loop_ticks_word, unit));
        restore_mouse_shape(draw_signature_object(meter_item, main_tree()));
    }
}

/* 0x1235AC draw_time_format_label */
void draw_time_format_label(void)
{
    int label = song_header_get(sync_offset) < 2 ? milliseconds_label : frames_label;
    draw_object_label(time_item, main_tree(), atari_mem + label);
    draw_signature_object(meter_item, main_tree());
}

/* 0x123652 draw_header_parameter_row */
void draw_header_parameter_row(void)
{
    short offset = song_field_word(st_field_offsets_word);
    if (!offset)
        return;
    unsigned char left[2], top[2];
    objc_offset((struct OBJECT *)main_tree(), active_item(), left, top);
    short baseline = (short)(st_word(st_baseline_word) + be_read16(top));
    draw_parameter_field(song_header_get(offset), song_field_word(st_field_formats_word),
                         (short)be_read16(left), baseline, 0, 0);
}

/* 0x1236BA draw_header_rows */
void draw_header_rows(void)
{
    short selected = st_word(st_active_field_word);
    hide_mouse();
    apply_song_transport_settings();
    for (short field = first_header_field; field < main_fields; ++field) {
        st_put_word(st_active_field_word, field);
        if (field == selected)
            enable_boxed_text();
        draw_header_parameter_row();
        if (field == selected)
            disable_boxed_text();
    }
    st_put_word(st_active_field_word, selected);
    draw_locators();
}
