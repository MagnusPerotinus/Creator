/* Song timing tables and the menu indicators that follow them. */
#include "song_panel.h"
#include "menu_items.h"

/* rate_offset: song header byte whose bit 0 selects double resolution (1536 instead of 768 ticks
   per whole note). normal_step (loader word st_svc12_76_ptr) and normal_pre_roll (ticks) are
   doubled with it. */
enum {
    rate_offset = 0x32f, normal_ticks = 768, normal_step = 8, normal_pre_roll = 16,
    grid_divisions = 10, loop_divisions = 9, frame_rates = 4
};

/* 0x121D82 set_menu_check */
void set_menu_check(short checked, short item)
{
    void *tree = st_cell_pointer(st_menu_tree_ptr);
    if (checked)
        menu_check_item(item, tree);
    else
        object_clear_crossed(item, tree);
}

/* 0x122BE4 update_bar_zoom_label */
void update_bar_zoom_label(void)
{
    unsigned char *tree = st_cell_pointer(st_main_tree_ptr);
    unsigned char *label = st_read_pointer(tree + arrange_item * item_size + spec_offset);
    enum st_cell text = st_word(st_arrange_view_word) ? st_zoom_label_text : st_bar_label_text;
    st_write_pointer(label, atari_mem + text);
}

static void divide_whole_note(short ticks, enum st_cell divisors, enum st_cell table, int count)
{
    for (int index = 0; index < count; ++index) {
        short divisor = tick_interval(divisors, index);
        be_write16(atari_mem + table + index * 2, (uint16_t)(ticks / divisor));
    }
}

/* 0x121DE6 restore_resolution_and_preroll
   Rebuilds the grid, signature and frame tick tables for the song's resolution. */
void restore_resolution_and_preroll(void)
{
    short doubled = (short)(song_header_get(rate_offset) & 1);
    short scale = (short)(1 + doubled);
    short ticks = (short)(normal_ticks * scale);
    set_decoded(st_double_rate_ptr, doubled);
    set_decoded(st_svc12_76_ptr, normal_step * scale);
    be_write32(st_cell_pointer(st_pre_roll_ptr), (uint32_t)(normal_pre_roll * scale));
    st_put_word(st_whole_note_word, ticks);
    divide_whole_note(ticks, st_denominators_word, st_grid_ticks_word, grid_divisions);
    divide_whole_note(ticks, st_numerators_word, st_loop_ticks_word, loop_divisions);

    /* Frame intervals halve when the musical clock doubles. */
    for (int rate = 0; rate < frame_rates; ++rate) {
        uint16_t interval = (uint16_t)tick_interval(st_resolution_scale_word, rate);
        be_write16(atari_mem + st_frame_rates_word + rate * 2, (uint16_t)(interval << (1 - doubled)));
    }
    apply_song_transport_settings();
    update_signature_object(1);
    set_menu_check(decoded(st_double_rate_ptr), menu_resolution);
}
