/* Main page object numbers and the synthetic commands passed by the
   keyboard, the remote control path and the track list. */
#ifndef CREATOR_MAIN_BUTTONS_H
#define CREATOR_MAIN_BUTTONS_H

#include "song_panel.h"

/* Values below 0x100 are GEM object indices in the main page tree; 0x270c-0x270f and 0x2b67 are
   synthetic commands that no object has. */
enum main_button {
    go_to_grid = 0x21, punch_button = 0x2a, undo_track = 0x2c, record_ready = 0x2d,
    record_button = 0x2f, rewind_button = 0x31, forward_button = 0x33,
    stop_button = 0x35, previous_entry = 0x37, next_entry = 0x39,
    play_button = 0x3b, pause_button = 0x3d, locate_left = 0x40, locate_right = 0x44,
    k_shortcut = 0x4b, mute_second = 0x4d, mute_third = 0x4e, mute_fourth = 0x4f,
    mute_first = 0x50, arrange_flags = 0x52, arrange_up = 0x53, arrange_down = 0x54,
    version_button = 0x56, step_up = 0x57, step_down = 0x59, cursor_button = 0x5b,
    channel_flags = 0x68, pattern_name = 0x6a, parameter_button = 0x6b,
    tempo_options = 0x6f, input_options = 0x73, track_flags = 0x74, sync_options = 0x76,
    track_list = 0x78, adjacent_track = 0x7a, matrix_button = 0x86, editor_button = 0x87,
    quantize_button = 0x88, solo_button = 0x89, mute_button = 0x8a, preset_button = 0x8b,
    remember_note = 0x270c, edit_cycle = 0x270d, previous_track = 0x270e,
    next_track = 0x270f, record_alternate = 0x2b67
};

/* Mouse button mask: 1 left, 2 right, 3 both. */
static inline short buttons(void)
{
    return st_word(st_mouse_buttons_word);
}

/* Kbshift-style modifier bits: 1 right Shift, 2 left Shift (shift_keys = 3), 4 Control, 8 Alternate. */
static inline short modifiers(void)
{
    return st_word(st_event_keys_word);
}

static inline short track_index(void)
{
    return st_word(st_selected_track_word);
}

static inline bool panel_active(void)
{
    return st_word(st_midi_panel_word) != 0;
}

static inline long track_directory_entry(void)
{
    int slot = track_index() + (st_word(st_selected_pattern_word) + 1) * tracks_per_pattern;
    return song_header_get((short)(directory_offset + object_slot_bytes * slot));
}

void draw_pending_arrange_logo(void);
void main_track_click(void);
void main_track_flags(short button, short object);
void main_track_preset(short object);
void main_track_undo(short object);
void main_transport_click(short button, short object);
void main_position_click(short button);

#endif
