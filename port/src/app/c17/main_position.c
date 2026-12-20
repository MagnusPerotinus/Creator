/* Main-page grid, locator and winding buttons. */
#include "main_buttons.h"

/* The wind_* values are Unitor commands (unitor.c transport_command): 6 and 7 wind (named next and
   previous there), 8 query, 12 start. The waits are wait_timer_passed counts. */
enum { wait_for_stop = 25, wind_delay = 60, wind_back = 6, wind_forward = 7,
       wind_prepare = 8, wind_resume = 12 };

/* Moves a tick to a bar start through snap_position_to_grid, which works on a big-endian long. With
   nearest it rounds to the nearest bar and the tick counts from the first bar (mode 1). */
static bool snap(long *tick, short nearest)
{
    unsigned char position_bytes[4];
    be_write32(position_bytes, (uint32_t)*tick);
    short result = snap_position_to_grid((long)st_address(position_bytes), nearest, nearest, 0);
    *tick = (long)be_read32(position_bytes);
    return result != 0;
}

/* A left click locates to the locator; a right click sets it to the song position, rounded to the
   nearest bar unless a modifier key is held. */
static void locator_click(bool right)
{
    short offset = right ? header_setting : locator_setting;
    /* The right locator is inclusive in the file. */
    if (buttons() != 2) {
        set_song_position(header_position_get(offset) + first_bar + right);
        return;
    }
    long tick = song_position() - first_bar;
    if (!modifiers())
        snap(&tick, 1);
    header_position_set(offset, tick - right);
    redraw_locators_and_apply_transport();
}

/* Winds through the Unitor while the button is held, stopping and resuming playback around it. */
static void wind_unitor(bool forward)
{
    bool running = decoded(st_run_ptr) != 0;
    if (running) {
        start_wait_timer();
        send_unitor_command(0);
        wait_timer_passed(wait_for_stop);
        send_unitor_command(wind_prepare);
    }
    send_unitor_command(forward ? wind_forward : wind_back);
    wait_mouse_release();
    wait_timer_passed(wind_delay);
    send_unitor_command(running ? wind_resume : 0);
}

/* Grid, locator and winding buttons. Go to grid moves back to the start of the bar, or to the first bar
   when already there or while running. Rewind and forward move half a bar back or a bar forward and
   then to the bar start; with a Unitor and a mouse button they wind through the Unitor instead. */
void main_position_click(short button)
{
    if (button == locate_left || button == locate_right) {
        locator_click(button == locate_right);
    } else if (button == go_to_grid) {
        long tick = song_position();
        if (!snap(&tick, 0) || decoded(st_run_ptr))
            tick = first_bar;
        set_song_position(tick);
    } else if (st_word(st_unitor_word) && buttons()) {
        wind_unitor(button == forward_button);
    } else {
        long tick = song_position();
        signature_at_position(tick);
        long bar = st_long(st_bar_ticks_long);
        tick += button == rewind_button ? -pc_ldiv(bar, 2) : bar;
        snap(&tick, 0);
        set_song_position(tick);
        draw_position_fields();
    }
}
