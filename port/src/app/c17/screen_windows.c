/* Clipping and GEM window damage. The VDI clip and the application's
   software clipping flag can differ in low resolution or on the desktop. */
#include "song_panel.h"

/* full_screen: set_clip_rect left value that selects the whole screen. first/next_rectangle:
   wind_get WF_FIRSTXYWH / WF_NEXTXYWH. no_restore: st_screen_flags_word bit that skips restoring
   the saved screen. dialog_finish: form_dial FMD_FINISH, the last of the four stages. */
enum {
    full_screen = -99, first_rectangle = 11, next_rectangle = 12,
    rect_bytes = 8, height_offset = 6, redraw_pending = 32, no_restore = 8,
    dialog_finish = 3
};

/* 0x12EEA6 set_clip_rect
   VDI clipping is enabled unless the rectangle is the saved work area. Software clipping is
   always on in low/medium resolution or under a desktop application. */
short set_clip_rect(short left, short top, short width, short height)
{
    bool clip = false;
    if (left == full_screen) {
        left = top = 0;
        width = st_word(st_screen_width_word);
        height = st_word(st_screen_height_word);
    } else {
        clip = left != st_word(st_saved_work_x_word) || top != st_word(st_saved_work_y_word)
            || width != st_word(st_saved_work_width_word) || height != st_word(st_saved_work_height_word);
    }
    st_put_word(st_clipping_word, clip);
    st_put_word(st_clip_width_word, width);
    st_put_word(st_clip_height_word, height);
    st_put_word(st_clip_left_word, left);
    st_put_word(st_clip_top_word, top);
    st_put_word(st_clip_right_word, left + width - 1);
    st_put_word(st_clip_bottom_word, top + height - 1);
    st_put_word(st_vdi_left_word, left);
    st_put_word(st_vdi_top_word, top);
    st_put_word(st_vdi_right_word, st_word(st_clip_right_word));
    st_put_word(st_vdi_bottom_word, st_word(st_clip_bottom_word));
    vs_clip(st_word(st_vdi_word), clip, atari_mem + st_vdi_left_word);

    bool high = st_word(st_resolution_word) == high_resolution;
    short desktop = high ? st_word(st_desktop_application_index_word) : 0;
    if (!high || desktop)
        st_put_word(st_clipping_word, 1);
    return desktop;
}

/* 0x12EF5C redraw_work_area */
short redraw_work_area(void)
{
    return set_clip_rect(st_word(st_work_x_word), st_word(st_work_y_word),
                         st_word(st_work_width_word), st_word(st_work_height_word));
}

/* 0x120E10 redraw_after_resize */
void redraw_after_resize(void)
{
    if (!st_word(st_editor_open_word)) {
        layout_main_screen();
        st_put_word(st_area_y_word, 0);
        redraw_arrange_window();
    }
}

/* 0x120E2C draw_work_area */
void draw_work_area(short left, short top, short width, short height)
{
    begin_input_driver_interval();
    if (!st_word(st_editor_open_word)) {
        draw_main_work_area(left, top, width, height);
    } else {
        if (st_word(st_editor_open_word) == 1)
            redraw_event_list_area(left, top, width, height);
        st_put_word(st_screen_flags_word, 0);
    }
    end_input_driver_interval();
}

/* 0x12F10E redraw_window_rectangles
   Redraws the damaged area once per visible rectangle of the main window. */
void redraw_window_rectangles(short left, short top, short width, short height)
{
    unsigned char damage[rect_bytes], visible[rect_bytes] = {0};
    be_write16(damage, (uint16_t)left);
    be_write16(damage + 2, (uint16_t)top);
    be_write16(damage + 4, (uint16_t)width);
    be_write16(damage + height_offset, (uint16_t)height);
    hide_mouse();
    wind_update(1);
    for (short query = first_rectangle; ; query = next_rectangle) {
        wind_get(st_word(st_main_window_word), query, visible, visible + 2, visible + 4, visible + height_offset);
        if (!be_read16(visible + 4) || !be_read16(visible + height_offset))
            break;
        if (!intersect_rectangles(damage, visible))
            continue;
        left = (short)be_read16(visible);
        top = (short)be_read16(visible + 2);
        width = (short)be_read16(visible + 4);
        height = (short)be_read16(visible + height_offset);
        set_clip_rect(left, top, width, height);
        draw_work_area(left, top, width, height);
    }
    redraw_work_area();
    restore_mouse_shape(wind_update(0));
}

/* 0x12F8D8 redraw_open_windows */
void redraw_open_windows(void)
{
    if (!st_word(st_editor_open_word) && st_word(st_arrange_view_word))
        scroll_arrange_view(0, 0);
    short flags = st_word(st_screen_flags_word);
    /* An odd, positive flag word without no_restore restores the saved screen first. */
    if (flags < 0 || (flags & no_restore) || !(flags & 1) || st_word(st_editor_open_word))
        st_put_word(st_screen_flags_word, 0);
    else
        copy_saved_screen_area();
    redraw_window_rectangles(st_word(st_redraw_x_word), st_word(st_redraw_y_word),
                             st_word(st_redraw_width_word), st_word(st_redraw_height_word));
    st_put_word(st_window_redraw_word, redraw_pending);
    st_put_word(st_screen_flags_word, 0);
    reopen_editor_if_requested();
}

/* 0x12EC98 get_tree_address */
void *get_tree_address(short resource)
{
    unsigned char slot[4] = {0};
    rsrc_gaddr(0, resource, slot);
    return st_read_pointer(slot);
}

/* 0x12FA2E run_dialog */
void run_dialog(short dialog, short mode, short field, void *tree, short left, short top)
{
    unsigned char box[rect_bytes] = {0};
    form_center(tree, box, box + 2, box + 4, box + height_offset);
    short x_pos = (short)be_read16(box);
    short y_pos = (short)be_read16(box + 2);
    short width = (short)be_read16(box + 4);
    short height = (short)be_read16(box + height_offset);
    for (short stage = 0; stage <= dialog_finish; ++stage) {
        form_dial(stage, mode, field, left, top, x_pos, y_pos, width, height);
        if (stage == 1) {
            objc_draw(tree, 0, gem_depth, x_pos, y_pos, width, height);
            form_do(tree, dialog);
        }
    }
}
