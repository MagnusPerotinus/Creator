/* GEM main-page layout and repaint. All dimensions in the object
   trees are big-endian words at the end of each 24-byte record. */
#include "main_buttons.h"

/* The *_offset values are the ob_x/ob_y/ob_width/ob_height words of a GEM OBJECT. logo_high and
   logo_low are the logo's y in high and in the lower resolutions. state_one and state_two are ob_state
   bits changed for the compact layout. repaint_request is written to st_page_request_ptr, and
   header_mask, column_mask_only and the bits 2 and 4 are redraw_main_page flags. notepad_offset is the
   notepad text in the settings object (7); text_rules the atari_mem offset of the text rules table. */
enum {
    left_offset = 16, top_offset = 18, width_offset = 20, height_offset = 22,
    logo_left = 22, logo_high = 210, logo_low = 83,
    number_item = 0x79, label_format = 0x4b, label_value = 0x29, label_item = 14,
    grow_small = 18, grow_large = 20, main_header = 34, header_shift = 16, small_margin = 8,
    state_one = 0x20, state_two = 0x10, grow_height = 7, parameter_margin = 19,
    flags_margin = 25, track_margin = 48, number_margin = 24, line_style = 7,
    dotted = 0x5555, init_task = 19, song_task = 9, default_offset = 0x86,
    repaint_request = 0x45, header_mask = 0x10, column_mask_only = 0x40,
    clear_flag = 8, notepad_offset = 0xe58, text_rules = 0x34a64
};

static short dimension(short item, int offset)
{
    return (short)be_read16(main_tree() + item * item_size + offset);
}

/* The loader logo occupies a blank sixth row. The timer may have to
   restore it after the main WM_REDRAW path has already returned. */
void draw_pending_arrange_logo(void)
{
    if (!st_word(st_main_drawn_word))
        return;
    if (!st_word(st_arrange_view_word)) {
        unsigned char *logo = st_read_pointer(st_cell_pointer(st_logo_ptr));
        int offset = st_word(st_resolution_word) == high_resolution ? logo_high : logo_low;
        be_write16(logo + left_offset, (uint16_t)(st_word(st_work_x_word) + logo_left));
        be_write16(logo + top_offset, (uint16_t)(st_word(st_work_y_word) + offset));
        redraw_work_area();
        objc_draw((struct OBJECT *)logo, 0, gem_depth, st_word(st_work_x_word), st_word(st_work_y_word),
                  st_word(st_work_width_word), st_word(st_work_height_word));
    }
    st_put_word(st_main_drawn_word, 0);
}

/* Outside high resolution: hides some rows, shrinks the track flags and changes object states so the
   main page and editor fit the lower screen. */
static void compact_layout(void)
{
    static const short items[] = {0x18, 0x19, 0x1a, 0x1b, 0x1d};
    object_list_hide(main_tree(), atari_mem + st_hidden_rows_words);
    short height = (short)(dimension(track_flags, height_offset) - small_margin);
    st_put_word(st_main_layout_word, height);
    be_write16(main_tree() + track_flags * item_size + height_offset, (uint16_t)height);
    object_list_change_state(state_one, main_tree(), atari_mem + st_main_states_words);
    object_list_change_state(state_two, main_tree(), atari_mem + st_main_states_words);
    object_list_change_state(state_one, editor_tree(), atari_mem + st_editor_states_words);
    object_list_change_state(state_two, editor_tree(), atari_mem + st_editor_states_words);
    for (size_t index = 0; index < sizeof items / sizeof items[0]; ++index)
        object_move_resize(items[index], 0, 0, st_cell_pointer(st_fourth_tree_ptr), 0, grow_height);
}

/* One-time adjustment of the resource trees, run while st_main_layout_word is still -1. */
static void initial_layout(void)
{
    object_list_set_disabled(st_cell_pointer(st_menu_tree_ptr), atari_mem + st_editor_menu_words);
    draw_parameter_field(label_value, label_format, st_word(st_track_number_x_word),
                         st_word(st_track_number_y_word), 0, 0);
    unsigned char *editor = editor_tree();
    short width = dimension(2, width_offset);
    st_put_word(st_main_layout_word, width);
    be_write16(editor + item_size + width_offset, (uint16_t)width);
    st_write_pointer(atari_mem + st_page_screen_ptr, Logbase());
    draw_parameter_field(3, label_format, st_word(st_track_label_x_word), st_word(st_track_label_y_word), 0, 0);
    short height = (short)(be_read16(editor + item_size + height_offset) + grow_small);
    st_put_word(st_main_layout_word, height);
    be_write16(editor + item_size + height_offset, (uint16_t)height);
    set_decoded(st_preview_object_ptr, arrange_object);
    Setscreen(st_cell_pointer(st_saved_screen_ptr), st_pointer(UINT32_MAX), -1);
    svc_2E(init_task);
    svc_2E(1);
    Setscreen(st_cell_pointer(st_page_screen_ptr), st_pointer(UINT32_MAX), -1);
    object_move_resize(0, 0, 0, st_cell_pointer(st_eleventh_tree_ptr), grow_small, 0);
    object_move_resize(3, 0, 0, st_cell_pointer(st_eleventh_tree_ptr), grow_small, 0);
    object_move_resize(1, 0, 0, st_cell_pointer(st_eleventh_tree_ptr), grow_large, 0);
    if (st_word(st_resolution_word) == high_resolution) {
        object_move_resize(main_header, 0, header_shift, main_tree(), 0, 0);
        object_move_resize(2, 0, small_margin, main_tree(), 0, 0);
    } else {
        compact_layout();
    }
    unchanged_settings_hook();
}

static void item_position(short item, enum st_cell left, enum st_cell top)
{
    objc_offset((struct OBJECT *)main_tree(), item, atari_mem + left, atari_mem + top);
    st_put_word(top, st_word(top) + st_word(st_baseline_word));
}

static void position_box(short item, enum st_cell left, enum st_cell top, enum st_cell right, enum st_cell bottom)
{
    item_position(item, left, top);
    st_put_word(right, st_word(left) + dimension(item, width_offset));
    st_put_word(bottom, st_word(top) + dimension(item, height_offset));
}

/* 0x122D86 layout_main_screen */
void layout_main_screen(void)
{
    if (st_word(st_main_layout_word) == -1)
        initial_layout();
    object_set_position(0, st_word(st_work_x_word), st_word(st_work_y_word), main_tree());
    item_position(track_list, st_parameter_x_word, st_track_y_word);
    st_put_word(st_track_flags_x_word, parameter_left(-flags_margin));
    st_put_word(st_parameter_x_word, parameter_left(parameter_margin));
    st_put_word(st_main_text_y_word, st_word(st_track_y_word));
    st_put_word(st_track_width_word, dimension(track_list, width_offset) + 1);
    set_text_metrics();
    item_position(first_parameter_item, st_track_label_x_word, st_track_label_y_word);
    st_put_word(st_track_label_x_word, st_word(st_track_label_x_word) + track_margin);
    item_position(number_item, st_track_number_x_word, st_track_number_y_word);
    st_put_word(st_track_number_x_word, st_word(st_track_number_x_word) + number_margin);
    item_position(tempo_options, st_meter_x_word, st_meter_y_word);
    st_put_word(st_meter_y_word, st_word(st_meter_y_word) - 1);
    position_box(bars_item, st_position_left_word, st_position_top_word,
                 st_position_right_word, st_position_bottom_word);
    position_box(time_item, st_secondary_left_word, st_secondary_top_word,
                 st_secondary_right_word, st_secondary_bottom_word);
    int gap = st_word(st_resolution_word) == high_resolution ? small_margin : 1;
    st_put_word(st_main_dialog_x_word, st_word(st_work_x_word));
    st_put_word(st_main_dialog_y_word, st_word(st_work_y_word) + 2 * st_word(st_font_height_word) + gap);
    object_set_position(1, st_word(st_work_x_word), st_word(st_main_dialog_y_word), editor_tree());
    vsf_interior(st_word(st_vdi_word), 1);
    vsf_style(st_word(st_vdi_word), 4);
    vsl_udsty(st_word(st_vdi_word), dotted);
    vsl_type(st_word(st_vdi_word), line_style);
    position_editor_list();
    st_put_word(st_saved_page_word, 0);
    st_put_word(st_redraw_depth_word, 1);
    if (st_word(st_layout_pending_word)) {
        st_put_word(st_layout_pending_word, 0);
        svc_2E(song_task);
        st_put_word(st_score_active_word, 0);
        st_put_word(st_matrix_enabled_word, 1);
        set_decoded(st_relocate_ptr, edit_lock);
        be_write32(st_cell_pointer(st_loader_ptr), (uint32_t)st_long(st_song_block_ptr));
        new_song();
    }
}

/* 0x1231A8 draw_main_work_area */
void draw_main_work_area(short left, short top, short width, short height)
{
    if (st_word(st_screen_flags_word) & clear_flag)
        st_put_word(st_screen_flags_word, 0);
    layout_main_screen();
    if (!st_word(st_screen_flags_word) && !st_word(st_dialog_redraw_word))
        objc_draw((struct OBJECT *)main_tree(), 0, gem_depth, left, top, width, height);
    st_put_word(st_dialog_redraw_word, 0);
    if (st_word(st_list_dirty_word)) {
        st_put_word(st_list_dirty_word, 0);
        redraw_work_area();
    }
    draw_tempo_value();
    redraw_main_page(st_word(st_screen_flags_word));
    draw_track_info_line(-1, atari_mem + st_song_name_byte);
    st_write_pointer(atari_mem + st_text_rules_ptr, atari_mem + text_rules);
    st_put_word(st_screen_flags_word, 0);
    draw_pending_arrange_logo();
    st_put_word(st_screen_flags_word, 0);
    if (!st_word(st_menus_enabled_word) && st_word(st_notepad_pending_word)) {
        st_put_word(st_notepad_pending_word, 0);
        if (!st_word(st_score_active_word))
            draw_main_field_value(label_value, label_format, label_item, 0);
    }
    /* A loaded song whose notepad starts with '!' shows its notepad. */
    if (st_word(st_loading_song_word)) {
        unsigned char *settings = st_pointer((uint32_t)svc_15(object_header, settings_object));
        if (settings[notepad_offset] == '!') {
            st_put_word(st_loading_song_word, 0);
            st_put_word(st_screen_flags_word, 0);
            notepad_dialog();
        }
    }
}

/* 0x1232F6 redraw_main_page_callback */
void redraw_main_page_callback(void)
{
    redraw_main_page(0);
}

/* 0x123300 redraw_main_page
   Flags: 0x40 tracks and column only; 2 the arrange list, alone unless 4 is set too; 4 the work area
   and pattern number; 0 or 0x10 also the header rows and position fields. A changed arrange list
   always gets a full redraw. */
void redraw_main_page(short flags)
{
    set_decoded(st_page_request_ptr, repaint_request);
    vswr_mode(st_word(st_vdi_word), 1);
    if (st_word(st_editor_open_word) == 1) {
        redraw_editor();
        return;
    }
    if (st_word(st_editor_open_word))
        return;
    uint32_t events = (uint32_t)svc_15(object_header, arrange_object);
    if ((uint32_t)st_long(st_object_events_ptr) != events) {
        st_put_long(st_object_events_ptr, (long)events);
        st_set_cursor(events);
        flags = 0;
    }
    if (flags & column_mask_only) {
        redraw_tracks_and_column();
        return;
    }
    if (flags & 2) {
        redraw_editor_in_play_mode();
        if (!(flags & 4))
            return;
    }
    if (flags & 4)
        redraw_work_area();
    else
        st_put_word(st_redraw_depth_word, full_redraw);
    redraw_tracks_and_parameters();
    draw_free_events();
    if (flags & 4) {
        draw_main_field_value(st_word(st_selected_pattern_word), 1, pattern_item, 0);
    } else if (!flags || (flags & header_mask)) {
        set_decoded(st_header_request_ptr, 4);
        redraw_editor_in_play_mode();
        draw_time_format_label();
        draw_header_rows();
        draw_position_fields();
        draw_text_in_box(st_word(st_meter_x_word), st_word(st_meter_y_word), atari_mem + st_empty_track_text + 1);
        be_write16(st_cell_pointer(st_default_data_ptr) + default_offset, 1);
        refresh_default_event_pointer();
    }
}
