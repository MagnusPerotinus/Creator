/* GEM messages, timer, button and key handling for the main window. */
#include "page_focus.h"

/* evnt_multi flags (MU_KEYBD, MU_BUTTON, MU_MESAG, MU_TIMER), AES message types (MN_SELECTED,
   WM_REDRAW ... WM_NEWTOP; save_page 99 is the program's own), wind_get/wind_set fields (WF_TOP,
   WF_WORKXYWH, WF_CURRXYWH) and the window's component flags. */
enum {
    key_event = 1, button_event = 2, message_event = 16, timer_event = 32,
    menu_selected = 10, redraw = 20, topped = 21, closed = 22, fulled = 23,
    arrowed = 24, vertical_slide = 26, sized = 27, moved = 28, new_top = 29, save_page = 99,
    window_top = 10, work_area = 4, outer_area = 5, window_kind = 0x1ef,
    window_unit = 16, window_mask = 0xfff0, minimum_width = 220, minimum_height = 185,
    scan_mask = 0xff00, scan_threshold = 0x300, low_scan_request = 9, key_request = 8, repeat_delay = 11
};

static bool main_on_top(void)
{
    return st_word(st_top_window_word) == st_word(st_main_window_word);
}

static void query_top(void)
{
    unsigned char spare[2] = {0};
    wind_get(st_word(st_main_window_word), window_top, atari_mem + st_top_window_word, spare, spare, spare);
}

/* Sized or moved: snap x and width to 16 pixels, keep a minimum size (doubled height outside
   medium resolution) and lay the main page out again. */
static void resize_window(void)
{
    short width = (short)(st_word(st_redraw_width_word) & window_mask);
    if (width > (short)(st_word(st_desk_w_word) - window_unit))
        width = st_word(st_desk_w_word);
    st_put_word(st_redraw_width_word, width < minimum_width ? minimum_width : width);
    short minimum = st_word(st_resolution_word) == 1 ? minimum_height : 2 * minimum_height;
    if (st_word(st_redraw_height_word) < minimum)
        st_put_word(st_redraw_height_word, minimum);
    st_put_word(st_redraw_x_word, st_word(st_redraw_x_word) & window_mask);
    if (st_word(st_editor_open_word))
        return;
    wind_set(st_word(st_main_window_word), outer_area, st_word(st_redraw_x_word), st_word(st_redraw_y_word),
             st_word(st_redraw_width_word), st_word(st_redraw_height_word));
    wind_get(st_word(st_main_window_word), work_area, atari_mem + st_work_x_word, atari_mem + st_work_y_word,
             atari_mem + st_work_width_word, atari_mem + st_work_height_word);
    redraw_work_area();
    redraw_after_resize();
}

static void toggle_full_window(void)
{
    if (st_word(st_editor_open_word))
        return;
    bool full = st_word(st_window_is_full_word) != 0;
    if (!full) {
        wind_calc(0, window_kind, st_word(st_work_x_word), st_word(st_work_y_word), st_word(st_work_width_word),
                  st_word(st_work_height_word), atari_mem + st_normal_x_word, atari_mem + st_normal_y_word,
                  atari_mem + st_normal_width_word, atari_mem + st_normal_height_word);
    }
    short left = st_word(full ? st_normal_x_word : st_desk_x_word);
    short top = st_word(full ? st_normal_y_word : st_desk_y_word);
    short width = st_word(full ? st_normal_width_word : st_desk_w_word);
    short height = st_word(full ? st_normal_height_word : st_desk_h_word);
    wind_calc(1, window_kind, left, top, width, height, atari_mem + st_work_x_word, atari_mem + st_work_y_word,
              atari_mem + st_work_width_word, atari_mem + st_work_height_word);
    wind_set(st_word(st_main_window_word), outer_area, left, top, width, height);
    redraw_work_area();
    redraw_after_resize();
    st_put_word(st_window_is_full_word, st_word(st_window_is_full_word) ^ 1);
}

/* Quit and menu handlers can close the application before the update ends. */
static bool handle_message(void)
{
    short handle = st_word(st_message_handle_word);
    short value = st_word(st_redraw_x_word);
    switch (st_word(st_event_message_word)) {
    case menu_selected:
        if (main_on_top())
            menu_command(handle, value);
        if (!st_word(st_running_word))
            return false;
        menu_tnormal((void *)st_cell_pointer(st_menu_tree_ptr), handle, 1);
        break;
    case arrowed:
        page_editor_cursor(value);
        break;
    case vertical_slide:
        scroll_to_slider(value);
        break;
    case redraw:
        redraw_open_windows();
        break;
    case topped:
    case new_top:
        wind_set(handle, window_top, 0, 0, 0, 0);
        query_top();
        redraw_work_area();
        break;
    case sized:
    case moved:
        resize_window();
        break;
    case fulled:
        toggle_full_window();
        break;
    case closed:
        quit_program(1);
        return st_word(st_running_word) != 0;
    case save_page:
        if (handle == 1)
            save_page_screen();
        break;
    default:
        break;
    }
    return true;
}

static void handle_key(void)
{
    st_put_word(st_clicks_word, 1);
    st_put_word(st_field_input_word, keyboard_input);
    st_put_word(st_key_code_word, key_character());
    short scan = (short)(st_word(st_event_key_code_word) & scan_mask);
    st_put_word(st_scan_word, scan);
    if (!decoded(st_transpose_ptr))
        set_decoded(st_transpose_ptr, scan < scan_threshold ? low_scan_request : key_request);
    dispatch_page_key();
    Kbrate(repeat_delay, 3);
}

static short wait_for_event(void)
{
    short mask = (short)(st_word(st_window_redraw_word) | key_event | button_event | message_event);
    /* Up to two clicks of the left button. */
    return evnt_multi(mask, 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                      atari_mem + st_event_message_word, st_word(st_event_wait_word), 0,
                      atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word,
                      atari_mem + st_mouse_buttons_word, atari_mem + st_event_keys_word,
                      atari_mem + st_event_key_code_word, atari_mem + st_clicks_word);
}

/* 0x12F506 main_event_loop */
short main_event_loop(void)
{
    do {
        short events = wait_for_event();
        wind_update(1);
        st_put_word(st_field_input_word, 0);
        st_put_word(st_clicks_word, 1);
        if ((events & message_event) && !handle_message())
            return 0;
        if (events & timer_event) {
            if (main_on_top())
                timer_tick();
            else
                query_top();
        }
        /* Concurrent button and timer events each advance the UI once. */
        if (events & button_event)
            timer_tick();
        if (events & key_event)
            handle_key();
        wind_update(0);
    } while (st_word(st_running_word));
    return 0;
}
