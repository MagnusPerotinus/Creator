/* A group positions a hidden subtree over its source object. Its
   children then refer to data relative to the selected group. */
#include "page_focus.h"

/* 0x101506 prepare_field_page_item
   Makes a group current: moves its target subtree onto the source object and sets the data offset. */
void prepare_field_page_item(short field_index)
{
    unsigned char *field = page_descriptor(field_index);
    void *tree = st_cell_pointer(st_page_tree_ptr);
    unsigned char *source = page_object(tree, descriptor_word(field, field_item));
    unsigned char *target = page_object(tree, descriptor_word(field, group_target));
    st_put_word(st_data_offset_word, descriptor_word(field, field_offset));
    st_put_word(st_active_page_word, field_index);
    be_write16(target + object_left, be_read16(source + object_left));
    be_write16(target + object_top, be_read16(source + object_top));
}

/* 0x101576 size_field_from_object */
void size_field_from_object(short field_index)
{
    unsigned char *field = page_descriptor(field_index);
    unsigned char *object = page_object(st_cell_pointer(st_page_tree_ptr), descriptor_word(field, field_item));
    compute_field_drawing_bounds(descriptor_word(object, object_width), descriptor_word(object, object_height), field);
}

/* 0x1015B8 update_page_field_size */
void update_page_field_size(short field_index)
{
    unsigned char *field = page_descriptor(field_index);
    if (descriptor_word(field, field_flags) != horizontal_cells) {
        size_field_from_object(field_index);
        return;
    }
    unsigned char *object = page_object(st_cell_pointer(st_page_tree_ptr), descriptor_word(field, field_item));
    short width = (short)(descriptor_word(field, cell_size) - st_word(st_horizontal_inset_word));
    compute_field_drawing_bounds(width, descriptor_word(object, object_height),
                                 page_descriptor(descriptor_word(field, cell_descriptor)));
}

static short group_hit(short index, void *tree, unsigned char *field, short mouse_x, short mouse_y)
{
    st_put_word(st_field_hit_word, 1);
    prepare_field_page_item(index);
    short target = descriptor_word(field, group_target);
    object_unhide(target, tree);
    /* objc_find skips hidden subtrees, so the group is shown just for the search. */
    short item = objc_find(tree, 0, gem_depth, (short)(mouse_x + 1), mouse_y);
    object_hide(target, tree);
    return item;
}

static void cell_at_mouse(struct page_cursor *cursor, const void *field, short mouse_x, short mouse_y)
{
    short kind = descriptor_word(field, field_flags);
    short size = descriptor_word(field, cell_size);
    if (size <= 0)
        return;
    if (kind == horizontal_cells) {
        short cell = (short)((short)(mouse_x + 1 - cursor->left) / size);
        /* The last pixel belongs to the last complete cell. */
        if (cell > 0 && (cell + 1) * size > cursor->width)
            --cell;
        select_cell(cursor, field, cell);
    } else if (kind == vertical_cells) {
        short distance = (short)(mouse_y + st_word(st_baseline_word) - cursor->baseline);
        select_cell(cursor, field, (short)(distance / size));
    }
}

/* 0x101F82 find_page_field_at_mouse
   Returns 0 and fills the cursor words when the mouse is on an editable cell, otherwise the GEM
   object number under the mouse, or -1 for the background. */
short find_page_field_at_mouse(short field_count, short mouse_x, short mouse_y, void *tree, void *fields,
                               long object_out, long index_out, long x_out, long y_out, long width_out,
                               long height_out, long offset_out)
{
    st_put_word(st_field_hit_word, 0);
    short item = objc_find(tree, 0, gem_depth, mouse_x, mouse_y);
    if (item < 1)
        return -1;

    /* Later entries take precedence. An ordinary GEM button has no
       editable descriptor, so return the object number to the caller. */
    short index = field_count;
    unsigned char *field = NULL;
    do {
        if (index <= 0)
            return item;
        field = field_at(fields, --index);
    } while (descriptor_word(field, field_item) != item);
    if (descriptor_word(field, field_format) & skip_field)
        return item;
    if (descriptor_word(field, field_flags) == field_group) {
        item = group_hit(index, tree, field, mouse_x, mouse_y);
        if (item < 1)
            return -1;
        const unsigned char *group = page_descriptor(index);
        index = descriptor_word(group, first_child);
        short end = (short)(index + descriptor_word(group, child_count));
        for (; index < end; ++index) {
            field = field_at(fields, index);
            if (descriptor_word(field, field_item) == item)
                break;
        }
        if (index >= end || (descriptor_word(field, field_format) & skip_field))
            return item;
    } else {
        st_put_word(st_data_offset_word, 0);
    }
    struct page_cursor cursor = object_cursor(tree, index, item);
    cell_at_mouse(&cursor, field, mouse_x, mouse_y);
    save_cursor(&cursor, object_out, index_out, x_out, y_out, width_out, height_out, offset_out);
    st_put_word(st_selected_page_word, cursor.index);
    compute_field_drawing_bounds(cursor.width, cursor.height, field_at(fields, cursor.index));
    return 0;
}
