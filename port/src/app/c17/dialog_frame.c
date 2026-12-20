/* GEM dialog geometry and the ordered start, grow, draw, shrink and
   finish operations used by both ordinary and nested dialogs. */
#include "dialog_frame.h"
#include <string.h>

/* root_left/root_top: offsets of ob_x and ob_y in the root OBJECT; replace_pixels: vro_cpyfm mode
   S_ONLY; screen_saved: screen flag bits 0 (page saved, save_page_screen) and 6 must both be set. */
enum {
    edge_inset = 3, frame_border = 4, root_left = 16, root_top = 18, small_box = 8,
    draw_depth = 8, screen_saved = 0x41, replace_pixels = 3, rectangle_bytes = 8
};

/* 0x12FD1A copy_screen_rectangle */
void copy_screen_rectangle(long source, long target, short left, short top, short width, short height)
{
    /* VDI receives two identical rectangles, with inclusive end points. */
    unsigned char points[rectangle_bytes * 2];
    be_write16(points, (uint16_t)left);
    be_write16(points + 2, (uint16_t)top);
    be_write16(points + 4, (uint16_t)(left + width));
    be_write16(points + rectangle_bytes - sizeof(uint16_t), (uint16_t)(top + height));
    memcpy(points + rectangle_bytes, points, rectangle_bytes);
    st_put_long(st_source_address_long, source);
    st_put_long(st_target_address_long, target);
    vro_cpyfm(st_word(st_vdi_word), replace_pixels, points, (struct MFDB *)(atari_mem + st_source_address_long),
              (struct MFDB *)(atari_mem + st_target_address_long));
}

/* Put the dialog at `origin` on one axis (negative: keep form_center's place), kept on screen. */
static void place_axis(short origin, void *root_word, enum st_cell position_cell,
                       enum st_cell size_cell, enum st_cell screen_size)
{
    if (origin < 0)
        return;
    short size = (short)(st_word(size_cell) + frame_border);
    st_put_word(size_cell, size);
    short limit = st_word(screen_size);
    if ((short)(origin + size) > limit)
        origin = (short)(limit - size);
    be_write16(root_word, (uint16_t)origin);
    short edge = (short)(origin - edge_inset);
    st_put_word(position_cell, edge < 0 ? 0 : edge);
}

/* form_dial: 0 FMD_START, 1 FMD_GROW, 2 FMD_SHRINK, 3 FMD_FINISH. */
static void animate_frame(short operation)
{
    form_dial(operation, small_box, small_box, small_box, small_box,
              st_word(st_dialog_left_word), st_word(st_dialog_top_word),
              st_word(st_dialog_width_word), st_word(st_dialog_height_word));
}

/* 0x10092A dialog_frame */
short dialog_frame(short left, short top, short flags, void *tree, short item)
{
    if (flags & frame_center) {
        form_center(tree, atari_mem + st_dialog_left_word, atari_mem + st_dialog_top_word,
                    atari_mem + st_dialog_width_word, atari_mem + st_dialog_height_word);
        unsigned char *root = tree;
        place_axis(left, root + root_left, st_dialog_left_word, st_dialog_width_word, st_screen_width_word);
        place_axis(top, root + root_top, st_dialog_top_word, st_dialog_height_word, st_screen_height_word);
    }
    clip_to_screen_if_needed(st_word(st_dialog_left_word), st_word(st_dialog_top_word),
                             (short)(st_word(st_dialog_width_word) - frame_border), st_word(st_dialog_height_word));
    if (flags & frame_start)
        animate_frame(0);
    if (flags & frame_grow)
        animate_frame(1);
    if (flags & frame_draw) {
        objc_draw(tree, flags & frame_subtree ? item : 0, draw_depth,
                  st_word(st_dialog_left_word), st_word(st_dialog_top_word),
                  st_word(st_dialog_width_word), st_word(st_dialog_height_word));
    }
    if (flags & frame_shrink)
        animate_frame(2);
    if (flags & frame_finish)
        animate_frame(3);

    if (!(flags & frame_restore))
        return 0;
    if ((st_word(st_screen_flags_word) & screen_saved) != screen_saved)
        return frame_restore;
    hide_mouse();
    copy_screen_rectangle(st_long(st_saved_screen_ptr), st_long(st_page_screen_ptr),
                          st_word(st_dialog_left_word), st_word(st_dialog_top_word),
                          st_word(st_dialog_width_word), st_word(st_dialog_height_word));
    return copy_screen_memory(st_cell_pointer(st_page_screen_ptr), st_cell_pointer(st_saved_screen_ptr));
}
