/* The tempo interpreter shares a page with the loader's song settings. */
#include "field_edit.h"

/* grid_item, value_item: field ids; step_field: field redrawn after a grid change.
   ticks_offset .. status_offset: byte offsets in the song settings block.
   grid_codes, field_table: byte offsets into the st_value_keys_words area.
   dialog_id: negative, so the tree comes from Creator's own dialog table.
   save_screen: main page redraw flag (st_screen_flags_word, later passed to redraw_main_page). */
enum {
    grid_item = 14, value_item = 15, step_field = 10, ticks_offset = 8,
    divisor_offset = 22, code_offset = 7, grid_codes = 126, status_offset = 28,
    dialog_id = -16, field_table = 138, left_inset = 162, field_count = 17, save_screen = 64
};

/* 0x12873C forward_dialog_click_to_main_page */
short forward_dialog_click_to_main_page(short item)
{
    if (item < 0 && !st_word(st_editor_open_word)
        && (st_word(st_mouse_x_word) > st_word(st_position_left_word)
            || st_word(st_mouse_y_word) <= st_word(st_secondary_top_word))) {
        st_put_word(st_modal_input_word, 0);
        st_put_word(st_page_change_word, 0);
        main_page_mouse_click();
        st_put_word(st_modal_input_word, 1);
        st_put_word(st_page_change_word, 1);
    }
    return 0;
}

/* 0x1287AA redraw_tempo_interpreter_field */
void redraw_tempo_interpreter_field(long value, short index, void *field, void *page, long context)
{
    (void)index;
    (void)page;
    (void)context;
    unsigned char *data = st_cell_pointer(st_page_data_long);
    if (be_read16(field) == grid_item) {
        short ticks = tick_interval(st_grid_ticks_word, (short)value);
        be_write16(data + ticks_offset, (uint16_t)ticks);
        data[code_offset] = atari_mem[st_value_keys_words + grid_codes + (short)value];
        be_write16(data + divisor_offset, (uint16_t)(ticks >> 4));
        draw_dialog_value_field(step_field);
    } else if (be_read16(field) != value_item) {
        data[status_offset] = (unsigned char)((data[status_offset] & channel_mask) | note_on);
        return;
    }
    draw_dialog_value_field(3);
}

/* 0x128818 edit_tempo_interpreter */
void edit_tempo_interpreter(void)
{
    st_put_word(st_midi_panel_word, 3);
    save_field_and_enter_editor();
    st_put_word(st_screen_flags_word, save_screen);
    st_put_word(st_page_click_word, 1);
    st_put_word(st_page_change_word, 1);
    st_put_word(st_page_refresh_word, 1);
    st_write_pointer(atari_mem + st_page_update_hook, (const void *)(uintptr_t)update_screen_and_meters);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)redraw_tempo_interpreter_field);
    st_write_pointer(atari_mem + st_page_click_hook, (const void *)(uintptr_t)forward_dialog_click_to_main_page);
    run_dialog_at(dialog_id, 0, 0, atari_mem + st_value_keys_words + field_table, st_cell_pointer(st_song_settings_ptr),
                  (short)(st_word(st_track_flags_x_word) - left_inset), st_word(st_main_dialog_y_word), field_count);
    st_put_word(st_midi_panel_word, 0);
}
