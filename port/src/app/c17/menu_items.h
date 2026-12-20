/* GEM item numbers from port/tests/menu-items.csv. */
#ifndef CREATOR_MENU_ITEMS_H
#define CREATOR_MENU_ITEMS_H

enum menu_item {
    menu_load_song = 0x18, menu_save_song = 0x19, menu_load_system = 0x1a, menu_load_arrange = 0x1c,
    menu_save_arrange = 0x1d, menu_load_pattern = 0x1f, menu_save_pattern = 0x20,
    menu_load_sequence = 0x22, menu_save_sequence = 0x23, menu_import_midi = 0x25,
    menu_export_midi = 0x26, menu_delete_file = 0x28, menu_format_disk = 0x29, menu_new_song = 0x2a,
    menu_new_pattern = 0x2b, menu_new_arrange = 0x2c, menu_quit = 0x2d, menu_process_data = 0x2f,
    menu_transform = 0x30, menu_delete_keep = 0x32, menu_short_notes = 0x33, menu_double_notes = 0x34,
    menu_cut_inside = 0x36, menu_cut_outside = 0x37, menu_reverse_inside = 0x38, menu_cut_move = 0x39,
    menu_insert_move = 0x3a, menu_double_speed = 0x3c, menu_half_speed = 0x3d,
    menu_extract_channel = 0x3f, menu_demix = 0x40, menu_mixdown = 0x41, menu_extract_line = 0x43,
    menu_extract_all = 0x44, menu_lines_to_channels = 0x45, menu_overlap = 0x47, menu_legato = 0x48,
    menu_adaptive = 0x4a, menu_groove = 0x4b, menu_capture = 0x4c, menu_humanize = 0x4d,
    menu_quantize = 0x4e, menu_midi_thru = 0x5f, menu_input_handling = 0x60, menu_output_filter = 0x61,
    menu_key_remote = 0x63, menu_midi_click = 0x64, menu_true_program = 0x65, menu_true_volume = 0x66,
    menu_start_offset = 0x6d, menu_continue_offset = 0x6e, menu_clock_out = 0x6f,
    menu_position_pointer = 0x70, menu_clock_in = 0x71, menu_record_overdub = 0x73,
    menu_punch_overdub = 0x74, menu_screen_record = 0x75, menu_play_click = 0x76,
    menu_mouse_slider = 0x78, menu_dynamic_mouse = 0x79, menu_delay_ms = 0x7b, menu_position_ms = 0x7c,
    menu_position_frames = 0x7d, menu_couple = 0x7e, menu_resolution = 0x80, menu_paired_tracks = 0x81,
    menu_no_push = 0x83, menu_data_reduction = 0x84, menu_play_algorithm = 0x85, menu_sync = 0x87,
    menu_fittime = 0x89, menu_soft_link = 0x8a, menu_drum_map = 0x91, menu_universal_map = 0x92,
    menu_overview = 0x94, menu_notepad = 0x95, menu_disable_transpose = 0x96, menu_count_in = 0x97,
    menu_hyper = 0x99, menu_matrix = 0x9a, menu_graphic = 0x9b, menu_global_position = 0x9c,
    signature_menu = 0x9d, menu_mapped_drums = 0x9e, menu_track = 0xa0, menu_segment = 0xa1, menu_multi = 0xa2,
    menu_pattern = 0xa3, menu_arrange = 0xa4, menu_arrange_to_pattern = 0xa5
};

#endif
