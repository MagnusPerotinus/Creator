/* GEM stores coordinates relative to the parent. The screen routines
   use absolute coordinates and the text routines use baselines. */
#include "page_focus.h"

/* object_next and object_tail are the ob_next and ob_tail offsets in an OBJECT. */
enum { object_next = 0, object_tail = 4, link_limit = 30000, point_bytes = 8, bottom_offset = 6 };

static void panel_origin(void *tree, short item, enum st_cell left, enum st_cell top)
{
    objc_offset(tree, item, atari_mem + left, atari_mem + top);
    st_put_word(top, st_word(top) + st_word(st_baseline_word));
}

/* 0x1003D8 object_screen_offset */
void object_screen_offset(short resource, short label, short output, void *tree)
{
    if (resource >= 0) {
        unsigned char slot[4] = {0};
        rsrc_gaddr(0, resource, slot);
        tree = st_read_pointer(slot);
    }
    panel_origin(tree, label, st_panel_label_x_word, st_panel_label_y_word);
    panel_origin(tree, output, st_panel_output_x_word, st_panel_output_y_word);
}

/* 0x1069E2 object_rectangle */
void object_rectangle(short item, void *tree, void *left, long top, long width, long height)
{
    objc_offset(tree, item, left, st_pointer((uint32_t)top));
    const unsigned char *object = page_object(tree, item);
    set_output(width, descriptor_word(object, object_width));
    set_output(height, descriptor_word(object, object_height));
}

/* 0x100E42 fill_object_rectangle */
void fill_object_rectangle(short left, short baseline, short width, short height)
{
    /* A negative left coordinate selects an object instead of a text box. */
    struct object_bounds box = {left, (short)(baseline - st_word(st_baseline_word)), width, height};
    if (left < 0)
        box = measure_object(st_cell_pointer(st_page_tree_ptr), (short)-left);

    unsigned char points[point_bytes];
    be_write16(points, (uint16_t)box.left);
    be_write16(points + 2, (uint16_t)box.top);
    be_write16(points + 4, (uint16_t)(box.left + box.width - 1));
    be_write16(points + bottom_offset, (uint16_t)(box.top + box.height - 1));
    vsf_color(st_word(st_vdi_word), 0);
    vr_recfl(st_word(st_vdi_word), points);
    vsf_color(st_word(st_vdi_word), 1);
}

/* 0x106544 next_dialog_object */
short next_dialog_object(short item, void *tree)
{
    /* The last sibling links back to the parent, whose tail names it. */
    for (int step = 1; step < link_limit; ++step) {
        short next = descriptor_word(page_object(tree, item), object_next);
        if (next < 0) {
            form_alert(1, (const char *)atari_mem + st_missing_next_text);
            return -1;
        }
        if (descriptor_word(page_object(tree, next), object_tail) == item)
            return next;
        item = next;
    }
    form_alert(1, (const char *)atari_mem + st_bad_resource_text);
    return -1;
}
