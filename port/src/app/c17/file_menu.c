/* The menu title area doubles as the status line while a file operation is active. */
#include "song_files.h"

/* load_* and import_file are menu items with their own status texts; file_tree is the resource tree of
   the status line, status_text_offset the ob_spec of its object 1 (a TEDINFO whose text is replaced);
   progress_draw is item 0 plus draw_object_at's whole-screen flag (10000); stop_delay is a busy wait after
   stopping the song. */
enum {
    load_arrangement = 28, load_tracks = 31, load_sequence = 34, import_file = 37,
    file_tree = 17, status_text_offset = 36, progress_draw = 10000, stop_delay = 20000
};

static void *menu_label(short item)
{
    switch (item) {
    case load_arrangement: return atari_mem + st_load_arrange_text;
    case load_tracks: return atari_mem + st_load_pattern_text;
    case load_sequence: return atari_mem + st_load_sequence_text;
    case import_file: return atari_mem + st_load_midi_text;
    default: return st_read_pointer(st_cell_pointer(st_menu_tree_ptr) + item * item_size + spec_offset);
    }
}

/* 0x11520A update_file_menu_texts */
/* Show the label of menu item `item` (or `text` for file_banner) in the status line over the menu bar;
   a negative item draws the menu bar again. */
short update_file_menu_texts(short item, long text)
{
    st_put_word(st_file_mode_word, 0);
    if (item < 0) {
        if (!st_word(st_file_menu_state_word))
            return 0;
        st_put_word(st_file_menu_state_word, 0);
        return menu_bar((struct OBJECT *)st_cell_pointer(st_menu_tree_ptr), 1);
    }
    st_put_word(st_file_menu_state_word, 1);
    void *label = item == file_banner ? st_pointer((uint32_t)text) : menu_label(item);
    unsigned char address[4] = {0};
    rsrc_gaddr(0, file_tree, address);
    unsigned char *tree = st_read_pointer(address);
    if (tree) {
        st_write_pointer(st_read_pointer(tree + status_text_offset), label);
        draw_object_at(progress_draw, 0, 1, tree);
    }
    return 0;
}

/* 0x1152C8 show_song_load_error */
void show_song_load_error(void)
{
    alert_from_text(1, atari_mem + st_file_key_bl_byte);
}

/* 0x1152D8 show_file_write_error */
void show_file_write_error(void)
{
    alert_from_text(1, atari_mem + st_file_key_bm_byte);
}

/* 0x1152E8 file_result_passthrough */
short file_result_passthrough(short result)
{
    return result;
}

/* 0x1152EA stop_before_file_operation */
void stop_before_file_operation(void)
{
    if (decoded(st_run_ptr)) {
        main_button_command(file_stop);
        for (volatile int delay = stop_delay; delay >= 0; --delay) {
        }
    }
}
