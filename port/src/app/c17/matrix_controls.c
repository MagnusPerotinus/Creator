/* Display selection, keyboard commands and pitch highlighting. */
#include "matrix.h"

/* hyper_menu and matrix_menu are menu items (menu_items.h); matrix_option is the editor tree object
   disabled while the matrix is off. remove_box ... place_box are draw_note_bar_area actions. */
enum {
    matrix_mode = 4,
    hyper_menu = 0x99,
    matrix_menu = 0x9a,
    matrix_option = 0x24,
    disabled = 8,
    gem_depth = 8,
    right_inset = 55,
    lower_margin = 30,
    remove_box = 0,
    track_mouse = 1,
    reset_box = 2,
    invert_box = 0x3c,
    place_box = 0x46,
    mouse_margin = 16,
    box_top = 15,
    box_bottom = 21,
    max_zoom = 9,
    zoom_key = 0x6000,
    pitch_key = 0x1e00,
    repeat_delay = 11,
    repeat_rate = 6
};

/* 0x121B7A editor_display_mode_index
   4 for the matrix, else bit 1 hyper editor and bit 0 score. */
short editor_display_mode_index(void)
{
    if (st_word(st_matrix_enabled_word))
        return matrix_mode;
    return (short)((st_word(st_hyper_enabled_word) ? 2 : 0) | (st_word(st_score_active_word) != 0));
}

/* 0x1220D6 toggle_menu_check */
void toggle_menu_check(short item, void *option)
{
    bool enabled = !be_read16(option);
    be_write16(option, enabled);
    if (enabled)
        menu_check_item(item, st_cell_pointer(st_menu_tree_ptr));
    else
        object_clear_crossed(item, st_cell_pointer(st_menu_tree_ptr));
}

/* 0x121C62 toggle_matrix_display */
void toggle_matrix_display(void)
{
    short mode = editor_display_mode_index();
    be_write16(atari_mem + st_mode_rows_word + mode * 2, (uint16_t)st_word(st_visible_rows_word));
    toggle_menu_check(matrix_menu, atari_mem + st_matrix_enabled_word);
    void *tree = st_cell_pointer(st_editor_tree_ptr);
    bool active = st_word(st_matrix_enabled_word) != 0;
    object_change_state_bits((short)!active, matrix_option, disabled, tree);
    bool hyper = st_word(st_hyper_enabled_word) != 0;
    if (active && hyper)
        toggle_menu_check(hyper_menu, atari_mem + st_hyper_enabled_word);
    if (st_word(st_editor_open_word) == 1) {
        short left = st_word(st_work_x_word);
        short width = st_word(st_work_width_word);
        objc_draw(tree, matrix_option, gem_depth, left, st_word(st_work_y_word), width, st_word(st_work_height_word));
        if (!hyper) {
            left = st_word(st_grid_left_word);
            width = (short)(st_word(st_editor_right_word) - right_inset);
        }
        redraw_event_list_area(left, st_word(st_grid_top_word), width,
                               (short)(st_word(st_grid_bottom_word) + lower_margin));
    } else if (!st_word(st_score_active_word)) {
        st_put_word(st_saved_page_word, 0);
    }
}

static void invert_pitch(void)
{
    if (st_word(st_mouse_y_word) >= st_word(st_grid_bottom_word) - mouse_margin)
        hide_mouse();
    short handle = st_word(st_vdi_word);
    vswr_mode(handle, xor_mode);
    vr_recfl(handle, atari_mem + st_box_left_word);
    restore_mouse_shape(vswr_mode(handle, replace_mode));
}

static void place_pitch(short pitch)
{
    int left = st_word(st_grid_left_word) + (pitch - st_word(st_first_pitch_word)) * char_width;
    int bottom = st_word(st_grid_bottom_word);
    matrix_rectangle(atari_mem + st_box_left_word, left + 2, bottom + box_top,
                     left + char_width - 1, bottom + box_bottom);
    st_put_word(st_box_pitch_word, pitch);
}

/* 0x12B3AA draw_note_bar_area
   The pitch box under the matrix keyboard, drawn in XOR: remove it, invert it, place it, or (reset_box,
   track_mouse) move it to the pitch under the mouse. */
void draw_note_bar_area(short action)
{
    switch (action) {
    case remove_box:
        if (st_word(st_box_visible_word) == 1) {
            st_put_word(st_box_visible_word, 0);
            invert_pitch();
        }
        return;
    case invert_box:
        invert_pitch();
        return;
    case place_box:
        place_pitch(st_word(st_box_pitch_word));
        return;
    case reset_box:
        st_put_word(st_box_visible_word, 0);
        break;
    case track_mouse:
        break;
    default:
        return;
    }
    short pitch = note_bar_column_at_mouse();
    if (pitch < 0 || st_word(st_mouse_y_word) < st_word(st_grid_top_word)) {
        draw_note_bar_area(remove_box);
        return;
    }
    if (st_word(st_box_visible_word) == 1) {
        if (pitch == st_word(st_box_pitch_word))
            return;
        invert_pitch();
    }
    st_put_word(st_box_visible_word, 1);
    /* D3 carries the selected pitch into the original 0x46 branch. */
    place_pitch(pitch);
    invert_pitch();
}

static void repeat_key(void)
{
    Kbrate(repeat_delay, repeat_rate);
}

/* Matrix keys by Atari scan code, plus 1 when a modifier is held: 0x60 (the < > key) zooms in, with a
   modifier out; 0x1E (A) moves the keyboard an octave down, with a modifier up (at most to middle C);
   keypad ( and ) page by a bar, with a modifier they scroll the note view. */
static void matrix_key_press(void)
{
    int key = st_word(st_scan_word) + (st_word(st_event_keys_word) != 0);
    short first = st_word(st_first_pitch_word);
    short zoom = st_word(st_zoom_index_word);
    switch (key) {
    case zoom_key:
    case zoom_key + 1:
        if (key == zoom_key && zoom < max_zoom)
            st_put_word(st_zoom_index_word, zoom + 1);
        if (key != zoom_key && zoom > 0)
            st_put_word(st_zoom_index_word, zoom - 1);
        refresh_grid();
        compute_matrix_time_range(matrix_start());
        if (decoded(st_step_mode_ptr) && ensure_matrix_position_visible(position()))
            return;
        break;
    case previous_page:
    case next_page: {
        position_to_bar(matrix_origin() + matrix_start());
        long bar = st_long(st_bar_ticks_long);
        compute_matrix_time_range(matrix_start() + (key == next_page ? bar : -bar));
        refresh_grid();
        break;
    }
    case pitch_key:
    case pitch_key + 1:
        if (key == pitch_key && first >= octave)
            st_put_word(st_first_pitch_word, first - octave);
        if (key != pitch_key && first < middle_c)
            st_put_word(st_first_pitch_word, first + octave);
        st_put_word(st_matrix_refresh_word, keyboard_refresh);
        break;
    case previous_page + 1:
    case next_page + 1:
        repeat_key();
        scroll_matrix_note_view((short)(key == next_page + 1));
        return;
    default:
        return;
    }
    repeat_key();
    redraw_matrix_note_view();
}

/* 0x12B504 matrix_editor_click */
void matrix_editor_click(short action)
{
    st_run_cursor(st_decode_callback);
    if (decoded(st_flags_ptr))
        return;
    /* Notification numbers come from the dispatch table at 0x12B548. */
    enum { move_cursor = 3, new_note = 5, changed_note = 6, layout = 18, locate = 19 };
    switch (action) {
    case 0:
    case move_cursor:
        if (decoded(st_step_mode_ptr))
            ensure_matrix_position_visible(position());
        break;
    case 1:
        if (!ensure_matrix_position_visible(position()))
            redraw_matrix_note_view();
        break;
    case 2:
        redraw_matrix_note_column(decoded(st_note_ptr));
        redraw_matrix_note_column(st_word(st_prior_note_word));
        break;
    case new_note:
    case changed_note:
        redraw_matrix_note_column(decoded(st_note_ptr));
        break;
    case editor_click:
        matrix_mouse_click(decoded(st_step_mode_ptr));
        break;
    case matrix_key:
        matrix_key_press();
        break;
    case layout:
        compute_matrix_time_range(matrix_start());
        st_put_word(st_matrix_refresh_word, keyboard_refresh);
        break;
    case locate:
        compute_matrix_time_range(position());
        break;
    default:
        break;
    }
}
