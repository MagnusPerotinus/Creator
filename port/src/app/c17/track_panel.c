/* Locator fields and the selected track's vertical parameter list. */
#include "pattern_panel.h"

enum {
    clip_size = 16,
    locator_format = 60,        /* display format of the locator positions */
    left_item = 66,             /* main page objects of the left and right locators */
    right_item = 67,
    parameter_toggle = 0x8a     /* main page Mute button (mute_button in main_buttons.h) */
};

/* 0x1154D8 redraw_work_and_parameter_column */
void redraw_work_and_parameter_column(void)
{
    set_clip_rect(st_word(st_work_x_word), st_word(st_work_y_word), clip_size, clip_size);
    redraw_parameter_column();
    redraw_work_area();
}

static void draw_locator(short setting, short item, int adjustment)
{
    if (field_word(st_field_offsets_word, st_word(st_active_field_word)) == setting)
        enable_boxed_text();
    draw_main_field_value(header_position_get(setting) + adjustment, locator_format, item, 0);
    disable_boxed_text();
}

/* 0x123442 draw_locators */
short draw_locators(void)
{
    hide_mouse();
    draw_locator(locator_setting, left_item, 0);
    draw_locator(header_setting, right_item, 1);
    return restore_mouse_shape(0);
}

static short draw_parameter(short index, short left, short top)
{
    short format = field_word(st_field_formats_word, index);
    short value = selected_header(field_word(st_field_offsets_word, index));
    return draw_parameter_field(value, format, left, top, 0, 0);
}

/* 0x123718 draw_parameter_row */
short draw_parameter_row(void)
{
    short field = st_word(st_active_field_word);
    short top = (short)(st_word(st_track_label_y_word) + st_word(st_font_height_word) * field);
    return draw_parameter(field, st_word(st_track_label_x_word), top);
}

/* 0x123768 redraw_parameter_column */
short redraw_parameter_column(void)
{
    short active = st_word(st_active_field_word);
    st_put_word(st_dialog_active_word, 1);
    hide_mouse();
    for (short row = 0; row < parameter_rows; ++row) {
        st_put_word(st_active_field_word, row);
        if (row == active)
            enable_boxed_text();
        draw_parameter_row();
        if (row == active)
            disable_boxed_text();
    }
    st_put_word(st_active_field_word, parameter_rows);

    /* Keep the Mute button's selected state in step with bit 0 of track byte 0. */
    bool enabled = (track_parameter_get(0, current_object_number()) & 1) != 0;
    short state = object_state_test(parameter_toggle, 1, st_cell_pointer(st_main_tree_ptr));
    if (enabled != (state != 0)) {
        if (enabled)
            main_object_select(parameter_toggle);
        else
            main_object_deselect(parameter_toggle);
        state = 0;
    }
    short result = restore_mouse_shape(state);
    st_put_word(st_active_field_word, active);
    st_put_word(st_dialog_active_word, 0);
    return result;
}

/* 0x123B4A draw_selected_track_parameter */
void draw_selected_track_parameter(void)
{
    draw_parameter(st_word(st_parameter_index_word), parameter_left(parameter_indent),
                   track_top(st_word(st_selected_track_word)));
}

/* 0x123B9C redraw_track_rows */
short redraw_track_rows(void)
{
    short selected = st_word(st_selected_track_word);
    set_font_for_32_tracks();
    hide_mouse();
    short track = 0;
    for (; track <= st_word(st_last_row_word); ++track) {
        st_put_word(st_selected_track_word, track);
        if (st_word(st_parameter_index_word) == parameter_rows - 1)
            set_font_for_32_tracks();
        if (track == selected)
            enable_boxed_text();
        draw_selected_track_parameter();
        disable_boxed_text();
    }
    st_put_word(st_selected_track_word, track);
    restore_mouse_shape(track);
    short result = restore_parameter_font();
    st_put_word(st_selected_track_word, selected);
    return result;
}

/* 0x123BFA redraw_tracks_and_column */
void redraw_tracks_and_column(void)
{
    st_put_word(st_redraw_tracks_word, 0);
    redraw_track_list();
    redraw_parameter_column();
}

/* 0x123C0A redraw_tracks_and_parameters */
long redraw_tracks_and_parameters(void)
{
    st_put_word(st_redraw_tracks_word, 0);
    st_put_word(st_redraw_depth_word, st_word(st_redraw_depth_word) + 1);
    redraw_track_list();
    return (uint16_t)redraw_parameter_column();
}
