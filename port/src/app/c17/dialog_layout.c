/* Creator offers an outline drag after a long press, or live dragging
   with the screen behind the field saved in a temporary buffer. */
#include "page_focus.h"

/* hand_cursor: graf_mouse FLAT_HAND; normal_line: vsl_type 7, the user-defined line style. The two
   negative results are the field page's repaint_dialog and initialize_fields codes (page_loop.c). */
enum {
    hold_polls = 500, prompt_position = 60, hand_cursor = 4,
    buffer_bytes = 33000, check_page_input = 8, normal_line = 7,
    object_moved = -100, layout_restored = -102
};

struct dialog_drag {
    void *tree;
    short item;
    short origin_x, origin_y;
    struct object_bounds box, parent;
};

static struct dialog_drag begin_drag(short item)
{
    void *tree = st_cell_pointer(st_page_tree_ptr);
    if (item == -1) {
        item = descriptor_word(page_descriptor(st_word(st_selected_page_word)), field_item);
        if (item < 0)
            item = descriptor_word(page_descriptor((short)-item), field_item);
    }

    struct object_bounds box = measure_object(tree, item);
    const unsigned char *object = page_object(tree, item);
    short origin_x = (short)(box.left - descriptor_word(object, object_left));
    short origin_y = (short)(box.top - descriptor_word(object, object_top));
    short parent = next_dialog_object(item, tree);
    /* Use the outline drag's fallback for both modes on a broken parent link. */
    struct object_bounds bounds = measure_object(tree, parent < 0 ? item : parent);
    return (struct dialog_drag){tree, item, origin_x, origin_y, box, bounds};
}

static void place_object(const struct dialog_drag *drag, short left, short top)
{
    object_set_position(drag->item, (short)(left - drag->origin_x), (short)(top - drag->origin_y), drag->tree);
}

/* 0x1065A8 move_dialog_object: after the left button is held for 500 polls, drag the object's
   outline with graf_dragbox inside its parent and place it there. */
short move_dialog_object(short item)
{
    for (int poll = 0; poll < hold_polls; ++poll) {
        read_mouse();
        if (st_word(st_mouse_buttons_word) != 1)
            return 0;
    }

    draw_text_fast(prompt_position, prompt_position, atari_mem + st_move_object_text);
    struct dialog_drag drag = begin_drag(item);
    restore_mouse_shape(graf_mouse(hand_cursor, NULL));
    graf_dragbox(drag.box.width, drag.box.height, drag.box.left, drag.box.top,
                 drag.parent.left, drag.parent.top, drag.parent.width, drag.parent.height,
                 atari_mem + st_mouse_x_word, atari_mem + st_mouse_y_word);
    hide_mouse();
    graf_mouse(0, NULL);
    place_object(&drag, st_word(st_mouse_x_word), st_word(st_mouse_y_word));
    return object_moved;
}

static void erase_object(const struct dialog_drag *drag)
{
    object_hide(drag->item, drag->tree);
    objc_draw(drag->tree, 0, gem_depth, (short)(drag->box.left - 1), (short)(drag->box.top - 1),
              (short)(drag->box.width + 2), (short)(drag->box.height + 2));
    object_unhide(drag->item, drag->tree);
}

static short redraw_field(void)
{
    st_put_word(st_dialog_layout_word, st_word(st_dialog_layout_word) + 1);
    short result = draw_field_page_item(st_word(st_active_page_word), -1);
    st_put_word(st_dialog_layout_word, st_word(st_dialog_layout_word) - 1);
    return result;
}

static void restore_background(void)
{
    copy_screen_memory(st_cell_pointer(st_scratch_ptr), st_cell_pointer(st_screen_ptr));
}

static short clamp_axis(short position, short size, short start, short extent)
{
    if (position < start)
        position = start;
    if ((short)(position + size) > (short)(start + extent))
        position = (short)(start + extent - size);
    return position;
}

static long mouse_position(void)
{
    uint32_t high = (uint16_t)st_word(st_mouse_y_word);
    return (long)((high << word_bits_in_long) | (uint16_t)st_word(st_mouse_x_word));
}

static long follow_mouse(const struct dialog_drag *drag, bool buffered)
{
    short start_x = st_word(st_mouse_x_word);
    short start_y = st_word(st_mouse_y_word);
    long previous = mouse_position();
    while (st_word(st_mouse_buttons_word)) {
        read_mouse();
        if (previous == mouse_position())
            continue;

        /* The last sample may move the object and release the button together. */
        short left = (short)(drag->box.left + st_word(st_mouse_x_word) - start_x);
        short top = (short)(drag->box.top + st_word(st_mouse_y_word) - start_y);
        place_object(drag, clamp_axis(left, drag->box.width, drag->parent.left, drag->parent.width),
                     clamp_axis(top, drag->box.height, drag->parent.top, drag->parent.height));
        hide_mouse();
        if (buffered)
            restore_background();
        restore_mouse_shape(redraw_field());
        previous = mouse_position();
    }
    return previous;
}

static bool page_requests_restore(void)
{
    if (!(st_word(st_dialog_option_word) & check_page_input))
        return false;
    typedef short input_fn(void);
    input_fn *input = (input_fn *)(uintptr_t)st_cell_pointer(st_page_input_hook);
    return input() != 0;
}

/* 0x106704 edit_dialog_layout: move the object live with the mouse, redrawing it at each step; with
   a screen buffer the background is restored from the saved copy each time. */
short edit_dialog_layout(short item, short mode)
{
    if (mode && !mouse_button_held(hand_cursor))
        return 0;

    struct dialog_drag drag = begin_drag(item);
    erase_object(&drag);
    bool buffered = reserve_screen_buffer(2, 2, buffer_bytes) == 0;
    short shape = hide_mouse();
    if (buffered) {
        copy_screen_memory(st_cell_pointer(st_screen_ptr), st_cell_pointer(st_scratch_ptr));
        shape = redraw_field();
    }
    restore_mouse_shape(shape);
    vsl_type(st_word(st_vdi_word), 1);
    long position = follow_mouse(&drag, buffered);
    hide_mouse();
    graf_mouse(0, NULL);
    if (page_requests_restore() && buffered)
        restore_background();
    short style = vsl_type(st_word(st_vdi_word), normal_line);
    if (!buffered)
        return object_moved;
    reserve_screen_buffer(style, 0, position);
    return layout_restored;
}
