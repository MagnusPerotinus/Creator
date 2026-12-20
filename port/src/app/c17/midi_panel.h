/* Offsets in the shared MIDI control page. The second row is used
   for the transform limits on each channel. */
#ifndef CREATOR_MIDI_PANEL_H
#define CREATOR_MIDI_PANEL_H
#include "page_focus.h"

enum {
    channel_count = 16, type_field = 16, note_field = 17, port_field = 18, second_row = 20,
    transform_page = 15, page_channels = 3, page_limits = 9, page_type = 5, page_note = 6,
    port_stride = 32, port_mask = 0xe0, port_shift = 5, thru_track = 1, thru_parameter = 3,
    normal_fields = 9, transform_fields = 17, refresh_panel = -101, mute_bit = 128
};

static inline unsigned char *panel_data(void)
{
    return st_cell_pointer(st_page_data_long);
}

static inline bool transforms(void)
{
    return atari_mem[st_midi_panel_selector_byte] >= transform_page;
}

static inline unsigned char *panel_table(void)
{
    return st_cell_pointer(st_selection_long) + st_word(st_panel_output_table_word);
}

#endif
