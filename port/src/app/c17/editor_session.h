/* State shared across the Arrange and event editor pages. */
#ifndef CREATOR_EDITOR_SESSION_H
#define CREATOR_EDITOR_SESSION_H

#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

enum {
    arrange_object = 3,             /* song object 3 holds the Arrange list */
    undo_object = 2,                /* svc_0B puts the replaced events here for Undo */
    first_track = 32,
    arrange_rows = 12,
    single_pane_rows = 10,
    list_item = 6,
    signature_item = 4,
    disabled_bit = 8,               /* GEM ob_state DISABLED */
    track_display = 12,             /* object header byte 12: editor display (bit 3 hyper, bits 0-2 definition) */
    hyper_bit = 8,
    definition_mask = 7,
    mode_stride = 2,
    arrange_setting = 0x324,        /* song header: Arrange mode on (!= 0) */
    locator_setting = 0x388,        /* song header: left locator; 9 stored locators follow, 4 bytes each */
    header_setting = 0x3b0,         /* song header: right locator; 9 stored locators follow */
    directory_offset = 0x400,       /* song header: table of object offsets */
    object_slot_bytes = 4,
    editor_ready = 19,
    force_slider = 1,
    solo_flag = 0x8000,
    relocation_mask = 0xb00         /* word to 0x4A038: byte 0x0B = edit finished, the play routine relocates */
};

static inline unsigned char *editor_tree(void)
{
    return st_cell_pointer(st_editor_tree_ptr);
}

static inline unsigned char *mode_rows(void)
{
    return atari_mem + st_mode_rows_word + editor_display_mode_index() * mode_stride;
}

static inline void list_coordinates(unsigned char *tree, short item)
{
    objc_offset((struct OBJECT *)tree, item, atari_mem + st_arrange_x_word, atari_mem + st_arrange_y_word);
}

static inline void select_working_object(short object)
{
    st_put_word(st_working_object_word, object);
    set_decoded(st_preview_object_ptr, object);
}

#endif
