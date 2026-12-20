/* Run a GEM field page and keep the state needed to resume it after
   a nested dialog. All callback slots contain mapped ST addresses. */
#include "page_focus.h"
#include <stddef.h>

enum {
    max_fields = 1024,
    /* Hook results that ask run_field_page to repaint: the whole dialog, only the fields, or
       the fields with the dialog marked active again. */
    repaint_dialog = -100,
    repaint_fields = -101,
    initialize_fields = -102,
    exit_flag = 4,          /* GEM ob_flags EXIT */
    first_frame = 11,       /* frame action: mark the focus frame as not shown, draw nothing */
    flush_input = 8,        /* st_field_input_word: drain the MIDI input buffer */
    draw_button = 200       /* draw_parameter_field format: draw the exit button selected */
};

/* Page callbacks: enable word, installed hook address, copy saved for a nested page. */
static const struct {
    enum st_cell enabled, active, saved;
} hooks[] = {
    {st_page_change_word, st_field_change_hook, st_saved_change_hook_long},
    {st_page_text_word, st_frame_hook, st_saved_page_text_hook_long},
    {st_page_value_word, st_field_value_hook, st_saved_value_hook_long},
    {st_page_refresh_word, st_page_update_hook, st_saved_refresh_hook_ptr},
    {st_page_click_word, st_page_click_hook, st_saved_click_hook_ptr},
    {st_page_key_word, st_page_key_hook, st_saved_key_hook_ptr},
    {st_page_aux_word, st_page_aux_hook, st_saved_aux_hook_long},
    {st_page_wait_hook_word, st_page_wait_hook, st_saved_wait_hook_long},
    {st_page_layout_word, st_page_layout_hook, st_saved_layout_hook_long}
};

/* 0x100AC4 reset_dialog_options */
void reset_dialog_options(void)
{
    st_put_word(st_field_drag_word, 1);
    st_put_word(st_dialog_option_word, 0);
    st_put_word(st_dialog_layout_word, 1);
    st_put_word(st_dialog_style_word, 0);
    st_put_word(st_page_hidden_word, 0);
    st_put_word(st_page_draw_word, 1);
    st_put_word(st_page_values_word, 1);
    /* Only the enable words are cleared. The addresses stay installed. */
    for (size_t slot = 0; slot < sizeof hooks / sizeof hooks[0]; ++slot)
        st_put_word(hooks[slot].enabled, 0);
    st_put_word(st_modal_input_word, 0);
    st_put_word(st_panel_output_word, 0);
    st_put_word(st_data_offset_word, 0);
}

static void save_hooks(void)
{
    st_put_long(st_saved_input_hook, st_long(st_page_input_hook));
    for (size_t slot = 0; slot < sizeof hooks / sizeof hooks[0]; ++slot) {
        long address = st_word(hooks[slot].enabled) ? st_long(hooks[slot].active) : 0;
        st_put_long(hooks[slot].saved, address);
    }
}

/* 0x1007F8 restore_page_state
   Reinstalls the page saved by open_page after a nested dialog, with its hooks and focus frame. */
void restore_page_state(void)
{
    st_put_long(st_page_tree_ptr, st_long(st_saved_page_tree_ptr));
    st_put_word(st_page_count_word, st_word(st_saved_count_word));
    st_put_long(st_page_table_long, st_long(st_saved_page_table_ptr));
    st_put_long(st_page_data_long, st_long(st_saved_page_data_long));
    st_put_long(st_selection_long, st_long(st_saved_selection_bytes_long));
    short index = st_word(st_saved_active_field_word);
    st_put_word(st_selected_page_word, index);
    st_put_word(st_page_index_word, st_word(st_saved_page_field_word));
    st_put_word(st_dialog_option_word, st_word(st_saved_option_word));
    st_put_long(st_page_input_hook, st_long(st_saved_input_hook));
    for (size_t slot = 0; slot < sizeof hooks / sizeof hooks[0]; ++slot) {
        long address = st_long(hooks[slot].saved);
        st_put_long(hooks[slot].active, address);
        st_put_word(hooks[slot].enabled, address != 0);
    }
    draw_frame_and_check_dongle(st_word(st_page_layout_word), frame_select,
                                st_word(st_saved_frame_x_word), st_word(st_saved_frame_y_word),
                                st_word(st_saved_frame_width_word), st_word(st_saved_frame_height_word));
    short item = descriptor_word(page_descriptor(index), field_item);
    update_page_field_size(item < 0 ? (short)-item : index);
}

/* GEM routines take separate addresses for the seven cursor words. */
enum cursor_word { object, selected, left, baseline, width, height, offset, cursor_words };

struct field_page {
    void *tree, *fields;
    short count;
    long data;
    unsigned char cursor[cursor_words][2];
};

static long output(struct field_page *page, enum cursor_word word)
{
    return (long)st_address(page->cursor[word]);
}

static short current(const struct field_page *page, enum cursor_word word)
{
    return (short)be_read16(page->cursor[word]);
}

static void draw_page(const struct field_page *page)
{
    draw_field_page((long)st_address(page->tree), page->count, (long)st_address(page->fields),
                    (short)((uint32_t)page->data >> word_bits_in_long), (short)page->data, current(page, selected));
    st_put_word(st_dialog_active_word, 0);
}

static short focus_page(struct field_page *page)
{
    return edit_selected_page_field(page->count, initial_focus, page->tree, page->fields, page->data,
                                    output(page, object), output(page, selected), output(page, left),
                                    output(page, baseline), output(page, width), output(page, height),
                                    output(page, offset));
}

static void open_page(struct field_page *page, short index)
{
    st_put_long(st_saved_page_data_long, page->data);
    st_put_long(st_saved_selection_bytes_long, st_long(st_selection_long));
    st_put_word(st_saved_option_word, st_word(st_dialog_option_word));
    save_hooks();
    st_put_word(st_field_drag_word, 0);
    st_put_word(st_page_index_word, 0);
    st_put_long(st_page_data_long, page->data);
    st_put_word(st_data_offset_word, 0);
    short item = descriptor_word(field_at(page->fields, index), field_item);
    st_put_word(st_selected_page_word, index);
    st_write_pointer(atari_mem + st_page_tree_ptr, page->tree);
    st_put_word(st_page_count_word, page->count);
    st_write_pointer(atari_mem + st_page_table_long, page->fields);
    st_write_pointer(atari_mem + st_saved_page_tree_ptr, page->tree);
    st_put_word(st_saved_initial_word, index);
    st_put_word(st_saved_count_word, page->count);
    st_write_pointer(atari_mem + st_saved_page_table_ptr, page->fields);
    be_write16(page->cursor[selected], (uint16_t)index);
    hide_mouse();
    st_put_word(st_dialog_active_word, 1);
    draw_page(page);
    struct page_cursor cursor = object_cursor(page->tree, index, item);
    save_cursor(&cursor, output(page, object), output(page, selected), output(page, left),
                output(page, baseline), output(page, width), output(page, height), output(page, offset));
    draw_frame_and_check_dongle(first_frame, first_frame, index, item, 0, cursor.height);
    restore_mouse_shape(focus_page(page));
    end_input_driver_interval();
}

static short call_update(enum st_cell slot)
{
    typedef short update_fn(void);
    update_fn *update = (update_fn *)(uintptr_t)st_cell_pointer(slot);
    return update();
}

/* Returns nonzero to end or repaint the page: an exit object, Return, or a hook's result. */
static short handle_input(struct field_page *page, bool click)
{
    short result = (click ? field_page_click : field_page_key)(
        page->count, page->tree, page->fields, page->data, output(page, object), output(page, selected),
        output(page, left), output(page, baseline), output(page, width), output(page, height), output(page, offset));
    if (!click) {
        if (result == key_unhandled && st_word(st_page_key_word))
            return call_update(st_page_key_hook);
        return result == key_accept || result == key_shift_accept ? result : 0;
    }
    /* Edits (0), dialog-editor results and EXIT objects go straight back; other objects
       and the background (-1) go to the page's click hook. */
    if (result != -1 && (result <= 0 || object_flags_test(result, exit_flag, page->tree)))
        return result;
    if (!st_word(st_page_click_word))
        return 0;
    hide_mouse();
    draw_frame_and_check_dongle(frame_clear, frame_clear, current(page, selected), current(page, object),
                                current(page, offset), current(page, height));
    typedef short click_fn(short);
    click_fn *on_click = (click_fn *)(uintptr_t)st_cell_pointer(st_page_click_hook);
    return on_click(result);
}

static short repaint(struct field_page *page, short command)
{
    begin_input_driver_interval();
    if (command == repaint_dialog) {
        objc_draw(page->tree, 0, gem_depth, 0, 0, st_word(st_screen_width_word), st_word(st_screen_height_word));
    } else {
        hide_mouse();
    }
    if (command != repaint_fields)
        st_put_word(st_dialog_active_word, 1);
    draw_page(page);
    short shape = focus_page(page);
    if (command != repaint_dialog)
        restore_mouse_shape(shape);
    return end_input_driver_interval();
}

/* 0x101916 run_field_page
   Runs a field page until a handler or hook returns nonzero; returns the exit object (or key result). */
short run_field_page(short initial_index, short field_count, void *tree, void *fields, long page_data)
{
    if (field_count > max_fields)
        return form_alert(1, (const char *)atari_mem + st_field_limit_text);
    struct field_page page = {tree, fields, field_count, page_data, {{0}}};
    open_page(&page, initial_index);
    short result = 0;
    do {
        wait_page_event();
        forward_key_to_loader();
        short mode = st_word(st_field_input_word);
        short shape = 0;
        if (mode == mouse_input || mode == keyboard_input) {
            begin_input_driver_interval();
            result = handle_input(&page, mode == mouse_input);
            shape = end_input_driver_interval();
        } else if (mode == idle_input) {
            if (st_word(st_page_refresh_word))
                result = call_update(st_page_update_hook);
            shape = result;
        } else if (mode == flush_input) {
            /* BIOS device 3 is the MIDI port. */
            while (Bconstat(3))
                Bconin(3);
        } else {
            shape = (short)(mode - flush_input);
        }

        /* A callback may replace both the data and the field count. */
        page.count = st_word(st_page_count_word);
        page.data = st_long(st_page_data_long);
        st_put_long(st_saved_page_data_long, page.data);
        st_put_word(st_saved_count_word, page.count);
        if (result == repaint_dialog || result == repaint_fields || result == initialize_fields) {
            shape = repaint(&page, result);
            result = 0;
        }
        restore_mouse_shape(shape);
    } while (!result);
    if (result > 0)
        draw_parameter_field(1, draw_button, 0, 0, (long)st_address(tree), result);
    return result;
}
