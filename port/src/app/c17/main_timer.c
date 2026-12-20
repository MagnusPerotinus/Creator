/* Main-page periodic and track commands. */
#include "song_panel.h"

enum { panel_bytes = 16, even_bits = 0xfe, begin_check = 0x301, check_byte = 0x101,
       initial_code = 0x1e75, grid_parameter = 8 };

/* An "object" number of first_bar or more makes object_edit_phase call its edit service instead of
   opening an object (track_session.c); each panel byte is passed that way as an even value. */
static short check_panel_byte(unsigned char value)
{
    return object_edit_phase(check_byte, 2, (short)(first_bar + 1 + (value & even_bits)));
}

/* 0x106DF2 run_main_key_checks */
void run_main_key_checks(void)
{
    object_edit_phase(begin_check, 2, initial_code);
    check_panel_byte(atari_mem[st_panel_value_byte]);
    for (int index = 0; index < panel_bytes; ++index)
        set_decoded(st_key_check_ptr, check_panel_byte(atari_mem[st_panel_data_byte + index]));
    object_edit_phase(begin_check, 2, first_bar);
}

/* 0x10C162 dynamic_command */
void dynamic_command(void)
{
    /* The 'v' key: header byte 8 of the track, when set, replaces the remembered grid. */
    short object = current_object_number();
    short setting = track_parameter_get(grid_parameter, object);
    if (setting)
        st_put_word(st_track_grid_word, setting);
    if (st_word(st_track_grid_word) < 1) {
        alert_from_text(1, atari_mem + st_dynamic_error_byte);
        return;
    }
    open_object_in_editor(object);
    st_put_word(st_velocity_mode_word, 1);
    apply_current_track_parameter();
    set_track_name_tag(object, atari_mem + st_dynamic_tag_text);
}

/* 0x11613C timer_tick */
void timer_tick(void)
{
    st_put_word(st_edit_interrupt_word, 0);
    short repeated = 0;
    if (st_word(st_menus_enabled_word)) {
        repeated = poll_mouse_button_repeat();
        if (st_word(st_event_keys_word) & control_key)   /* with Control, a click on every tick */
            main_page_mouse_click();
    }
    if (!repeated)
        update_screen();
    st_put_word(st_timer_counter_word, st_word(st_timer_counter_word) + 1);
}
