/* Main page fields and labels. GEM text objects point to a TEDINFO
   whose first long is the address of the editable text. */
#include "pattern_panel.h"

enum {
    signature_offset = 0x1e,    /* song header unit_offset */
    resolution_offset = 0x20,   /* song header grid_offset */
    label_gap = 4,
    last_digit = 5,
    number_bytes = 10,
    restore_clip = -99          /* set_clip_rect full_screen value */
};

static short draw_item(void *tree, short item, short depth)
{
    return objc_draw(tree, item, depth, st_word(st_work_x_word), st_word(st_work_y_word),
                     st_word(st_work_width_word), st_word(st_work_height_word));
}

/* 0x123570 draw_object_label */
void draw_object_label(short item, void *tree, void *text)
{
    unsigned char left[2], top[2];
    objc_offset(tree, item, left, top);
    set_font_small();
    short baseline = (short)(be_read16(top) + st_word(st_font_height_word) + label_gap);
    draw_text_fast((short)be_read16(left), baseline, text);
    set_font_normal();
}

/* 0x1235F2 draw_signature_object */
short draw_signature_object(short item, void *tree)
{
    unsigned char *text = st_read_pointer(item_spec(tree, item));
    short resolution = (short)song_header_get(resolution_offset);
    short signature = (short)song_header_get(signature_offset);
    format_signature_and_resolution(signature, resolution, text);
    return draw_item(tree, item, 0);
}

static short draw_digits(short left, short top, short value, short skip, bool show_zero)
{
    char digits[number_bytes] = {0};
    short_to_text(value, skip, digits);
    if (!value && show_zero)
        digits[last_digit] = '0';
    return draw_field_text((short)(left + skip * char_width), top, digits + skip);
}

/* 0x103364 draw_number_field_zero_filled */
short draw_number_field_zero_filled(short handle, short left, short top, short value, short skip)
{
    (void)handle;
    return draw_digits(left, top, value, skip, true);
}

/* 0x1033AA draw_number_field */
short draw_number_field(short handle, short left, short top, short value, short skip)
{
    (void)handle;
    return draw_digits(left, top, value, skip, false);
}

/* 0x124174 draw_main_object */
void draw_main_object(short item)
{
    draw_item(main_tree(), item, 1);
}

/* 0x1241BE main_object_select */
void main_object_select(short item)
{
    object_select(item, main_tree());
    draw_main_object(item);
}

/* 0x12419E main_object_deselect */
void main_object_deselect(short item)
{
    object_deselect(item, main_tree());
    draw_main_object(item);
}

/* 0x124152 object_deselect_and_draw */
void object_deselect_and_draw(short item)
{
    object_deselect(item, main_tree());
    draw_object_highlight(item, main_tree());
}

/* 0x123C20 redraw_full_screen */
void redraw_full_screen(void)
{
    clip_to_screen_if_needed(0, 0, st_word(st_screen_width_word), st_word(st_screen_height_word));
}

/* 0x12EF7C clip_to_screen_if_needed
   Clips to the rectangle when it reaches past the screen edge, otherwise selects full-screen
   clipping (set_clip_rect ignores the other arguments then). */
void clip_to_screen_if_needed(short left, short top, short width, short height)
{
    if (st_word(st_screen_width_word) < (short)(width + left) ||
        st_word(st_screen_height_word) <= (short)(height + top)) {
        set_clip_rect(left, top, width, height);
    } else {
        set_clip_rect(restore_clip, st_word(st_saved_work_y_word), st_word(st_saved_work_width_word),
                      st_word(st_saved_work_height_word));
    }
}
