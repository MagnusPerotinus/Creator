/* Run a standard GEM form or a Creator field page. A nested field page
   saves both the current pixels and the parent page's editing state. */
#include "dialog_frame.h"
#include "page_storage.h"

/* lock_mouse and unlock_mouse are wind_update's BEG_MCTRL and END_MCTRL. */
enum {
    repeat_delay = 11, repeat_rate = 3, tree_entry_bytes = 4,
    require_full_buffer = 2, screen_bytes = 33000, lock_mouse = 3, unlock_mouse = 2,
    saved_object = st_saved_active_field_word - st_saved_page_tree_ptr,
    saved_index = st_saved_page_field_word - st_saved_page_tree_ptr
};

struct dialog_backup {
    void *screen;
    unsigned char page[page_state_bytes];
};

/* A negative dialog number indexes the program's own tree table, a positive one the resource file. */
static void *dialog_tree(short dialog)
{
    if (dialog < 0)
        return st_read_pointer(atari_mem + st_dialog_trees_byte - dialog * tree_entry_bytes);
    unsigned char address[tree_entry_bytes] = {0};
    rsrc_gaddr(0, dialog, address);
    return st_read_pointer(address);
}

static bool save_parent(struct dialog_backup *parent, short count)
{
    if (!count || reserve_screen_buffer(st_word(st_dialog_depth_word), require_full_buffer, screen_bytes)) {
        form_alert(1, (const char *)atari_mem + st_unavailable_text);
        return false;
    }
    parent->screen = st_cell_pointer(st_scratch_ptr);
    copy_screen_memory(st_cell_pointer(st_screen_ptr), parent->screen);
    copy_page_state(atari_mem + st_saved_page_tree_ptr, parent->page);
    be_write16(parent->page + saved_object, (uint16_t)st_word(st_selected_page_word));
    be_write16(parent->page + saved_index, (uint16_t)st_word(st_page_index_word));
    return true;
}

static short finish_page(struct dialog_backup *parent, void *tree)
{
    bool nested = st_word(st_dialog_depth_word) >= 2;
    if (!nested) {
        reset_dialog_options();
        if (!st_word(st_dialog_redraw_word) || !parent->screen)
            return st_word(st_editor_open_word) == 1 ? save_page_below_menu() : 0;
    }
    short copied = copy_screen_memory(parent->screen, st_cell_pointer(st_screen_ptr));
    short released = reserve_screen_buffer(copied, 0, (long)st_address(tree));
    if (!nested)
        return released;
    copy_page_state(parent->page, atari_mem + st_saved_page_tree_ptr);
    restore_page_state();
    return copied;
}

/* Without fields a plain form_do; with `count` fields Creator's own field page. */
static short dialog_input(void *tree, short initial, short count, void *fields, void *data)
{
    if (!count)
        return form_do(tree, initial);
    st_put_word(st_modal_input_word, 1);
    wind_update(lock_mouse);
    short result = run_field_page(initial, count, tree, fields, (long)st_address(data));
    wind_update(unlock_mouse);
    return result;
}

/* 0x1005B6 run_dialog_on_screen: show the dialog (left/top 0 = centred), run it and restore what
   was below; returns the exit object, or -99 when a field page ended with Return. */
short run_dialog_on_screen(short dialog, short item, short initial, void *fields, void *data,
                           short left, short top, short animate, short count)
{
    Kbrate(repeat_delay, repeat_rate);
    void *tree = dialog_tree(dialog);
    short opening = frame_center | frame_subtree | frame_draw;
    short closing = frame_center;
    if (animate) {
        opening |= frame_grow;
        closing |= frame_shrink;
    }
    if (!left)
        left = -1;
    if (!top)
        top = -1;

    struct dialog_backup parent = {0};
    st_put_word(st_dialog_redraw_word, 0);
    hide_mouse();
    if (st_word(st_dialog_depth_word)) {
        if (!save_parent(&parent, count))
            return 0;
    } else {
        if (st_word(st_dialog_exit_word)) {
            st_put_word(st_dialog_exit_word, 0);
        } else {
            opening |= frame_start;
            closing |= frame_finish | frame_restore;
        }
        save_page_screen();
    }

    begin_input_driver_interval();
    st_put_word(st_dialog_depth_word, st_word(st_dialog_depth_word) + 1);
    restore_mouse_shape(dialog_frame(left, top, opening, tree, item));
    short result = dialog_input(tree, initial, count, fields, data);
    hide_mouse();
    restore_mouse_shape(finish_page(&parent, tree));
    redraw_work_area();
    dialog_frame(left, top, closing, tree, item);
    if (result >= 0)
        object_deselect(result, tree);
    st_put_word(st_dialog_depth_word, st_word(st_dialog_depth_word) - 1);
    end_input_driver_interval();
    remember_events_end();
    st_put_word(st_initial_buttons_word, st_word(st_mouse_buttons_word));
    wait_mouse_release();
    return result;
}

/* 0x100526 run_dialog_default */
short run_dialog_default(short dialog, short item, short initial, void *fields, void *data, short count)
{
    return run_dialog_on_screen(dialog, item, initial, fields, data, 0, 0, 0, count);
}

/* 0x10055A run_dialog_at */
short run_dialog_at(short dialog, short item, short initial, void *fields, void *data,
                    short left, short top, short count)
{
    return run_dialog_on_screen(dialog, item, initial, fields, data, left, top, 0, count);
}

/* 0x100592 show_dialog_at */
void show_dialog_at(short dialog, short item, short initial, short left, short top)
{
    run_dialog_on_screen(dialog, item, initial, NULL, NULL, left, top, 0, 0);
}
