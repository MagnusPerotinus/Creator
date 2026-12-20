/* GEM events, key translation and the 200 Hz page timers. */
#include "page_focus.h"

enum {
    ticks_200hz = 0x4ba,        /* TOS system variable _hz_200 */
    /* evnt_multi flags MU_KEYBD, MU_BUTTON, MU_MESAG, MU_TIMER. */
    key_event = 1,
    button_event = 2,
    message_event = 16,
    timer_event = 32,
    menu_selected = 10,         /* AES message MN_SELECTED */
    menu_input = 4,             /* st_field_input_word: a menu title was chosen */
    steady_frame = 99,          /* st_page_refresh_word value that stops the focus frame blinking */
    max_polls = 100000,
    dotted_pattern = 0x5555,
    user_line = 7,              /* VDI USERLINE */
    character_mask = 0xff,
    scan_mask = 0xff00,
    ascii_limit = 0x80,
    frame_right_margin = 16,
    frame_left_margin = 32,
    /* Idle timer events between frame blinks while stopped and while the sequencer runs. */
    stopped_interval = 70,
    running_interval = 50,
    repeat_delay = 30,          /* idle events before a held button starts repeating */
    scan_threshold = 0x300,
    low_scan_request = 9,
    key_request = 8
};

/* 0x102FC8 read_system_ticks */
long read_system_ticks(void)
{
    enter_supervisor();
    long ticks = (long)be_read32(atari_sysvars + ticks_200hz);
    leave_supervisor();
    return ticks;
}

/* 0x102FE0 start_wait_timer */
void start_wait_timer(void)
{
    st_put_long(st_wait_timer_start_long, read_system_ticks());
}

/* 0x102FEC within_time */
short within_time(short duration)
{
    long now = read_system_ticks();
    /* The ST adds in 32 bits and then makes a signed comparison. */
    uint32_t deadline = (uint32_t)st_long(st_wait_timer_start_long) + (uint32_t)duration;
    return (short)(now < (long)deadline);
}

/* 0x10300C wait_timer_passed */
void wait_timer_passed(short duration)
{
    /* The original also returns when the clock has stopped. */
    for (int attempts = 0; attempts < max_polls; ++attempts) {
        if (!within_time(duration))
            break;
    }
}

/* 0x103194 set_default_fill_style */
void set_default_fill_style(void)
{
    short handle = st_word(st_vdi_word);
    vsf_interior(handle, 1);
    vsf_style(handle, 4);
    vsl_udsty(handle, dotted_pattern);
    vsl_type(handle, user_line);
}

/* 0x1031D2 poll_until_mouse_released */
void poll_until_mouse_released(void)
{
    while (st_word(st_mouse_buttons_word))
        read_mouse();
}

/* 0x130084 key_character */
short key_character(void)
{
    short key = (short)(st_word(st_event_key_code_word) & character_mask);
    if (key >= ascii_limit || st_word(st_desktop_application_index_word))
        return key;
    if (pc_isupper(key))
        key += 'a' - 'A';
    if ((st_word(st_event_keys_word) & shift_keys) && pc_islower(key))
        key -= 'a' - 'A';
    return key;
}

/* Toggles the focus frame; the mouse is hidden first when it is near the frame. */
static void blink_frame(void)
{
    short mouse_x = st_word(st_mouse_x_word);
    short mouse_y = st_word(st_mouse_y_word);
    short shape = (short)(st_word(st_frame_right_word) + frame_right_margin);
    if (mouse_x < shape && mouse_x > (short)(st_word(st_frame_left_word) - frame_left_margin)) {
        shape = (short)(2 * st_word(st_font_height_word));
        if (mouse_y > (short)(st_word(st_frame_top_word) - shape) && mouse_y < st_word(st_frame_bottom_word))
            shape = hide_mouse();
    }
    if (st_word(st_page_refresh_word) != steady_frame)
        shape = draw_frame_and_check_dongle(2, 2, 0, 0, 0, 0);
    restore_mouse_shape(shape);
}

/* 0x102EFC update_page_wait_frame */
void update_page_wait_frame(void)
{
    short elapsed = (short)(st_word(st_page_wait_counter_word) + 1);
    st_put_word(st_page_wait_counter_word, elapsed);
    if (elapsed >= stopped_interval || (elapsed >= running_interval && decoded(st_run_ptr))) {
        st_put_word(st_page_wait_counter_word, 0);
        blink_frame();
    }
    short timeout = st_word(st_digit_timeout_word);
    if (timeout)
        st_put_word(st_digit_timeout_word, (short)(timeout - 1));
}

static short next_page_event(void)
{
    return evnt_multi(key_event | button_event | message_event | timer_event, 2, 1, 1,
                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, atari_mem + st_event_message_word, 0, 0,
                      atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word,
                      atari_mem + st_mouse_buttons_word, atari_mem + st_event_keys_word,
                      atari_mem + st_event_key_code_word, atari_mem + st_clicks_word);
}

static void accept_key(void)
{
    st_put_word(st_key_code_word, key_character());
    short code = st_word(st_event_key_code_word);
    st_put_word(st_scan_word, (short)(code & scan_mask));
    /* Loader request and transpose share the same service word. */
    if (!decoded(st_transpose_ptr))
        set_decoded(st_transpose_ptr, code < scan_threshold ? low_scan_request : key_request);
    st_put_word(st_clicks_word, 1);
    st_put_word(st_field_input_word, keyboard_input);
}

/* Counts down the auto-repeat delay of a held button; the first press after a release may count
   as a double click. Returns true when the press should be handled now. */
static bool mouse_ready(void)
{
    st_put_word(st_field_input_word, mouse_input);
    start_wait_timer();
    short delay = st_word(st_page_mouse_word);
    if (delay) {
        st_put_word(st_page_mouse_word, (short)(delay - 1));
        return false;
    }
    long now = st_long(st_wait_timer_start_long);
    long elapsed = (long)((uint32_t)now - (uint32_t)st_long(st_page_event_start_long));
    short repeat = st_word(st_mouse_repeat_counter_word);
    st_put_word(st_clicks_word, repeat && elapsed < st_long(st_double_click_ticks_long) ? 2 : 1);
    st_put_word(st_mouse_repeat_counter_word, 0);
    st_put_long(st_page_event_start_long, now);
    st_put_word(st_page_mouse_word, repeat);
    return true;
}

/* 0x103030 wait_page_event
   Waits for a key, menu message or mouse press and sets st_field_input_word to the input kind. */
void wait_page_event(void)
{
    for (;;) {
        short events = next_page_event();
        st_put_word(st_field_input_word, 0);
        if (events & key_event) {
            accept_key();
            return;
        }
        if (events & message_event) {
            if (st_word(st_event_message_word) == menu_selected)
                st_put_word(st_field_input_word, menu_input);
            return;
        }
        /* The timer samples the actual mouse, even after a button event. */
        if (!(events & timer_event))
            continue;
        /* Holding Control reports mouse input on every timer event, without a button. */
        if (st_word(st_event_keys_word) & control_key) {
            st_put_word(st_field_input_word, mouse_input);
            return;
        }
        read_mouse();
        if (!st_word(st_mouse_buttons_word)) {
            st_put_word(st_page_mouse_word, 0);
            st_put_word(st_mouse_repeat_counter_word, st_word(st_page_wait_word) ? 2 : repeat_delay);
            update_page_wait_frame();
            st_put_word(st_field_input_word, idle_input);
            return;
        }
        if (mouse_ready())
            return;
    }
}
