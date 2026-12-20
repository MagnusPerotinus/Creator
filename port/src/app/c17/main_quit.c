/* Close the editor before offering to leave the main page. */
#include "main_buttons.h"

/* serial_command is a driver_command number, serial_control the Rsconf UCR value, loader_shutdown the
   request written to st_transpose_ptr, close_editor the editor row action that closes the editor. */
enum {
    serial_command = 5, serial_control = 0x88, loader_shutdown = 8,
    close_editor = 0x22, repeat_delay = 11, repeat_rate = 3
};

/* 0x12EAEA init_serial_port */
void init_serial_port(void)
{
    svc_10();
    driver_command(serial_command);
    Rsconf(-1, -1, serial_control, -1, -1, -1);
}

/* 0x120DC8 restore_before_quit */
void restore_before_quit(void)
{
    set_decoded(st_transpose_ptr, loader_shutdown);
    if (decoded(st_external_sync_ptr) || decoded(st_run_ptr))
        main_button_command(stop_button);
    vswr_mode(st_word(st_vdi_word), 1);
    vst_color(st_word(st_vdi_word), 1);
    init_serial_port();
}

/* 0x12F97C quit_program */
short quit_program(short confirm)
{
    /* Quit from an editor only closes it; the main page must be quit separately. Returns 1 when the
       program has ended. */
    short editor = st_word(st_editor_open_word);
    if (editor == 1)
        handle_editor_row_action(close_editor, 0);
    if (editor)
        return 0;
    if (confirm) {
        if (decoded(st_quit_busy_ptr)) {
            alert_from_text(1, atari_mem + st_quit_busy_key_byte);
            return 0;
        }
        if (alert_from_text(2, atari_mem + st_quit_key_byte) != 1)
            return 0;
    }

    restore_before_quit();
    notify_lynex(1);
    Kbrate(repeat_delay, repeat_rate);
    wind_update(0);
    wind_close(st_word(st_main_window_word));
    wind_delete(st_word(st_main_window_word));
    v_clsvwk(st_word(st_vdi_word));
    megaste_cache_restore();
    appl_exit();
    st_put_word(st_running_word, 0);
    return 1;
}
