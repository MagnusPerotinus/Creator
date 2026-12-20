/* GEM selection and visibility are separate bits in the object tree.
   The VDI takes inclusive screen coordinates, even for an XOR overlay. */
#include "pattern_panel.h"

enum {
    selected = 1,            /* ob_state SELECTED */
    crossed = 4,             /* ob_state CROSSED */
    hidden = 0x80,           /* ob_flags HIDETREE */
    width_offset = 20,       /* ob_width, ob_height in a 24-byte OBJECT */
    height_offset = 22,
    rect_bytes = 8,
    full_screen = 10000,     /* added to an item for draw_object_at: clip to the whole screen, not the work area */
    mono_width = 640,
    mono_height = 400,
    replace_mode = 1,
    xor_mode = 3
};

/* 0x12FB9C object_select */
void object_select(short item, void *tree)
{
    object_set_state_bits(item, selected, tree);
}

/* 0x12FBA4 object_deselect */
void object_deselect(short item, void *tree)
{
    object_clear_state_bits(item, selected, tree);
}

/* 0x12FBB4 object_clear_crossed */
void object_clear_crossed(short item, void *tree)
{
    object_clear_state_bits(item, crossed, tree);
}

/* 0x12FBBC object_hide */
short object_hide(short item, void *tree)
{
    return object_set_flags(item, hidden, tree);
}

/* 0x12FBC6 object_unhide */
void object_unhide(short item, void *tree)
{
    object_clear_flags(item, hidden, tree);
}

static void invert_box(short left, short top, short width, short height, bool solid)
{
    unsigned char bounds[rect_bytes];
    be_write16(bounds, (uint16_t)left);
    be_write16(bounds + 2, (uint16_t)top);
    be_write16(bounds + 4, (uint16_t)(left + width - 1));
    be_write16(bounds + rect_bytes - 2, (uint16_t)(top + height - 1));
    short handle = st_word(st_vdi_word);
    vswr_mode(handle, xor_mode);
    if (solid)
        vsf_interior(handle, 1);
    vr_recfl(handle, bounds);
    vswr_mode(handle, replace_mode);
}

/* 0x12ED38 draw_object_highlight */
void draw_object_highlight(short item, void *tree)
{
    unsigned char left[2], top[2];
    objc_offset(tree, item, left, top);
    unsigned char *object = (unsigned char *)tree + item * item_size;
    invert_box((short)be_read16(left), (short)be_read16(top), (short)be_read16(object + width_offset),
               (short)be_read16(object + height_offset), true);
}

/* 0x12ECAC draw_object_at */
void draw_object_at(short item, short left, short top, void *tree)
{
    bool full = item >= full_screen;
    if (full)
        item = (short)(item - full_screen);
    object_set_position(0, 0, 0, tree);
    object_set_position(item, left, top, tree);
    if (full) {
        objc_draw(tree, item, gem_depth, 0, 0, mono_width, mono_height);
    } else {
        short height = (short)(st_word(st_font_height_word) + st_word(st_work_height_word));
        objc_draw(tree, item, gem_depth, st_word(st_work_x_word), st_word(st_work_y_word),
                  st_word(st_work_width_word), height);
    }
}

/* 0x1295E6 invert_rectangle */
void invert_rectangle(short left, short top, short width, short height)
{
    invert_box(left, top, width, height, false);
}
