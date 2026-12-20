/* GEM slider values use thousandths. Arrange rows span four records. */
#include "editor_session.h"
#include "page_storage.h"

enum {
    slider_scale = 1000,
    minimum_thumb = 16,
    invalid_position = -999,
    slider_size = 16,               /* wind_set WF_VSLSIZE */
    slider_position = 9,            /* wind_set WF_VSLIDE */
    redraw_depth = 8,
    extra_height = 18,
    frame_inset = 6,
    toolbar_item = 34,
    full_rows = 11,
    repaint = 18                    /* notify_editors reason */
};

/* 0x12F0A6 set_window_slider */
void set_window_slider(short position_value, short size, short force)
{
    if (size >= slider_scale) {
        position_value = 0;
        size = slider_scale;
    }
    if (size != st_word(st_slider_size_word)) {
        st_put_word(st_slider_size_word, size);
        wind_set(st_word(st_main_window_word), slider_size, size, 0, 0, 0);
    } else if (force) {
        st_put_word(st_slider_position_word, invalid_position);
    }
    if (position_value != st_word(st_slider_position_word)) {
        st_put_word(st_slider_position_word, position_value);
        wind_set(st_word(st_main_window_word), slider_position, position_value, 0, 0, 0);
    }
}

/* 0x1135DA update_list_slider */
void update_list_slider(short force)
{
    long count = st_long(st_edited_count_long);
    long index = pc_ldiv((long)st_cursor_value() - st_long(st_object_events_ptr), record_size);
    if (!st_word(st_editor_open_word)) {
        /* Arrange: one row per four-record entry. */
        count >>= 2;
        index >>= 2;
    }
    if (--count < 1)
        count = 1;
    long value = pc_ldiv(index * slider_scale, count);
    long size = pc_ldiv(st_word(st_visible_rows_word) * slider_scale, count);
    if (value < 1)
        value = 1;
    if (size < minimum_thumb)
        size = -1;
    if (size > slider_scale)
        size = slider_scale;
    set_window_slider((short)value, (short)size, force);
}

/* 0x10DF40 save_page_below_menu */
short save_page_below_menu(void)
{
    short count = (short)(st_word(st_page_words_word) - menu_longs);
    return copy_screen_longwords(count, st_cell_pointer(st_page_screen_ptr) + menu_bytes,
                                 st_cell_pointer(st_saved_screen_ptr) + menu_bytes);
}

/* 0x111C54 redraw_editor_and_clear_request */
void redraw_editor_and_clear_request(void)
{
    redraw_editor();
    st_put_word(st_record_finish_word, 0);
}

/* 0x121B1E redraw_editor_if_open */
void redraw_editor_if_open(void)
{
    if (st_word(st_editor_open_word) == 1)
        redraw_editor();
}

/* 0x123422 redraw_editor_in_play_mode: redraw as under external sync (the flag is set meanwhile). */
void redraw_editor_in_play_mode(void)
{
    short saved = decoded(st_external_sync_ptr);
    set_decoded(st_external_sync_ptr, 1);
    redraw_editor_and_clear_request();
    set_decoded(st_external_sync_ptr, saved);
}

static void fill_area(int left, int top, int right, int bottom)
{
    unsigned char bounds[4 * sizeof(uint16_t)];
    be_write16(bounds, (uint16_t)left);
    be_write16(bounds + 2, (uint16_t)top);
    be_write16(bounds + 4, (uint16_t)right);
    be_write16(bounds + sizeof bounds - sizeof(uint16_t), (uint16_t)bottom);
    vr_recfl(st_word(st_vdi_word), bounds);
}

/* Clear the list, draw the shaded bar right of it and, without the score, clear below the list. */
static void clear_event_area(void)
{
    int left = st_word(st_arrange_x_word) - editor_margin;
    int top = st_word(st_arrange_y_word) - st_word(st_baseline_word);
    int right = left + st_word(st_editor_chars_word) * char_width - frame_inset;
    int bottom = top + (st_word(st_visible_rows_word) + 1) * st_word(st_font_height_word);
    short handle = st_word(st_vdi_word);
    vsf_color(handle, 0);
    fill_area(left, top, right, bottom);
    vsf_color(handle, 1);
    vsf_interior(handle, 2);
    fill_area(right, top, right + 3, bottom);
    if (!st_word(st_score_active_word)) {
        fill_area(left, bottom, right, st_word(st_area_bottom_word));
        if (st_word(st_visible_rows_word) < full_rows && !st_word(st_hyper_enabled_word))
            objc_draw((struct OBJECT *)editor_tree(), toolbar_item, redraw_depth,
                      st_word(st_work_x_word), st_word(st_work_y_word),
                      st_word(st_work_width_word), st_word(st_work_height_word));
    }
    vsf_interior(handle, 1);
}

/* 0x1256B4 redraw_event_list_area */
void redraw_event_list_area(short left, short top, short width, short height)
{
    hide_mouse();
    st_put_word(st_matrix_refresh_word, 2);
    if (top < (short)(st_word(st_arrange_y_word) - st_word(st_font_height_word)))
        save_page_below_menu();
    objc_draw((struct OBJECT *)editor_tree(), 1, redraw_depth, left, top, width, (short)(height + extra_height));
    draw_signature_object(signature_item, editor_tree());
    clear_event_area();
    st_put_word(st_list_dirty_word, 0);
    redraw_work_area();
    st_put_word(st_box_visible_word, 0);
    notify_editors(repaint);
    redraw_editor();
    if (!st_word(st_key_pending_word))
        draw_free_events();
}
