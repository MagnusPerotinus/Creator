/* Display frames and timing requests keep the original loader callbacks.
   None of the ST cartridge addresses are host pointers. */
#include "song_panel.h"

/* install_frame: action that installs the frame hook from the cursor block.
   frame_shown: drawing state while the XOR frame is on screen.
   xor_mode, line_style: VDI writing mode 3 (XOR) and user line style 7.
   cartridge_address: ST ROM cartridge port.
   steady_eye: st_accessory_ptr value of a Steady Eye (1 is a Unitor).
   reset_sync, select_source: driver_command codes. */
enum {
    install_frame = -10, result_shift = 8, frame_offset = 12, frame_shown = 11, thin_frame = 5,
    xor_mode = 3, line_style = 7, frame_points = 5, cartridge_address = 0xfa0000,
    header_version = 6, version_scale = 10, steady_eye = 0x81,
    reset_sync = 6, select_source = 7, reference_bit = 0x10, record_bit = 0x80
};

/* Remember the frame rectangle and XOR its outline; narrow frames are drawn
   inset below the field height. */
static void draw_outline(short *left, short *top, short width, short height)
{
    st_put_word(st_saved_frame_width_word, width);
    st_put_word(st_saved_frame_height_word, height);
    st_put_word(st_frame_left_word, *left);
    st_put_word(st_saved_frame_x_word, *left);
    st_put_word(st_frame_right_word, *left + width);
    st_put_word(st_frame_top_word, *top);
    st_put_word(st_saved_frame_y_word, *top);
    st_put_word(st_frame_bottom_word, *top + height);
    if (width < thin_frame) {
        short inset = st_word(st_field_height_word);
        *top = (short)(*top + inset);
        height = (short)(height - inset);
        *left = (short)(*left + 2);
        width = (short)((width < 3 ? 3 : width) - 4);
    }
    vswr_mode(st_word(st_vdi_word), xor_mode);
    if (st_word(st_page_draw_word))
        vsl_type(st_word(st_vdi_word), 1);
    draw_frame_points(*left, *top, width, atari_mem + st_dialog_frame_points_byte, height);
    vsl_type(st_word(st_vdi_word), line_style);
    vswr_mode(st_word(st_vdi_word), 1);
}

/* 0x100B28 draw_frame_and_check_dongle */
short draw_frame_and_check_dongle(short mode, short action, short left, short top, short width, short height)
{
    (void)mode;
    short state = st_word(st_frame_drawing_state_word);
    if (action >= 2) {
        if (!state || (state == frame_shown && action == 3))
            return state;
        st_put_word(st_frame_drawing_state_word, state == 1 || action == frame_shown ? frame_shown : 1);
        if (action == frame_shown)
            return state;
        vswr_mode(st_word(st_vdi_word), xor_mode);
        vsl_type(st_word(st_vdi_word), 1);
        v_pline(st_word(st_vdi_word), frame_points, atari_mem + st_dialog_frame_points_byte);
        vsl_type(st_word(st_vdi_word), line_style);
        return vswr_mode(st_word(st_vdi_word), 1);
    }
    if (action == install_frame) {
        st_put_long(st_frame_hook, (long)be_read32(st_cell_pointer(st_cursor_ptr) + frame_offset));
        st_put_word(st_page_text_word, 0);
        frame_check_compatibility_hook(left);
    } else {
        if (state == frame_shown && !action)
            draw_frame_and_check_dongle(2, 2, 0, 0, 0, 0);
        st_put_word(st_frame_drawing_state_word, action);
        draw_outline(&left, &top, width, height);
        if (!st_word(st_page_text_word))
            return 0;
    }
    typedef short frame_fn(int, int);
    frame_fn *hook = (frame_fn *)(uintptr_t)st_cell_pointer(st_frame_hook);
    return (short)(hook(left, top) >> result_shift);
}

/* 0x11FFAA dongle_song_offset */
short dongle_song_offset(void)
{
    short version = (short)((short)song_header_get(header_version) / version_scale - 2);
    short offset = dongle_low_byte(version, (short)(version * 3), 0);
    short half = (short)((short)song_header_get(beats_offset) / 2);
    return (short)(2 * dongle_low_byte((short)(half + 1), half, 0) - offset);
}

/* 0x120E80 check_cartridge_hardware */
void check_cartridge_hardware(void)
{
    st_put_long(st_cartridge_base_long, cartridge_address);
    if (st_word(st_editor_open_word))
        return;
    st_put_long(st_tick_offset_long, current_arrange_tick_offset());
    if (!st_long(st_tick_offset_long))
        return;
    if (st_word(st_global_position_word) && !st_word(st_display_frames_word)
        && alert_from_text(2, atari_mem + st_key_ah_byte) == 1)
        st_put_long(st_tick_offset_long, 0);
    if (!st_word(st_global_position_word) && st_word(st_display_frames_word))
        alert_from_text(1, atari_mem + st_key_ai_byte);
}

/* 0x120EE6 check_transport_mode_four */
short check_transport_mode_four(void)
{
    if (decoded(st_external_sync_ptr) != 4)
        return 0;
    alert_from_text(1, atari_mem + st_key_aj_byte);
    return 1;
}

/* Switch the loader to a sync mode. Modes above 1 need an accessory and modes
   above 2 a Steady Eye; without it the mode falls back to internal (0). Each
   missing-hardware alert is shown once per pending request. */
static short select_sync(short mode)
{
    if (mode == 2 && st_word(st_tempo_update_pending_word) && !decoded(st_accessory_ptr)) {
        alert_from_text(1, atari_mem + st_key_ag_byte);
        st_put_word(st_tempo_update_pending_word, 0);
    }
    if (mode > 2 && st_word(st_tempo_sync_pending_word) && decoded(st_accessory_ptr) != steady_eye) {
        alert_from_text(1, atari_mem + st_key_a_upper_g_byte);
        st_put_word(st_tempo_sync_pending_word, 0);
    }
    short command = tick_interval(st_tempo_command_table_word, mode);
    if (decoded(st_sync_mode_ptr) != command) {
        if ((mode > 1 && !decoded(st_accessory_ptr)) || (mode > 2 && decoded(st_accessory_ptr) != steady_eye)) {
            command = 0;
            mode = 0;
        }
        set_decoded(st_sync_mode_ptr, command);
        set_tempo_from_header();
    }
    if (mode != st_word(st_applied_sync_mode_word)) {
        st_put_word(st_applied_sync_mode_word, mode);
        driver_command(reset_sync);
        if (mode > 1) {
            set_decoded(st_sync_source_ptr, mode - 2);
            driver_command(select_source);
        }
    }
    return mode;
}

/* 0x120254 apply_song_tempo */
void apply_song_tempo(void)
{
    short header = (short)song_header_get(sync_offset);
    /* In external sync mode 4 the accessory's source decides the mode. */
    short mode = decoded(st_external_sync_ptr) == 4 ? (short)(decoded(st_sync_source_ptr) + 2) : header;
    mode = select_sync(mode);
    svc_37();
    int flags = decoded(st_sync_mode_ptr);
    if (decoded(st_external_sync_ptr) == 4) {
        if (header == -1)
            flags |= reference_bit;
        else if (header == 1)
            flags |= 2;
        else if (header == 2)
            flags &= ~1;
        flags |= record_bit;
        set_decoded(st_sync_mode_ptr, flags);
    }
    set_decoded(st_svc12_42_ptr, (flags & 3) == 3 ? 1 : st_word(st_clock_input_word));
    bool unitor = mode == 2 && st_word(st_command_option_word);
    st_put_word(st_unitor_word, unitor);
    st_write_pointer(st_cell_pointer(st_loader_154_ptr), unitor ? (const void *)(uintptr_t)send_tempo_cycle_messages : NULL);
    send_unitor_position();
}
