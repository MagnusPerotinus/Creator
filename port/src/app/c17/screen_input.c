/* GEM supplies the coordinates. The loader supplies the physical buttons
   in the opposite bit order to the field editor. */
#include "song_panel.h"

/* mouse_off, mouse_on, busy_cursor: graf_mouse M_OFF, M_ON, BUSY_BEE. console_device: BIOS CON.
   message_delay: 200 Hz ticks to wait after a key message to the loader. title_marker: shortcut
   table bytes from 220 start a menu title (byte - 220). remote_command: main page button run
   by the remote key. */
enum {
    mouse_off = 256, mouse_on = 257, busy_cursor = 2,
    repeat_slow = 16, repeat_fast = 2, console_device = 2, carriage_return = 13,
    command_byte = 3, message_delay = 30, title_marker = 220, scan_shift = 8,
    remote_command = 42
};

/* 0x12EB96 read_mouse */
short read_mouse(void)
{
    vq_mouse(st_word(st_vdi_word), atari_mem + st_mouse_buttons_word,
             atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word);
    /* The buttons come from the loader (svc_12 block); swap bits 0 and 1 so 1 = left, 2 = right. */
    short buttons = decoded(st_svc12_ae_ptr);
    short swapped = (short)(((buttons & 2) >> 1) | ((buttons & 1) << 1));
    st_put_word(st_mouse_buttons_word, swapped);
    return swapped;
}

/* 0x12EBD0 read_shift_state */
short read_shift_state(void)
{
    vq_key_s(st_word(st_vdi_word), atari_mem + st_event_keys_word);
    return st_word(st_event_keys_word);
}

/* 0x12EE12 hide_mouse
   st_mouse_hide_word: 0 shown, 1 hidden here (restore_mouse_shape shows it again); state 2
   hides it with v_hide_c and becomes 3, which restore_mouse_shape leaves alone. */
short hide_mouse(void)
{
    short state = st_word(st_mouse_hide_word);
    if (!state) {
        short previous = graf_mouse(mouse_off, NULL);
        st_put_word(st_mouse_hide_word, 1);
        return previous;
    }
    if (state == 2) {
        v_hide_c(st_word(st_vdi_word));
        st_put_word(st_mouse_hide_word, 3);
        return 0;
    }
    return state;
}

/* 0x12EE48 restore_mouse_shape */
short restore_mouse_shape(short previous)
{
    if (st_word(st_mouse_hide_word) == 1) {
        previous = graf_mouse(mouse_on, NULL);
        st_put_word(st_mouse_hide_word, 0);
    }
    return previous;
}

/* 0x123D22 show_busy_mouse */
short show_busy_mouse(void)
{
    return restore_mouse_shape(graf_mouse(busy_cursor, NULL));
}

/* 0x121D62 wait_mouse_press */
void wait_mouse_press(short delay)
{
    for (uint16_t remaining = (uint16_t)delay; remaining; --remaining) {
        if (read_mouse())
            break;
    }
}

static void reset_repeat(void)
{
    st_put_word(st_mouse_repeat_counter_word, st_word(st_page_wait_word) ? repeat_fast : repeat_slow);
    st_put_word(st_page_mouse_word, 0);
    short top = st_word(st_mouse_y_word);
    if (top != st_word(st_repeat_y_word)) {
        st_put_word(st_repeat_y_word, top);
        restore_mouse_shape(top);
    }
}

/* 0x1035CA poll_mouse_button_repeat
   Auto-repeat for a held button on the main page: after the first click it waits a delay of polls,
   then clicks on every poll.
   Returns 1 when a click was dispatched. */
short poll_mouse_button_repeat(void)
{
    if (!read_mouse()) {
        reset_repeat();
        return 0;
    }
    long now = read_system_ticks();
    st_put_long(st_wait_timer_start_long, now);
    short wait = st_word(st_page_mouse_word);
    if (wait) {
        st_put_word(st_page_mouse_word, wait - 1);
        return 0;
    }
    short repeat = st_word(st_mouse_repeat_counter_word);
    if (repeat == repeat_slow - 1)
        repeat = 0;
    else if (repeat > 0)
        --repeat;
    st_put_word(st_mouse_repeat_counter_word, repeat);
    st_put_word(st_page_mouse_word, repeat);
    long elapsed = (long)((uint32_t)now - (uint32_t)st_long(st_page_event_start_long));
    st_put_word(st_clicks_word, repeat && elapsed < st_long(st_double_click_ticks_long) ? 2 : 1);
    st_put_long(st_page_event_start_long, now);
    main_page_mouse_click();
    return 1;
}

/* 0x114C9C poll_return_key
   A key on the console counts as a mouse button: Return as the left button, any other as the right. */
void poll_return_key(void)
{
    read_mouse();
    if (Bconstat(console_device))
        st_put_word(st_mouse_buttons_word, (Bconin(console_device) & UINT8_MAX) == carriage_return ? 1 : 2);
}

/* 0x1135AC dispatch_remote_button */
void dispatch_remote_button(void)
{
    set_decoded(st_remote_button_ptr, 0);
    if (decoded(st_remote_key_ptr) && !st_word(st_editor_open_word))
        main_button_command(remote_command);
}

/* 0x122192 dispatch_page_key */
void dispatch_page_key(void)
{
    begin_input_driver_interval();
    forward_key_to_loader();
    if (!st_word(st_editor_open_word)) {
        run_main_key_checks();
        key_command();
    } else if (st_word(st_editor_open_word) == 1) {
        handle_editor_key_and_remember_end();
    }
    end_input_driver_interval();
}

/* 0x122B34 send_key_message_and_wait */
void send_key_message_and_wait(char key, void *message)
{
    ((unsigned char *)message)[command_byte] = (unsigned char)key;
    start_wait_timer();
    post_key_message_to_loader(message);
    wait_timer_passed(message_delay);
}

/* 0x12FBAC menu_check_item */
void menu_check_item(short item, void *tree)
{
    object_set_state_bits(item, 4, tree); /* CHECKED */
}

/* 0x12210A toggle_byte_menu_option */
void toggle_byte_menu_option(short item, void *option)
{
    unsigned char *enabled = option;
    *enabled = !*enabled;
    if (*enabled)
        menu_check_item(item, st_cell_pointer(st_menu_tree_ptr));
    else
        object_clear_crossed(item, st_cell_pointer(st_menu_tree_ptr));
}

/* 0x122CDA dispatch_menu_shortcut
   Looks up the key's scan code (high byte) in the shortcut table of (scan, menu item) pairs and
   runs the menu item unless it is disabled. */
short dispatch_menu_shortcut(short menu_index)
{
    short title = 0;
    const unsigned char *entry = atari_mem + st_shortcuts_byte;
    while (*entry) {
        if (*entry >= title_marker) {
            title = (short)(*entry++ - title_marker);
        } else if (*entry == (menu_index >> scan_shift)) {
            if (object_state_test(entry[1], disabled_bit, st_cell_pointer(st_menu_tree_ptr)))
                return 0;
            menu_command(title, entry[1]);
            return 1;
        } else {
            entry += 2;
        }
    }
    return 0;
}
