/* Initial state for the native editor. Storage must remain writable: the
   C17 core edits labels, descriptors and settings in place. Unspecified
   cells, including the former 68000 instruction space, start at zero. */
#include <stdlib.h>
#include <string.h>
#include "application_memory.h"
#include "st_memory.h"
#include "pointer_slots.h"

_Alignas(16) unsigned char atari_mem[ATARI_MEM_SIZE];
_Alignas(16) unsigned char atari_sysvars[ATARI_SYSVARS_SIZE];

/* The loader and test programs all see the same state before main. Values
   below are logical words, independent of the host's byte order. */
#define WORDS(cell, ...) do { \
    static const uint16_t values[] = { __VA_ARGS__ }; \
    _Static_assert((cell) + sizeof values <= ATARI_MEM_SIZE, "word table outside memory"); \
    for (size_t i = 0; i < sizeof values / sizeof values[0]; ++i) \
        be_write16(atari_mem + (cell) + i * 2, values[i]); \
} while (0)
#define BYTES(cell, ...) do { \
    static const unsigned char values[] = { __VA_ARGS__ }; \
    _Static_assert((cell) + sizeof values <= ATARI_MEM_SIZE, "byte table outside memory"); \
    memcpy(atari_mem + (cell), values, sizeof values); \
} while (0)
#define TEXT(cell, str) do { \
    _Static_assert((cell) + sizeof(str) <= ATARI_MEM_SIZE, "label outside memory"); \
    memcpy(atari_mem + (cell), str, sizeof(str) - 1); \
} while (0)

static void __attribute__((constructor)) initialize_application(void)
{
    /* Parameter label metrics and cap / edge scanlines. The raw addresses below are
       parameter_raster_glyph_1e ... _138 of globals.h, offsets from st_raster_base_word (parameter_raster.c). */
    WORDS(st_raster_base_word,
        0x0002, 0x0003, 0x0005, 0x0005, 0x0006, 0x0006, 0x0002, 0x0003, 0x0005, 0x0005, 0x0004, 0x0002,
        0x0003, 0x0004, 0x0006);
    WORDS(0x28F12,
        -1, 0, 0x00FF, 0x0100, 0x0200, 0x0200, 0x0100, 0x00FF, 0, 0, 0, 0,
        -1, 0, 0, 0, 0, 0x8000, 0x4000, 0x4000, 0x8000);
    WORDS(0x28F44,
        -1, -1, 0, 0x007F, 0x00FF, 0x0100, 0x0200, 0x0200, 0x0200, 0x0200, 0x0100, 0x00FF,
        0, 0, 0, -1, 0, 0, 0x8000, 0xC000, 0xE000, 0x6000, 0x6000, 0x6000,
        0x4000, 0x8000);
    WORDS(0x28F7E,
        -1, 0xAAAA, 0x5555, -1, 0, 0x001F, 0x002A, 0x0055, 0x00FF, 0x0100, 0x0200, 0x0200,
        0x0200, 0x0200, 0x0200, 0x0200, 0x0100, 0x00FF, 0, -1, 0xE000, 0x5000, 0x8800, 0x1800,
        0xA800, 0x5800, 0x6800, 0x5800, 0x5000, 0x6000, 0x4000, 0x8000);
    WORDS(0x28FC0,
        -1, -1, 0x00FF, 0x01FF, 0x03FF, 0x03FF, 0x01FF, 0x00FF, 0, 0, 0, -1,
        -1, 0, 0, 0, 0, 0x8000, 0xC000, 0xC000, 0x8000);
    WORDS(0x28FF2,
        -1, 0, -1, 0x007F, 0x0080, 0x01FF, 0x03FF, 0x03FF, 0x03FF, 0x03FF, 0x01FF, 0x00FF,
        0, 0, -1, -1, 0, 0, 0x8000, 0x4000, 0x2000, 0xA000, 0xA000, 0xA000,
        0xC000, 0x8000);
    WORDS(0x2902C,
        -1, 0, 0, -1, -1, 0x001F, 0x0020, 0x0040, 0x00FF, 0x01FF, 0x03FF, 0x03FF,
        0x03FF, 0x03FF, 0x03FF, 0x03FF, 0x01FF, 0x00FF, -1, -1, 0xE000, 0x5000, 0x8800, 0x1800,
        0xA800, 0xC800, 0xC800, 0xC800, 0xD000, 0xE000, 0xC000, 0x8000);

    /* Parameter fields, time steps and grid names */
    WORDS(st_horizontal_inset_word, 1);
    WORDS(st_vertical_inset_word, 1);
    WORDS(st_draw_limit_word, 16);
    WORDS(st_dialog_layout_word, 1);
    WORDS(st_page_draw_word, 1);
    WORDS(st_data_offset_word, 0, 0x1819, 0x1E1E);
    /* Both indexed by the SMPTE frame format (st_frame_format_ptr): 80 and 25 times 24, 25, 30, 30. */
    WORDS(st_time_steps_word, 0x0780, 0x07D0, 0x0960, 0x0960);
    WORDS(st_frame_rates_word, 0x0258, 0x0271, 0x02EE, 0x02EE);
    TEXT(0x31456, "   \0003:2\0002:1\0002:3\0001:2");
    TEXT(st_hex_digits_text, "0123456789ABCDEF");
    BYTES(st_binary_offsets_byte,
        0, 4, 6, 9, 14, 17, 24, 29, 35, 38, 48, 54,
        62, 70, 72, 76, 80, 84, 87, 105, 110, 0x96);
    BYTES(st_four_offsets_byte,
        3, 11, 17, 25, 30, 37, 49, 53, 63, 67, 71, 81,
        86);
    WORDS(st_output_fields_words,
        3, 1, 0, 1, 2, 201, 1, 7, 1, 0, 1, 4,
        201, 1, 5, 1, 0, 1, 8, 201, 1, 4, 1, 0,
        1, 16, 201, 1, 8, 1, 0, 1, 32, 201, 1, 6,
        1, 0, 1, 64, 201, 1, 9, 1, 0, 1, 128, 201,
        1, 11, 0, 0, 1, 2, 200, 1);
    WORDS(st_double_click_ticks_long, 0, 45);
    WORDS(st_position_step_word, 1);
    WORDS(st_digit_step_long, 0, 0x2710);
    /* step per digit position (10000, 1000, 100, 10, 1), read by field_steps.c */
    WORDS(st_digit_table_word, 0x2710, 0x2710, 0x2710, 0x03E8, 0x03E8, 100, 10, 1, 1);
    WORDS(st_tempo_step_long, 0, 1);
    WORDS(st_time_step_long, 0, 1);
    /* Step tables for value_table_step (storage.c): the first word is the number of entries it searches
       (narrow: 6, so its last value 128 is never reached). */
    WORDS(st_steps_wide_word,
        23, 0xFF40, 0xFF80, 0xFFA0, -64, -48, -32, -24, -16, -12, -8, 0,
        8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 0x0180, 0x0300);
    WORDS(st_steps_medium_word,
        19, 0xFF94, 0xFFA0, 0xFFAC, 0xFFB8, -60, -48, -36, -24, -12, 0, 12,
        24, 36, 48, 60, 72, 84, 96, 108);
    WORDS(st_steps_narrow_word, 6, 0, 4, 8, 16, 32, 64, 128);
    WORDS(st_steps_pair_word, 1, 10);
    WORDS(st_midi_parameter_word, 1);
    WORDS(st_parameter_format_word, 11);
    WORDS(st_parameter_width_word, 11);
    WORDS(st_format_limit_word, 255);
    BYTES(st_format_arg_byte, 0, 0, 32);
    TEXT(st_format_pad_byte, " ");
    TEXT(st_quoted_char_text, "'x'\000        \000-1:4\000-1:2");
    TEXT(st_field_space_text,
        "    \000 1:2\000 1:4\000 1:8\000 fix\00016 A16 B16 C16 D16 E16 F 8 A 8 B 8 C 8 D 8 E 8 F8-121216fi"
        "veseptnineFree-end\000    Us 1Us 2Us 3Us 4Us 5Us 6Us 7Us 8Us 9Us10Us11Us12Us13Us14Us15"
        "Us16-end\000 def \000    4\000 4- 6\000    6\000    8\000 8-12\000   12\000   16\00016-24\000   24\000   32\00032-48\000  "
        " 48\000   64\00064-96\000   96\000  768\000 M \000 S \000 w \000 U ");
    TEXT(st_missing_marker_text, "[3][ASCII END MARK MISSING][BAD]\000~");
    TEXT(st_key_ky_byte, "KY");
    TEXT(st_key_no_byte, "NO");
    TEXT(st_key_tr_byte, "TR");
    TEXT(st_key_b2_byte, "B2");
    TEXT(st_key_b4_byte, "B4");
    TEXT(st_key_sy_byte, "SY");
    TEXT(st_key_es_byte, "ES");
    TEXT(st_key_ct_byte, "CT");
    TEXT(st_key_us_byte, "US");
    TEXT(st_test_messages_text, "[2][Test all Messages\?][Cancel|OK]");
    TEXT(st_unavailable_text, "[3][Not available][OK]");
    TEXT(st_field_limit_text, "[1][maxpar>1024!!][BAD]");
    BYTES(st_field_choices_byte, 32, 0xF9, 32);
    TEXT(st_val_text, "VAL");
    TEXT(st_puser_text, " PUSER 5");
    TEXT(st_all_text, "ALL");
    TEXT(st_org_text, "ORG\0001/");
    TEXT(st_spaced_all_text, " ALL\000RE\000UN");

    /* Track, segment, groove and transform dialogs */
    TEXT(st_undefined_text, "undef.");
    BYTES(st_length_key_byte, 76, 69, 0, 32, 48);
    TEXT(st_blank_control_text, "                  ");
    TEXT(st_smpte_text, "SMPTE   ");
    TEXT(st_scan_text, "    SCAN");
    TEXT(st_lock_text, "    LOCK");
    TEXT(st_ltc_text, "LTC");
    TEXT(st_tcm_text, "TCM");
    TEXT(st_vitc_text, "VITC");
    TEXT(st_positive_limit_text, " (+)");
    TEXT(st_negative_limit_text, " (-)\000NR\000TE\000TL");
    TEXT(st_double_rate_text, "/1536");
    TEXT(st_normal_rate_text, "/768 ");
    TEXT(st_unknown_text, "(\?)");
    TEXT(st_img_text, " IMG ");
    TEXT(st_missing_next_text, "[3][No NEXT Object!][ BAD ]");
    TEXT(st_bad_resource_text, "[3][Problem in resource][ BAD ]");
    TEXT(st_move_object_text, "Please move object");
    WORDS(st_phase_factor_word, 0x0100);
    BYTES(st_split_fields_byte, 0, 10, 0, 0, 0, 1);
    WORDS(st_split_last_track_word, 16, 1, 2, 0, 8, 2, 1);
    WORDS(st_split_last_pattern_word, 99, 1, 2, 0, 14, 4, 1);
    WORDS(st_target_track_limit_word, 16, 1, 2, 0, 12, 6, 1);
    WORDS(st_target_pattern_limit_word, 99);
    WORDS(st_pattern_dialog_words,
        1, 2, 0, 16, 8, 1, 16, 1, 2, 0, 6, 0,
        1, 99, 1, 2, 0, 8, 2, 1, 99, 1, 2);
    WORDS(st_copy_source_word, 1);
    WORDS(st_source_pattern_word, 1);
    WORDS(st_copy_target_track_word, 1);
    WORDS(st_copy_target_pattern_word, 1);
    WORDS(st_segment_repeats_word, 1);
    WORDS(st_copy_end_long, 0, 0x0300);
    WORDS(st_segment_channels_word, 0, 0, 0, 0x0FA0);
    WORDS(st_fit_tempo_long, 20);
    WORDS(st_segment_fields_words,
        7, 0, 1, 16, 1, 2, 0, 12, 4, 1, 16, 1,
        2, 0, 5, 2, 1, 99, 1, 2, 0, 10, 6, 1,
        99, 1, 2, 0, 25, 8, 0, 1, 1, 80, 0, 23,
        10, 1, 0x270F, 1, 2, 0, 17, 12, 0xE200, 0x7D00, 1, 66,
        2, 18, 16, 0xE200, 0x7D00, 1, 66, 2, 21, 20, 0xE200, 0x7D00,
        1, 66, 2, 29, 24, 0, 1, 1, 201, 0, 30, 24,
        0, 1, 2, 201, 0, 31, 24, 0, 1, 4, 201, 0,
        32, 24, 0, 1, 8, 201, 0, 33, 24, 0, 1, 16,
        201, 0, 34, 24, 0, 1, 32, 201, 0, 35, 24, 0,
        1, 64, 201, 0, 36, 24, 0, 1, 128, 201, 0, 37,
        24, 0, 1, 0x0100, 201, 0, 38, 24, 0, 1, 0x0200, 201,
        0, 39, 24, 0, 1, 0x0400, 201, 0, 40, 24, 0, 1,
        0x0800, 201, 0, 41, 24, 0, 1, 0x1000, 201, 0, 42, 24,
        0, 1, 0x2000, 201, 0, 43, 24, 0, 1, 0x4000, 201, 0,
        44, 24, 0, 1, 0x8000, 201);
    WORDS(st_copy_limit_long, 7, -1);
    BYTES(st_duplicate_window_byte, 0, 0, 0, 0, 0, 0, 15, 23);
    BYTES(st_duplicate_off_byte, 0, 23, 15, 95, 23, 7);
    BYTES(st_duplicate_mode_byte, 1, 1, 1, 1, 1, 1, 3, 2, 0, 0, 1, 1);
    WORDS(st_capture_grid_word, 11);
    WORDS(st_phase_multiplier_long, 0, 0xFA05);
    WORDS(st_groove_data_words,
        48, 96, 144, 52, 96, 148, 56, 96, 152, 60, 96, 156,
        64, 96, 160, 68, 96, 164, 96, -1, -1, 104, -1, -1,
        112, -1, -1, 120, -1, -1, 128, -1, -1, 136, -1, -1,
        64, 96, 128, 48, 64, 96, 128, 144, -1, -1, -1, 38,
        77, 115, 154, -1, -1, -1, -1, 27, 55, 82, 110, 137,
        165, -1, -1, 21, 43, 64, 85, 107, 128, 149, 170, 24,
        0, 6, 1, 17, 0, 4, 24, 0, 6, 1, 17, 0,
        4, 25, 0, 7, 1, 17, 0, 4, 26, 0, 8, 1,
        17, 0, 4, 27, 0, 9, 1, 17, 0, 4, 29, 0,
        10, 1, 17, 0, 4, -1, 0, 0, 15, 1, 21, 1,
        -2, 16, 1, 99, 1, 3, 1, -3, 32, 1, 127, 1,
        24, 1, -4, 48, 0, 100, 1, 3, 1, -5, 0, 0,
        15, 16, 3, 1);
    WORDS(st_track_grid_word, -2);
    WORDS(st_range_fields_words,
        13, 0, 0xE200, 0x7D00, 1, 60, 2, 14, 4, 0xE200, 0x7D00, 1,
        60, 2, 4, 8, 0, 3, 1, 30, 0, 9, 10, 1,
        99, 1, 1, 0, 7, 12, 0, 15, 1, 25, 0, 6,
        14, 0, 15, 1, 25, 0, 3, 0, 1, 99, 1, 12,
        1, 4, 1, 1, 99, 1, 12, 1, 5, 2, 0, 1,
        1, 201, 1, 6, 3, 0, 1, 1, 201, 1);
    BYTES(st_first_pattern_byte, 1);
    BYTES(st_last_pattern_byte, 1);
    BYTES(st_any_channel_byte, 1);
    BYTES(st_include_muted_byte, 1);
    BYTES(st_transform_ids_byte, 0, 32);
    BYTES(st_transform_fields_words,
        0, 33, 0, 34, 0, 35, 0, 39, 0, 9, 0, 10,
        0, 11, 0, 12, 0, 38, 0, 0, 0, 11, 0xFF, 0xFF,
        0, 0, 0, 10, 0, 1, 0, 3, 0, 1, 0, 12,
        0, 0, 0, 40, 0, 1, 0, 8, 0, 0, 0, 3,
        0, 18, 0, 0, 0, 0, 0, 1, 0, 1, 0, 127,
        0, 1, 0, 23, 0, 0, 0, 0, 0, 3, 0, 4,
        0, 127, 0, 1, 0, 19, 0, 0, 0, 0, 0, 3,
        0, 16, 0, 127, 0, 1, 0, 21, 0, 0, 0, 0,
        0, 3, 0, 64, 0, 127, 0, 1, 0, 17, 0, 1,
        0, 0, 0, 3, 0, 1, 0, 127, 0, 1, 0, 20,
        0, 1, 0, 0, 0, 3, 0, 4, 0, 127, 0, 1,
        0, 22, 0, 1, 0, 0, 0, 3, 0, 16, 0, 127,
        0, 1, 0, 58, 0, 2, 0, 0, 0, 1, 0, 1,
        0, 80, 0, 1, 0, 61, 0, 2, 0, 0, 0, 1,
        0, 2, 0, 80, 0, 1, 0, 55, 0, 2, 0, 0,
        0, 1, 0, 4, 0, 80, 0, 1, 0, 66, 0, 2,
        0, 0, 0, 1, 0, 8, 0, 80, 0, 1, 0, 25,
        0, 4, 0xE2, 0, 125, 0, 0, 1, 0, 66, 0, 2,
        0, 26, 0, 8, 0xE2, 0, 125, 0, 0, 1, 0, 66,
        0, 2, 0, 33, 0, 12, 0, 0, 125, 0, 0, 1,
        0, 70, 0, 2, 0, 37, 0, 16, 0, 0, 125, 0,
        0, 1, 0, 70, 0, 2, 0, 27, 0, 20, 0, 0,
        39, 15, 0, 1, 8, 72, 0, 0, 0, 28, 0, 22,
        0, 0, 39, 15, 0, 1, 8, 72, 0, 0, 0, 29,
        0, 24, 0, 7, 0, 15, 0, 16, 0, 8, 0, 1,
        0, 30, 0, 25, 0, 0, 0, 15, 0, 1, 0, 21,
        0, 1, 0, 34, 0, 26, 0, 0, 0, 15, 0, 1,
        0, 21, 0, 1, 0, 31, 0, 27, 0, 0, 0, 127,
        0, 1, 0, 9, 0, 1, 0, 35, 0, 28, 0, 0,
        0, 127, 0, 1, 0, 9, 0, 1, 0, 32, 0, 29,
        0, 0, 0, 0xFF, 0, 1, 0, 3, 0, 1, 0, 36,
        0, 30, 0, 0, 0, 0xFF, 0, 1, 0, 3, 0, 1,
        0, 39, 0, 31, 0, 7, 0, 15, 0, 16, 0, 10,
        0, 1, 0, 40, 0, 34, 0xFF, 0xFC, 0, 15, 0, 1,
        8, 21, 0, 0, 0, 41, 0, 36, 0xFF, 0xFC, 0, 127,
        0, 1, 8, 11, 0, 0, 0, 42, 0, 38, 0xFF, 0xFC,
        0, 0xFF, 0, 1, 8, 3, 0, 0, 0, 43, 0, 40,
        0xFF, 0xFF, 117, 48, 0, 1, 8, 70, 0, 0, 0, 49,
        0, 42, 0, 0, 0, 5, 0, 1, 0, 0xA2, 0, 1,
        0, 57, 0, 44, 0xFC, 25, 39, 15, 0, 1, 0, 2,
        0, 0, 0, 60, 0, 54, 0xFF, 0x9D, 125, 3, 0, 1,
        0, 0xA4, 0, 2, 0, 53, 0, 48, 0, 0, 39, 15,
        0, 1, 0, 3, 0, 0, 0, 54, 0, 50, 0, 0,
        39, 15, 0, 1, 0, 3, 0, 0, 0, 3, 0, 58,
        0, 0, 0, 2, 0, 1, 0, 0x80, 0, 1, 0, 8,
        0, 1, 0, 0, 0, 1, 0, 0x80, 0, 0xC9, 0, 1,
        0, 64, 0, 2, 0, 0, 0, 1, 0, 16, 0, 80,
        0, 1, 0, 63, 0, 53, 0, 0, 0, 4, 0, 1,
        0, 21, 0, 1, 0xFF, 0xFF, 0, 60, 0, 0, 0, 0xFF,
        0, 1, 0, 26, 0, 1, 103, 49);
    TEXT(st_delete_short_text, "*DelShor");

    /* Track operations and event editor */
    TEXT(st_double_prompt_byte, "g2");
    TEXT(st_short_note_tag_byte, "*\010 Check");
    TEXT(st_undo_text, "*Undo*  ");
    TEXT(st_split_missing_byte, "g5");
    TEXT(st_split_occupied_byte, "g6\000*EXTRACT");
    TEXT(st_illegal_track_text, "[3][Illegal Track/Pattern][CANCEL]");
    TEXT(st_record_ok_text, "** OK **");
    TEXT(st_punched_text, "*PUNCHED");
    TEXT(st_dubbed_text, "*DUBBED \000g7");
    TEXT(st_split_empty_byte, "g8");
    TEXT(st_split_confirm_byte, "g9");
    TEXT(st_split_continue_byte, "ga");
    TEXT(st_split_same_byte, "gb");
    TEXT(st_same_pattern_byte, "gc");
    TEXT(st_occupied_track_byte, "gd");
    TEXT(st_overlap_key_byte, "ge");
    TEXT(st_self_copy_key_byte, "gf");
    TEXT(st_missing_source_byte, "gg");
    TEXT(st_destination_ghost_text, "[3][Destination is GHOST track][ABORT]");
    TEXT(st_occupied_copy_byte, "gh");
    TEXT(st_copy_full_byte, "gi");
    TEXT(st_large_segment_byte, "gj");
    TEXT(st_segment_text, "*SEGCOPY");
    TEXT(st_confirm_merge_byte, "gk");
    TEXT(st_merge_source_byte, "gl");
    TEXT(st_use_copy_text, "[3][   Use|  - COPY-| for copying tracks!][  OK  ]");
    TEXT(st_merge_full_byte, "gm");
    TEXT(st_merge_space_byte, "gn");
    TEXT(st_merged_text, "*MERGED*");
    TEXT(st_new_name_text, "* New * ");
    TEXT(st_undo_space_byte, "go");
    TEXT(st_insert_move_byte, "gp");
    TEXT(st_cut_move_byte, "gq");
    TEXT(st_insert_move_text, "*Ins&Mov");
    TEXT(st_cut_move_text, "*Cut&Mov");
    TEXT(st_empty_cut_byte, "gr");
    TEXT(st_cut_outside_byte, "gs");
    TEXT(st_cut_inside_byte, "gt");
    TEXT(st_reverse_byte, "gu");
    TEXT(st_cut_range_byte, "gv");
    TEXT(st_cut_inside_text, "*CutInsd");
    TEXT(st_cut_outside_text, "*CutOuts");
    TEXT(st_reverse_text, "*revers ");
    TEXT(st_double_tag_text, "*Double ");
    TEXT(st_half_tag_text, "*Half   ");
    TEXT(st_ghost_name_text, "*GHOST* ");
    TEXT(st_fixed_text, "*Fixed  ");
    TEXT(st_humanize_text, "*Humaniz");
    TEXT(st_length_text, "*Length*");
    TEXT(st_reserve_key_byte, "gw");
    TEXT(st_key_gx_byte, "gx");
    TEXT(st_dynamic_error_byte, "gy");
    TEXT(st_dynamic_tag_text, "*Dynamic");
    TEXT(st_replace_track_byte, "gz");
    TEXT(st_mixed_channels_byte, "G1");
    TEXT(st_arrcopy_text, "*ArrCopy");
    TEXT(st_stop_range_byte, "G2");
    TEXT(st_delete_events_text, "*DeletEv");
    TEXT(st_transform_events_text, "*TransEv");
    WORDS(st_graphic_enabled_word, 1);
    WORDS(st_preview_enabled_word, 1);
    WORDS(st_page_words_word, 2);
    WORDS(st_default_note_word, 1);
    WORDS(st_default_velocity_word, 120);
    WORDS(st_extension_x_word, 104, 136, 168, 200, 232, 0x0108, 0x0128);
    WORDS(st_length_x_word, 0, 104, 168, 184);
    WORDS(st_value_x_word, 224, 0x0100, 0x0167);
    WORDS(st_defaults_long, 128, 64);
    WORDS(st_default_values_word,
        64, 144, 64, 64, 160, 64, 0, 176, 1, 0, 192, 0,
        0, 208, 0, 0, 224, 0, 64, 240, 0, 0, 112, 1,
        120);
    WORDS(st_editor_chars_word, 46);
    WORDS(st_entry_rows_word, 10);
    WORDS(st_event_column_word, 2);
    WORDS(st_skip_extensions_word, 1);
    WORDS(st_editor_filters_word, 1);
    WORDS(st_filter_ids_word, 9, 8, 13, 11, 10, 15, 12, 14, 16, 18, 17);
    WORDS(st_step_index_word, 16);
    WORDS(st_requested_height_word,
        100, 0, 0, 1, 127, 1, 2, 1, 0, 0, 0xFF81, 127,
        1, 3, 1);
    WORDS(st_tempo_field_long,
        0, 0, 25, 250, 1, 3, 1, 0, 0, 111, 0x7D02, 1,
        164, 2);
    WORDS(st_value_field_long, 0, 0, 0, 127, 1, 3, 1);
    WORDS(st_alternate_field_long, 0, 0, 0, 255, 1, 28, 1);
    WORDS(st_wide_field_long,
        0, 0, 0, 255, 1, 3, 1, 0, 0, 0, 127, 1,
        0x01E5, 1, 0, 0, 0xE200, 0x7D00, 1, 66, 4, 0, 0, 0,
        0x7D00, 1, 70, 4, 0, 0, 10, 14, 1);
    WORDS(st_field_width_word, 7, 1, 0, 0, 1, 16, 1, 0, 1);
    WORDS(st_limit_field_long, 0, 0, 1, 16, 1, 2, 1);
    WORDS(st_arrange_text_word, 1);
    BYTES(st_codes_byte,
        5, 6, 7, 26, 28, 29, 30, 14, 15, 31, 9, 12,
        13, 27);
    BYTES(st_inputs_byte,
        0x81, 0x84, 0x8E, 0x94, 0x99, 0x9A, 0x9E, 0x8F, 0xB2, 0x92, 0x86, 0xB3,
        0x91, 0x80);
    WORDS(st_decode_table_long,
        1, 0x0203, 0x0481, 0x848E, 0x0886, 0x0A0B, 0xB391, 0x8FB2, 0x1011, 0x1213, 0x1415, 0x1617,
        0x1819, 0x9480, 0x999A, 0x9E92);
    WORDS(st_event_text_word, 1);
    WORDS(st_arrange_edges_word, 0, 40, 114, 132, 150, 168, 186);
    WORDS(st_arrange_step_long,
        0, 0, 0, 99, 1, 1, 1, 0, 0, 0xE200, 0x7D00, 1,
        71, 4);
    /* 1 << n for the 16 channels, then a run of spaces */
    WORDS(st_channel_bits_word,
        1, 2, 4, 8, 16, 32, 64, 128, 0x0100, 0x0200, 0x0400, 0x0800,
        0x1000, 0x2000, 0x4000, 0x8000, 0, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020,
        0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020, 0x2020,
        0x2020, 0x2020, 0x2020, 0x2000);
    BYTES(st_remove_release_byte, 101, 49, 0, 101, 50);
    TEXT(st_last_entry_byte, "e3");
    TEXT(st_add_failed_text, "[3][Couldn't add entry][CANCEL]");

    /* Settings and length operations */
    TEXT(st_default_entry_text, "pattern:      ");
    TEXT(st_arrange_error_text, "Error in do_arr_val");
    TEXT(st_pattern_label_text, "pattern:");
    TEXT(st_open_length_byte, "e4");
    TEXT(st_zero_length_byte, "e5");
    TEXT(st_pattern_error_text, "ERROR: NOT P_PATT!");
    WORDS(st_signature_table_words, 0x6536, 0, 75, 17);
    TEXT(st_extension_padding_text, "                                                          ");
    TEXT(st_screen_warning_text,
        "[1][WARNING! (  )|Something strange has happened.| |Try to avoid!][ I will ]");
    WORDS(st_load_pending_word, 1);
    WORDS(st_remote_buttons_word, 59);
    WORDS(st_settings_fields_words,
        47, 53, 45, 61, 49, 42, 51, 0x270E, 0x270D, 0x270F, 2, 0,
        0, 1, 1, 201, 1, 5, 1, 0, 1, 1, 201, 1,
        3, 2, 0, 1, 1, 201, 1, 6, 3, 0, 1, 1,
        201, 1, 7, 4, 0, 1, 1, 201, 1, 8, 5, 0,
        1, 1, 201, 1, 4, 6, 0, 1, 1, 201, 1, 9,
        7, 0, 1, 1, 201, 1, 11, 8, 0, 1, 1, 201,
        1, 13, 9, 0, 1, 1, 201, 1, 14, 10, 0, 1,
        1, 201, 1);
    TEXT(st_track_warning_text, "[1][WARNING!|Track    not empty][Cancel]");
    BYTES(st_process_fields_byte, 0, 6);
    WORDS(st_length_fields_words,
        0, 1, 16, 1, 2, 0, 8, 2, 0, 10, 1, 4,
        0, 12, 4, 0xFFA0, 96, 1, 2, 0, 16, 6, 0xFF81, 127,
        1, 2, 0, 18, 8, -2, 4, 1, 5, 0, 30, 10,
        0, 127, 1, 6, 0, 29, 12, 0, 127, 1, 6, 0,
        14, 14, 0x8300, 0x7D00, 1, 70, 2, 42, 18, 0xE200, 0x7D00, 1,
        66, 2, 43, 22, 0xE200, 0x7D00, 1, 66, 2, 21, 26, 1,
        127, 1, 2, 0, 22, 28, 1, 127, 1, 2, 0, 31,
        30, 0, 1, 1, 80, 1, 32, 32, 0, 1, 1, 80,
        1, 34, 34, 0, 1, 1, 80, 1, 36, 36, 0, 1,
        1, 80, 1, 37, 38, 0, 1, 1, 80, 1, 39, 40,
        0, 1, 1, 80, 1, 35, 42, 0, 1, 1, 80, 1,
        46, 44, 0, 1, 1, 80, 1, 38, 46, 0, 1, 1,
        80, 1, 33, 50, 0, 1, 1, 80, 1, 10, 52, -17,
        16, 1, 27, 0, 4, 0, 1, 192, 1, 70, 0, 6,
        2, 1, 100, 1, 2, 0, 3, 0, 6, 16, 14, 0,
        5, 5, 4, 6, 16, 14, 0, 5, 7, 8, 6, 16,
        14, 0, 5, 9, 12, 6, 16, 14, 0, 5, 11, 16,
        6, 16, 14, 0, 5, 13, 20, 6, 16, 14, 0, 5,
        15, 0, 0, 1, 1, 200, 0, 16, 0, 0, 1, 2,
        200, 0, 17, 0, 0, 1, 4, 200, 0, 18, 0, 0,
        1, 8, 200, 0, 19, 0, 0, 1, 16, 200, 0, 20,
        0, 0, 1, 32, 200, 0, 21, 0, 0, 1, 64, 200,
        0, 22, 0, 0, 1, 128, 200, 0, 23, 0, 0, 1,
        0x0100, 200, 0, 24, 0, 0, 1, 0x0200, 200, 0, 25, 0,
        0, 1, 0x0400, 200, 0, 26, 0, 0, 1, 0x0800, 200, 0,
        27, 0, 0, 1, 0x1000, 200, 0, 28, 0, 0, 1, 0x2000,
        200, 0, 29, 0, 0, 1, 0x4000, 200, 0, 30, 0, 0,
        1, 0x8000, 200, 0, 6, 0, 0, 1, 1, 80, 0, 8,
        2, 0, 16, 1, 2, 0, 10, 4, 0, 15, 1, 25,
        0, 11, 4, 0, 5, 16, 30, 0, 13, 6, 1, 127,
        1, 6, 0, 15, 8, 1, 127, 1, 2, 0, 18, 10,
        1, 127, 1, 6, 0, 22, 12, 0, 127, 1, 2, 0,
        24, 14, 0, 1, 1, 80, 0, 26, 8, 0, 5, 4,
        30, 1, 6, 34, 0, 0x7FFF, 1, 70, 0, 6, 0, 1,
        0x0300, 1, 70);
    WORDS(st_length_input_word, 48);
    WORDS(st_screen_countdown_word, 3);
    WORDS(st_previous_display_word, -1);
    WORDS(st_meter_depth_word, 13);
    WORDS(st_previous_slot_word, 1);
    WORDS(st_preview_packet_long, 192);
    BYTES(st_preview_channel_byte, 0, 127, 0xFF, 0xFF, 0xFF);
    WORDS(st_midi_panel_refresh_mode_word, 3);
    BYTES(st_selection_table_words,
        0, 5, 0, 18, 0, 0, 0, 5, 0, 1, 16, 4,
        0, 1, 0, 5, 0, 17, 0, 0, 0, 127, 0, 1,
        16, 2, 0, 1, 0, 4, 0, 16, 0, 10, 0, 14,
        0, 1, 16, 5, 0, 1, 0, 17, 0, 0, 0, 17,
        0, 1, 0, 31, 0, 0, 0, 3, 0, 5, 0, 18,
        0, 0, 0, 5, 0, 1, 16, 6, 0, 1, 0, 4,
        0, 16, 0, 10, 0, 18, 0, 1, 1, 5, 0, 1,
        0, 5, 0, 17, 0, 0, 0, 127, 0, 1, 0, 32,
        0, 1, 0, 14, 0, 18, 0, 0, 0, 5, 0, 1,
        0, 30, 0, 1, 0, 23, 0, 0, 0, 21, 0, 1,
        0, 31, 0, 0, 0, 3, 0, 21, 0, 0, 0, 20,
        0, 1, 0, 31, 0, 0, 0, 3, 0, 19, 0, 0,
        0, 19, 0, 1, 0, 8, 0, 0, 0, 3, 0, 10,
        0, 0, 0, 18, 0, 1, 0, 31, 0, 0, 0, 3,
        0, 22, 0xFF, 0xFF, 0, 0x80, 0, 0xF0, 0, 1, 1, 4,
        0, 1, 0, 5, 0xFF, 0xF4, 0, 0, 0, 127, 0, 1,
        0, 3, 0, 1, 0, 6, 0xFF, 0xF3, 0, 0, 0, 127,
        0, 1, 0, 3, 0, 1, 0, 7, 0xFF, 0xF3, 0, 0,
        0, 1, 0, 0x80, 0, 81, 0, 1, 0, 24, 0, 0,
        0, 22, 0, 1, 0, 8, 0, 0, 0, 3, 0xFF, 0xFD,
        0, 0, 0, 0, 0, 127, 0, 1, 2, 12, 0, 1,
        0xFF, 0xF5, 0xFF, 0xFE, 0, 0, 0, 0xFF, 0, 1, 1, 3,
        0, 1, 0xFF, 0xF6, 0xE4, 0xF0, 0, 0, 0, 127, 0, 1,
        64, 26, 0, 1, 0xFF, 0xF7, 0, 20, 0, 0, 0, 127,
        0, 1, 1, 9, 0, 1, 0xFF, 0xF8, 0xE4, 0xF0, 0, 0,
        0, 1, 0, 0x80, 1, 0, 0, 1, 0xFF, 0xF0, 0xE4, 0xF0,
        0, 0, 0, 0xFF, 0, 1, 64, 26, 0, 1, 1, 2,
        4, 8, 16);

    /* File extensions, prompts and settings */
    TEXT(st_song_extension_text, " @\200\\*.SON");
    TEXT(st_file_key_b1_byte, "b1");
    TEXT(st_file_key_b2_byte, "b2");
    TEXT(st_data_error_text,
        "[1][Data ERROR|Data of this track are lost|Please leave IMMEDIATELY editor!][EXIT]");
    TEXT(st_data_problem_text,
        "[3][PROBLEM recognized in data!|Shall I try to repair that\?][Cancel|OK]");
    TEXT(st_removed_data_text, "[1][Illegal data deleted][OK]");
    TEXT(st_end_added_text, "[1][End Mark created][OK]");
    TEXT(st_bad_arrange_text,
        "[3][Illegal Arrange format found!|Shall I try to repair that\?][Cancel|OK]");
    TEXT(st_file_key_b5_byte, "b5");
    TEXT(st_file_key_b6_byte, "b6");
    TEXT(st_any_file_text, "\\*.*");
    TEXT(st_file_key_b7_byte, "b7");
    TEXT(st_parameter_init_text, "[1][Par-seq Init][OK]");
    TEXT(st_parameter_memory_text, "[1][ERROR!|NO MEMORY 0][Cancel]");
    TEXT(st_unit_e_text, "*UNIT.E ");
    TEXT(st_unit_f_text, "*UNIT.F ");
    TEXT(st_pattern_stop_text, " STOP   ");
    TEXT(st_pattern_default_text, "Pattern:");
    TEXT(st_parameter_length_text, "[1][seqlen][OK]");
    TEXT(st_parameter_abort_text, "[1][ERROR!|NO MEMORY 1][ABORT]");
    TEXT(st_message_key_byte, "b8");
    TEXT(st_message_init_text, "[1][2.1 Param. init][OK]");
    TEXT(st_song_converted_text, "[1][Data has been converted|to new format][ OK ]");
    TEXT(st_converting_text, "  converting:        ");
    TEXT(st_file_key_b9_byte, "b9");
    TEXT(st_arrange_mask_text, "\\*.ARR");
    TEXT(st_sync_mask_text, "\\*.REF");
    TEXT(st_file_key_ba_byte,
        "ba\000\\*.PRT\000[1][ADAPTION ERROR][FINE]\000[3][No Printer Adaption loaded][CANCEL]");
    TEXT(st_pattern_mask_text, "\\*.PAT");
    TEXT(st_file_key_bb_byte, "bb");
    TEXT(st_file_key_bc_byte, "bc");
    TEXT(st_sequence_extension_text, "SEQ");
    TEXT(st_sequence_mask_text, "\\*.SEQ");
    TEXT(st_file_key_bd_byte, "bd");
    TEXT(st_file_key_b3_byte, "b3");
    TEXT(st_file_key_b4_byte, "b4");
    TEXT(st_file_key_be_byte, "be");
    TEXT(st_file_key_bf_byte, "bf");
    TEXT(st_file_key_bg_byte, "bg");
    TEXT(st_file_key_bh_byte, "bh");
    TEXT(st_file_key_bi_byte, "bi");
    TEXT(st_file_key_bj_byte, "bj");
    TEXT(st_autoload_text, "AUTOLOAD.SON");
    TEXT(st_file_key_bk_byte, "bk");
    TEXT(st_load_sequence_text, "Load Sequence");
    TEXT(st_load_midi_text, "Load MIDI File");
    TEXT(st_load_pattern_text, "Load Pattern");
    TEXT(st_load_arrange_text, "Load Arrange");
    TEXT(st_file_key_bl_byte, "bl");
    TEXT(st_file_key_bm_byte, "bm");
    TEXT(st_key_bn_byte, "bn");
    TEXT(st_normal_text, "*Normal ");
    TEXT(st_process_tag_text, "*Process");
    TEXT(st_load_prompt_byte, "bo");
    TEXT(st_error_stop_byte, "bp");
    TEXT(st_error_first_byte, "bq");
    TEXT(st_error_second_byte, "br");
    TEXT(st_make_undo_text, "[1][Create UNDO buffer\?][Cancel|OK]");
    TEXT(st_minimum_text, "MINIMUM");
    TEXT(st_maximum_text, "  MAX");
    TEXT(st_key_bs_byte, "bs");
    TEXT(st_note_label_text, "   NOTE");
    TEXT(st_key_bt_byte, "bt");
    BYTES(st_capture_key_byte, 98, 117, 0, 98, 118);
    TEXT(st_panel_blank_text, "         ");
    BYTES(st_key_bw_byte, 98, 119);
    WORDS(st_list_header_word, 210);
    WORDS(st_list_enabled_word, 1);
    WORDS(st_list_start_long, 0, 0x1E00);
    WORDS(st_list_end_long, 0, 0, 0, 0, 0, 7, 1);
    WORDS(st_settings_format_word,
        25, 0, 0, 1, 0, 9, 1, 1, 1, 0, 2, 4,
        30, 1, 1, 1, 0, 4, 0, 15, 1, 25, 1, 0,
        4, 0, 3, 32, 25, 1, 0, 5, 0, 1, 1, 93,
        1, 0, 5, 0, 1, 2, 81, 1, 0, 5, 0, 1,
        4, 93, 1, 0, 5, 0, 1, 8, 81, 1);
    WORDS(st_settings_x_word,
        23, 84, 139, 181, 234, 0x012A, 0x0162, 0x0197, 0x01E0, 0x0212);
    BYTES(st_row_fields_byte,
        0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1,
        0, 1, 0, 0, 0, 2, 0, 0, 0, 9, 0, 1,
        0, 14, 0, 1, 0, 0, 0, 5, 0xFF, 0x81, 0, 127,
        0, 1, 1, 0xE0, 0, 1, 0, 0, 0, 3, 0, 0,
        0, 1, 0, 1, 0, 81, 0, 1, 0, 0, 0, 0,
        0, 6, 0, 15, 0, 16, 1, 101, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 15, 0, 1, 0, 25, 0, 1,
        0, 0, 0, 1, 0, 0, 0, 127, 0, 1, 1, 107,
        0, 1, 0, 0, 0, 6, 0, 1, 3, 0xE7, 0, 1,
        0, 3);
    WORDS(st_columns_x_word, 12);
    WORDS(st_column_right_word, 77, 94, 127, 144, 209);
    WORDS(st_settings_value_word,
        226, 0x0103, 0x0124, 0x0140, 0x270F, 0, 0, 0, 0x0F17, 0, 0x170F, 0x5F17,
        0x0700);

    /* Track layout, timing and MIDI routing */
    WORDS(st_previous_width_word, 0x0125);
    WORDS(st_row_dialog_words,
        8, 0, 7, 15, 16, 8, 1, 12, 0, 6, 1, 8,
        0, 3, 9, 0, 0, 15, 1, 25, 1, 10, 1, 0,
        127, 1, 9, 1, 3, 20, -17, 16, 1, 27, 1, 5,
        21, 0, 7, 1, 25, 1, -1, 8, 1, 255, 1, 26,
        1);
    WORDS(st_arrange_scale_word, 64);
    WORDS(st_redraw_column_word, -1);
    WORDS(st_old_drag_x_word, 0xED99);
    WORDS(st_playhead_x_word, 0xED99);
    TEXT(st_default_name_text, "  Name  ");
    TEXT(st_row_taken_byte, "y1");
    TEXT(st_rows_full_byte, "y2");
    TEXT(st_titles_key_byte, "y3");
    TEXT(st_header_text, "                                                      ");
    TEXT(st_labels_key_byte, "y4");
    TEXT(st_clear_key_byte, "y5");
    TEXT(st_no_space_byte, "y6");
    TEXT(st_paired_warning_text,
        "[1][Warning: Arrange Level B and D|should not used in|32 Tracks/Pattern mode][EXIT]");
    TEXT(st_missing_pattern_text, "NoPATT");
    TEXT(st_missing_pattern_alert_text, "[1][NoPATT][CANCEL]");
    TEXT(st_arrange_pattern_text, "pattern:");
    TEXT(st_plus_label_byte, "+");
    TEXT(st_last_graphic_entry_byte, "e3");
    TEXT(st_duplicate_text, "[2][Do you really want|to duplicate this entry\?][Cancel|OK]");
    TEXT(st_delete_label_text, " * DELETE! *  ");
    TEXT(st_resize_alert_text,
        "[1][You probably don't want|to set length to zero|Delete entry if desired][Cancel]");
    WORDS(st_end_notes_fields_word, 1, 0, 0, 1, 0, 0, 1, 1, 1, 1, 1);
    WORDS(st_field_table_word, 123);
    WORDS(st_field_offsets_word, 3);
    WORDS(st_field_edit_word, 176, 1);
    WORDS(st_field_formats_word, 13);
    WORDS(st_midi_fields_words,
        1, 124, 4, 0, 18, 1, 0x01E6, 1, 125, 8, -18, 16,
        1, 27, 1, 126, 5, 0xFFA0, 96, 1, 0x01E2, 1, 127, 6,
        0xFF81, 127, 1, 2, 1, 128, 7, -2, 4, 1, 5, 1,
        129, 18, 0, 0x270F, 1, 0x01E3, 2, 130, 16, 0xFC19, 0x270F, 1,
        0x01E0, 2, 131, 9, 0, 127, 1, 0x01E4, 1, 132, 10, 0,
        127, 1, 0x01E4, 1, 133, 20, 32, 0x064F, 1, 15, 2, 94,
        0, 0xE200, 0x7D00, 1, 77, 4, 100, 0, 0, 0x7D00, 1, 76,
        4, 103, 0, 0xE200, 0x7D00, 1, 60, 4, 97, 0, -63, 63,
        1, 2, 1, 81, 0, 0, 99, 1, 3, 1, 8, 0x0324,
        0, 1, 1, 80, 1, 11, 8, 0xFC19, 0x270F, 1, 0x01E0, 2,
        14, 0x0325, -1);
    WORDS(st_init_mode_word,
        2, 1, 20, 1, 17, 0x03F0, 111, 0x7D02, 1, 164, 2, 21,
        32, 0, 9, 1, 14, 1, 24, 28, 1, 99, 1, 0,
        1, 25, 30, 0, 8, 1, 0x0161, 1, 28, 0x0384, 0xE200, 0x7D00,
        1, 64, 4, 32, 0x0384, 0xE200, 0x7D00, 1, 62, 4, 108, 0x0326,
        0, 99, 1, 1, 1, 66, 0x0388, 0xE500, 0x7D00, 1, 60, 4,
        67, 0x03B0, 0xE500, 0x7D00, 1, 60, 4, 41, 0x0327, 0, 1, 1,
        80, 1, 38, 0x0328, 0, 1, 1, 80, 1, 41, 6, 0,
        1, 1, 75, 1, 0, 0, 0, 255, 1, 191, 1, 0,
        0, 0, 255, 1, 190, 1);
    WORDS(st_grid_ticks_word, 192, 128, 96, 64, 48, 32, 24, 16, 12, 8, 1, 1);
    WORDS(st_numerators_word, 4, 6, 8, 12, 16, 24, 32, 48, 2);
    WORDS(st_loop_ticks_word, 192, 128, 96, 64, 48, 32, 24, 16, 0x0180);
    WORDS(st_denominators_word, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96);
    WORDS(st_whole_note_word, 0x0300, 0x0300);
    WORDS(st_default_ticks_long, 15, -16, 14, 0x4EB9, 8, 0x33FC);
    WORDS(st_default_four_long,
        2, 0x7CB8, 0, 8, 6, 0x2E3C, 6, 0x3C16, 6, 0x3CC5, 0, 0x1E00,
        11, 242, 4, 0x6700, 12, -10, 0, 0x4E75, 12, 0x0700, 11, 0,
        10, 0x46DF);
    WORDS(st_default_four_word,
        0, 0, 16, 16, 192, 0, 240, 16, 192, 0, 112, 240,
        160);
    WORDS(st_default_statuses_word,
        16, 1, 6, 10, 11, 1, 6, 16, 1, 14, 3, 6,
        8, 10, 1, 6);
    WORDS(st_default_notes_word,
        0, 97, 0, 0, 0, 0, 0, 58, 0, 0, 48, 81,
        48, 0, 0, 97);
    WORDS(st_default_velocities_word,
        0, 0, 0, 37, 38, 0, 29, 40, 0, 37, 0, 39,
        32, 36, 108, 39);
    WORDS(st_default_ports_word,
        0, 0, 4, 31, 31, 0, 1, 28, 0, 1, 0, 7,
        14, 31, 12, 7);

    /* Keyboard shortcuts and MIDI messages */
    BYTES(st_shortcuts_byte,
        0xE1, 20, 48, 25, 47, 34, 75, 51, 64, 50, 65, 30,
        74, 0xE5, 21, 125, 23, 0x88, 49, 0x95, 32, 123, 24, 0x94,
        0xE0, 38, 24, 31, 25, 0xE8, 46, 0xA1);
    WORDS(st_main_menu_words,
        24, 25, 34, 35, 40, 41, 26, 28, 29, 164, 44, 58,
        56, 128, 37, 38, 136, 123, 148, 43, 57, 31, 32, 42,
        45, 63, 64, 65, 55, 54, 160, 163, 162, 165, -1);
    WORDS(st_editor_menu_words, 158, -1);
    WORDS(st_thru_display_word, 1);
    WORDS(st_coupled_word, 1);
    WORDS(st_snap_bar_word, 1);
    WORDS(st_screen_record_word, 1);
    BYTES(st_midi_panel_selector_byte, 11);
    BYTES(st_panel_value_byte, 7);
    WORDS(st_bar_ticks_long, 0, 0x0300);
    WORDS(st_arrange_edit_long, 0, 0x1E00);
    WORDS(st_header_bar_long, 0, 0x0300);
    WORDS(st_reference_format_long, 109, 0xDD00);
    WORDS(st_sync_reference_tempo_long, 2, 0x5800);
    WORDS(st_matrix_grid_long, 0, 48);
    WORDS(st_arrange_redraw_word, 1);
    WORDS(st_redraw_tracks_word, 240);
    WORDS(st_default_pending_word, 1);
    WORDS(st_data_reduction_word, 1);
    WORDS(st_quantize_menu_word, 88);
    WORDS(st_second_mode_word, 89, 90, 92, 91, 93);
    WORDS(st_record_base_word, 1);
    BYTES(st_unitor_sysex_11_18_byte, 0xF0, 81, 127, 17, 24, 0xF7);
    BYTES(st_unitor_sysex_11_45_byte, 0xF0, 81, 127, 17, 69, 0xF7);
    BYTES(st_unitor_sysex_11_12_byte, 0xF0, 81, 127, 17, 18, 0xF7);
    BYTES(st_unitor_sysex_11_15_byte, 0xF0, 81, 127, 17, 21, 0xF7);
    BYTES(st_unitor_position_sysex_byte, 0xF0, 81, 127, 18, 24, 66);
    BYTES(st_unitor_smpte_hours_byte, 32, 10, 59);
    BYTES(st_unitor_smpte_command_byte, 21, 0xF7);
    BYTES(st_unitor_sysex_13_13_a_byte, 0xF0, 81, 127, 19, 19, 65, 0, 64, 0xF7);
    BYTES(st_unitor_sysex_13_13_m_byte, 0xF0, 81, 127, 19, 19, 77, 0, 0, 64, 0xF7);
    BYTES(st_unitor_sysex_13_11_a_byte, 0xF0, 81, 127, 19);
    BYTES(st_unitor_a_command_byte, 17, 65);
    BYTES(st_unitor_a_parameter_byte, 64, 0xF7);
    BYTES(st_unitor_sysex_13_11_m_byte, 0xF0, 81, 127, 19);
    BYTES(st_unitor_m_command_byte, 17, 77);
    BYTES(st_unitor_m_parameter_byte, 64, 0xF7);
    BYTES(st_unitor_sysex_12_71_21_byte, 0xF0, 81, 127, 18, 113, 33, 0xF7);
    BYTES(st_unitor_sysex_12_71_22_byte, 0xF0, 81, 127, 18, 113, 34, 0xF7);
    BYTES(st_unitor_sysex_12_24_byte, 0xF0, 81, 127, 18, 36, 114, 0xF7);
    BYTES(st_unitor_sysex_11_19_byte, 0xF0, 81, 127, 17, 25, 0xF7);
    BYTES(st_unitor_sysex_11_1a_byte, 0xF0, 81, 127, 17, 26, 0xF7);
    BYTES(st_sync_sysex_50_byte, 0xF0, 0, 32, 16, 1, 0, 80, 0xF7);
    BYTES(st_sync_sysex_51_byte, 0xF0, 0, 32, 16, 1, 0, 81, 0xF7);
    BYTES(st_sync_sysex_52_byte, 0xF0, 0, 32, 16, 1, 0, 82, 0xF7);
    BYTES(st_sync_sysex_53_byte, 0xF0, 0, 32, 16, 1, 0, 83, 0xF7);
    BYTES(st_sync_sysex_56_byte, 0xF0, 0, 32, 16, 1, 0, 86, 0xF7);
    BYTES(st_sync_sysex_57_byte, 0xF0, 0, 32, 16, 1, 0, 87, 0xF7);
    BYTES(st_sync_sysex_4e_33_byte, 0xF0, 0, 32, 16, 1, 0, 78, 51, 0xF7);
    BYTES(st_sync_sysex_4e_32_byte,
        0xF0, 0, 32, 16, 1, 0, 78, 50, 0xF7, 0xF0, 0, 32,
        16, 1, 0, 79, 50, 0xF7);
    BYTES(st_sync_position_sysex_byte, 0xF0, 0, 32, 16, 1);
    BYTES(st_sync_sysex_command_byte, 122);
    BYTES(st_sync_sysex_hours_byte, 1, 2, 3, 4, 0xF7);
    BYTES(st_sysex_number_message_byte, 0xF0, 0, 32, 16, 1, 0, 70);
    TEXT(st_sysex_number_digits_byte, "000000\367");
    BYTES(st_sync_sysex_7e_byte, 0xF0, 0, 32, 16, 1, 126, 0xF7);
    WORDS(st_command_mode_word, 3);
    WORDS(st_shift_update_word, 1);
    WORDS(st_exit_pending_word, 1);
    WORDS(st_exit_delay_word, 30);
    WORDS(st_tempo_update_pending_word, 1);
    WORDS(st_tempo_sync_pending_word, 1, 17);
    WORDS(st_tempo_command_table_word, 0, 3, 33, 33, 33, 0x0121);
    WORDS(st_initial_pattern_word, 61);
    WORDS(st_mode_rows_word, 9, 7, 5, 3, 6);

    /* Display and track names */
    WORDS(st_resolution_scale_word, 0x0258, 0x0271, 0x02EE, 0x02EE);
    WORDS(st_saved_key_mode_word, 2);
    BYTES(st_key_sysex_byte, 0xF0);
    BYTES(st_key_manufacturer_byte, 44);
    BYTES(st_message_device_byte, 127, 127, 126, 117, 112, 0xF7, 0xFF);
    BYTES(st_reply_sysex_byte, 0xF0, 44);
    BYTES(st_reply_device_byte, 127, 0xFF);
    BYTES(st_key_forward_sysex_byte, 0xF0, 44, 125);
    BYTES(st_key_message_modifiers_byte, 0, 0, 0, 0, 0xF7, 0xFF);
    WORDS(st_main_layout_word, -1);
    WORDS(st_hidden_rows_words, 43, -1);
    WORDS(st_main_states_words, 44, 53, 59, 45, 47, 42, 61, 49, 51, 57, 55, -1);
    WORDS(st_editor_states_words, 22, 21, 20, 23, 33, 31, 32, -1);
    WORDS(st_layout_pending_word, 1);
    WORDS(st_notepad_pending_word, 1);
    BYTES(st_track_flag_byte, 32);
    TEXT(st_track_flag_tail_byte, "  ");
    TEXT(st_key_r1_byte, "R1");
    TEXT(st_key_r2_byte, "R2");
    TEXT(st_key_r3_byte, "R3");
    TEXT(st_key_r4_byte, "R4");
    TEXT(st_key_r5_byte, "R5");
    TEXT(st_key_r6_byte, "R6");
    TEXT(st_key_r7_byte, "R7");
    TEXT(st_key_r8_byte, "R8");
    TEXT(st_key_r9_byte, "R9");
    TEXT(st_move_track_byte, "a1");
    TEXT(st_version_text, "  Vers. 3.164");
    TEXT(st_unitor_ok_text, "[1][UNITOR][OK]");
    TEXT(st_steady_eye_ok_text,
        "[1][UNITOR and STEADY EYE][OK]\000a2\000a3\000a4\000a5\000a6\000a7\000a9\000aa\000ab\000ac\000ad");
    TEXT(st_ghost_edit_byte, "ae");
    TEXT(st_new_track_byte, "af");
    TEXT(st_exit_alert_text, "[1][EXIT Event Editor][OK]");
    TEXT(st_empty_track_text, "        ");
    TEXT(st_undo_tag_text, "*UNDO*");
    TEXT(st_loader_error_text, "[1][NO LMS!][BAD]");
    TEXT(st_key_ag_byte, "ag");
    TEXT(st_key_a_upper_g_byte, "aG");
    TEXT(st_default_track_key_byte, "P0");
    TEXT(st_export_name_text, "* ExPort");
    TEXT(st_original_text, "original");
    TEXT(st_key_ah_byte, "ah");
    TEXT(st_key_ai_byte, "ai");
    TEXT(st_key_aj_byte, "aj");
    TEXT(st_new_song_byte, "ak");
    TEXT(st_extract_all_byte, "am");
    TEXT(st_lines_channels_byte, "an");
    TEXT(st_signature_alert_byte, "ao");
    TEXT(st_select_pattern_byte, "ap");
    TEXT(st_resolution_limit_key_byte, "ar");
    BYTES(st_resolution_change_key_byte, 97, 115, 0, 97, 116);
    TEXT(st_key_option_byte, "au");
    TEXT(st_network_text,
        "[2][NETWORK Mode:|Remote of NotatorALPHA\?][Normal|Remote]\000Copy track to ...");
    TEXT(st_memorial_text, "[1][Willy Brandt starb|am 8.10.92][Return]");
    TEXT(st_tape_control_text,
        "[2][Tape Control Mode (TCM)|for FOSTEX|or TASCAM\?][ OFF |MediaChge| ON ]\000av");
    TEXT(st_active_sense_text, "[2][Active Sense-break|with Reset Message\?][Break|NoBreak]~");
    TEXT(st_zoom_label_text, "ZOOM");
    TEXT(st_bar_label_text, "BAR\000  h min sec frame\000  h  min  sec  ms");
    TEXT(st_track_gap_text, "            ");
    TEXT(st_bad_opcode_text, "[3][KEIN GUTER CASE!][BAD]");
    TEXT(st_insert_text_fields_byte,
        "\000\012\000f\000\000\000\003\000\001\000{\000\001\000\001\000\000\000\011\000\001\000\010\000\000\000\003\000\004\000d\000\000\000\001\000\001\000\310\000\001\000\007\000d\000\000\000\001\000\002\000\310\000\001\000\005\000d\000\000\000\001\000\010\000\310\000\001\000\006\000d\000\000\000\001\000\004\000\310\000"
        "\001\000\010\000d\000\000\000\001\000\020\000\310\000\001\000\011\000d\000\000\000\001\000@\000\310\000\001\000\013\000h\000\000\000\017\000\001\000\025\000\001\377\377\000\000\000\001\000\377\000\001\000\032\000\001");

    /* System exclusive manufacturer names */
    WORDS(st_other_filters_word, 1);
    WORDS(st_other_extensions_word, 1);
    TEXT(st_maker_sequential_text,
        " Sequential   IDP          Oct-Plateau  Moog         Passport     Lexicon      Kurz"
        "weil     Fender       Gulbransen   AKG          Voyce Music  Waveframe   ");
    TEXT(st_maker_ada_text,
        " ADA          Garfield     Ensoniq      Oberheim     Apple        Grey Matter  Digi"
        "design   Palm Tree    JL Cooper    Lowrey       Adams-Smith  EMU Systems ");
    TEXT(st_maker_harmony_text,
        " Harmony      ART          Baldwin      Eventide                               Clar"
        "ity                   Siel         Synthaxe                  Hohner      ");
    TEXT(st_maker_twister_text,
        " Twister      Solton       Jellinghaus  Southworth   PPG          JEN          SSL "
        "         Strueven     Neve                      Elka         Dynacord    ");
    TEXT(st_maker_kawai_text,
        " Kawai        Roland       Korg         Yamaha       Casio                     Kami"
        "ya       Akai         Japan Victor Mesosha                               ");

    /* Drum maps and key bindings */
    WORDS(st_drum_map_index_word, 36);
    WORDS(st_map_fields_words,
        25, -1, 0, 9, 12, 165, 1, 10, 0, 13, 1, 17,
        0, 5, 8, 1, 13, 1, 17, 0, 5, 11, 2, 13,
        1, 17, 0, 5, 9, 3, 13, 1, 17, 0, 5, 12,
        4, 13, 1, 17, 0, 5, 13, 5, 13, 1, 17, 0,
        5, 5, 6, 13, 1, 17, 0, 5, 14, 7, 13, 1,
        17, 0, 5, 6, 8, 13, 1, 17, 0, 5, 15, 9,
        13, 1, 17, 0, 5, 7, 10, 13, 1, 17, 0, 5,
        16, 11, 13, 1, 17, 0, 5, 19, 0, 14, 128, 8,
        0, 3, -13, 0x0100, 0, 127, 1, 26, 1, 4, -1, 0,
        4, 1, 21, 1, 1, 0, 2, 1, 5, 0, 3, -1,
        0, 0, 127, 1, 0x0229, 1, 2, 0, 16, 1, 19, 0,
        5, 4, 64, 16, 1, 19, 0, 5, 5, 128, 16, 1,
        19, 0, 5, 6, 192, 16, 1, 19, 0, 5, 7, 0x0100,
        16, 1, 19, 0, 5, 8, 0x0140, 16, 1, 19, 0, 5,
        9, 0x0180, 16, 1, 19, 0, 5, 10, 0x01C0, 16, 1, 19,
        0, 5, 11, 0x0200, 16, 1, 19, 0, 5, 12, 0x0240, 16,
        1, 19, 0, 5, 13, 0x0280, 16, 1, 19, 0, 5, 14,
        0x02C0, 16, 1, 19, 0, 5, 15, 0x0300, 16, 1, 19, 0,
        5, 16, 0x0340, 16, 1, 19, 0, 5, 17, 0x0380, 16, 1,
        19, 0, 5, 18, 0x03C0, 16, 1, 19, 0, 5, 20, 0,
        17, 1, 8, 0, 3, -16, 0, 0, 255, 1, 26, 1,
        10, 0, 0, 0x7D01, 1, 50, 2, 7, 0, 14, 1, 8,
        0, 3, 24, 10, 0, 3, 1);
    WORDS(st_sync_dialog_flags_word,
        126, 0, 19, 4, 0xE200, 0x7D00, 1, 62, 2, 41, 16, 0,
        0x7D01, 1, 50, 2, 22, 12, 0xE200, 0x7D00, 1);
    WORDS(st_sync_dialog_command_word, 62, 2);
    WORDS(st_value_keys_words,
        17, 20, 111, 0x7D02, 1, 164, 2, 14, 24, 0, 0x7D01, 1,
        0x1032, 2, 29, 38, 0, 15, 1, 25, 1, 30, 39, 1,
        99, 1, 1, 1, 44, 28, 0x82FF, 0x7D01, 1, 50, 2, 35,
        32, 15, 0x270F, 1, 3, 0, 38, 35, 0, 1, 1, 98,
        1, 32, 36, 6, 30, 1, 3, 1, -1, 40, 32, 127,
        1, 26, 1, 0x1211, 0x100E, 0x0C0A, 0x0908, 0x0706, 0x0100, 14, 10, 0,
        10, 1, 4, 1, 4, 4, 0, 1, 128, 204, 0, 3,
        16, 0, 1, 1, 204, 0, 16, 7, 0, 255, 1, 3,
        1, 15, 6, 0, 1, 128, 201, 1, 18, 11, 0, 8,
        1, 3, 1, 20, 12, 0, 0x03E7, 1, 0x0107, 0, 25, 14,
        0, 1, 1, 204, 1, 26, 15, 0, 1, 1, 204, 1,
        23, 18, 0, 0x0300, 1, 2, 0, 12, 20, 0, 199, 1,
        0x0106, 2, 24, 24, 0, 1, 1, 204, 0, 21, 24, 0,
        1, 2, 204, 0, 6, 16, 0, 1, 128, 82, 0, 8,
        28, 0, 15, 1, 25, 1, 10, 29, 1, 126, 1, 6,
        1, 9, 30, 1, 127, 1, 12, 1, 5, 12, 0xE200, 0x7D00,
        1, 62, 2, 6, 16, 0xE200, 0x7D00, 1, 62, 2, 8, 28,
        80, 0x7D01, 1, 50, 2, 10, 32, 111, 0x7D02, 1, 164, 2,
        0x6631, 102, 0x3200, 0x6633, 102, 0x3400, 0x6630, 102, 0x3500);

    /* Controller and slot labels */
    TEXT(st_panic_text, "[1][PANIC!|RESTART SYSTEM][ FINE ]");
    TEXT(st_abort_prompt_byte, "f6");
    TEXT(st_beyond_end_text, "[1][adr>ladr 2][BAD]");
    TEXT(st_bad_address_text, "[1][Bad adress!][Cancel]");
    TEXT(st_empty_value_text, "    ");
    TEXT(st_special_event_byte, "f7");
    TEXT(st_mute_event_text, " MUTE ");
    TEXT(st_note_off_text, " off");
    TEXT(st_missing_release_byte, "f8");
    TEXT(st_arrange_columns_text, "         ");
    TEXT(st_no_entry_text, " NO ARRANGE EVENT!   ");
    TEXT(st_extension_bytes_text, "      Extension bytes ");
    TEXT(st_pattern_prefix_text, "pattern:");
    TEXT(st_tempo_event_text, "   Tempo");
    TEXT(st_empty_label_text, "             ");
    TEXT(st_fostex_text, "   Fostex    ");
    TEXT(st_controller_names_text,
        " Mod. Wheel  \000 Breath Ctrl \000 Foot Ctrl   \000 Portamento  \000 Data Slider \000 Volume      "
        "\000 Balance     \000 Pan         \000 Expression  \000 Sustain ON  \000 Sustain off \000 Portament.O"
        "N\000 Portamen.off\000 Sostenuto ON\000 SostenutoOff\000 SoftPedal ON\000 SoftPedalOff\000 Hold 2    "
        "  \000 TremoloDepth\000 Chorus Depth\000 CelesteDepth\000  Phase Depth\000 Increment   \000 Decrement"
        "   \000 Local off   \000 Local ON    \000 All Not. off\000 Omni off    \000 Omni ON     \000 Mono ON "
        "    \000 Poly ON     ");
    TEXT(st_ruler_one_text, "1                    ");

    /* Slot and overview dialogs */
    TEXT(st_steady_eye_text,
        "[3][STEADY EYE needed to|read VITC-Video Signal][EXIT]\000fc\000fd\000fe");
    BYTES(st_zoom_byte, 1, 2, 3, 4, 6, 8, 12, 16, 24, 48, 96);
    WORDS(st_first_pitch_word, 36);
    WORDS(st_zoom_index_word, 5);
    WORDS(st_matrix_scale_word, 8);
    WORDS(st_matrix_start_long, 0, 0x1E00);
    WORDS(st_matrix_end_long, 0, 0x1E00);
    WORDS(st_hit_status_word, 144);
    WORDS(st_hit_velocity_word, 80);
    WORDS(st_matrix_snap_word, 1);
    BYTES(st_overview_fields_byte,
        0, 3, 0, 0, 0, 0, 0, 1, 0, 1, 16, 2,
        0, 1);
    BYTES(st_initial_grid_byte,
        10, 3, 4, 5, 6, 10, 10, 10, 0, 0, 2, 2,
        2, 2, 2, 2, 7, 7, 7, 5, 4, 5, 5, 5,
        1, 3, 1, 3, 4, 1, 1, 1, 0, 0, 0, 40,
        40, 40, 0, 0, 10, 10, 10, 10, 10, 10, 10, 10,
        3, 1, 65, 71, 32, 49, 32, 32, 32, 32, 0, 1);
    BYTES(st_groove_fields_byte, 0, 3);
    WORDS(st_slot_rows_words,
        -1, 0, 7, 1, 25, 1, 14, 49, 0, 1, 1, 96,
        1, 17, 0, 10, 1, 8, 0, 3, 7, 0, 11, 1,
        17, 0, 4, 9, 0, 12, 1, 17, 0, 4, 11, 0,
        13, 1, 17, 0, 4, 8, 0, 14, 1, 17, 0, 4,
        10, 0, 15, 1, 17, 0, 4, 12, 0, 16, 1, 17,
        0, 4, 4, 48, 1, 100, 1, 3, 1, -2, 50, 32,
        127, 1, 26, 1, -3, 0, -18, 26, 1, 0x01E7, 1, -4,
        8, 0, 4, 1, 4, 1, -5, 16, 0, 10, 1, 3,
        1, -6, 40, -18, 26, 1, 0x01E7, 1, -7, 24, 1, 100,
        1, 3, 1, -8, 32, 0, 100, 1, 3, 1, 0x9000, 0x0300,
        0, 0, 0, 0, 0, 0, 0x9000, 0x0400);
    WORDS(st_max_offset_word, 20);
    WORDS(st_min_offset_word, -20);
    BYTES(st_slot_fields_words,
        0, 3, 0, 0, 0xE2, 0, 125, 0, 0, 1, 0, 66,
        0, 2, 0, 4, 0, 34, 0, 0, 0, 1, 0, 2,
        0, 0xC9, 0, 1, 0, 8, 0, 34, 0, 0, 0, 1,
        0, 4, 0, 0xC9, 0, 1, 0, 6, 0, 34, 0, 0,
        0, 1, 0, 8, 0, 0xC9, 0, 1, 0, 5, 0, 34,
        0, 0, 0, 1, 0, 16, 0, 0xC9, 0, 1, 0, 9,
        0, 34, 0, 0, 0, 1, 0, 32, 0, 0xC9, 0, 1,
        0, 7, 0, 34, 0, 0, 0, 1, 0, 64, 0, 0xC9,
        0, 1, 0, 10, 0, 34, 0, 0, 0, 1, 0, 0x80,
        0, 0xC9, 0, 1, 0, 11, 0, 1, 0, 0, 0, 1,
        0, 1, 0, 0xCC, 0, 1, 0, 5, 0, 0, 0, 3,
        0, 10, 0, 11, 0, 0, 0, 5, 0, 7, 0, 4,
        0, 3, 0, 10, 0, 11, 0, 0, 0, 5, 0, 9,
        0, 8, 0, 3, 0, 10, 0, 11, 0, 0, 0, 5,
        0, 12, 0, 0, 0, 0, 0, 1, 0, 2, 0, 0xC9,
        0, 0, 0, 16, 0, 0, 0, 0, 0, 1, 0, 4,
        0, 0xC9, 0, 0, 0, 14, 0, 0, 0, 0, 0, 1,
        0, 8, 0, 0xC9, 0, 0, 0, 13, 0, 0, 0, 0,
        0, 1, 0, 16, 0, 0xC9, 0, 0, 0, 17, 0, 0,
        0, 0, 0, 1, 0, 32, 0, 0xC9, 0, 0, 0, 15,
        0, 0, 0, 0, 0, 1, 0, 64, 0, 0xC9, 0, 0,
        0, 18, 0, 0, 0, 0, 0, 1, 0, 0x80, 0, 0xC9,
        0, 0, 0, 20, 0, 3, 0, 0, 0, 10, 0, 4,
        0, 2, 0, 1, 0, 21, 0, 2, 0, 0, 0, 10,
        0, 4, 0, 2, 0, 1, 0, 19, 0, 0, 0, 0,
        0, 1, 0, 1, 16, 0xCB, 0, 0, 0, 97, 0, 98,
        0, 99, 0, 100);
    TEXT(st_overview_multi_byte,
        "\010\0001624\00016C+24\0001632\000All \000Johannes\0001216\0001224");
    TEXT(st_deep_search_text, "[3][QUA too deep!][CANCEL]");
    TEXT(st_repair_segment_text, "[1][Segment corrected][OK]");
    TEXT(st_deep_path_text, "[1][QUA too deep (2)][CANCEL]");
    TEXT(st_bad_path_text, "[1][error in pfad_qua][BAD]");
    TEXT(st_irregular_text, "[1][Irregular Qua-Slots][CANCEL]");
    TEXT(st_chord_prompt_byte, "k1");
    TEXT(st_line_prompt_byte, "k2");
    TEXT(st_line_tag_text, "*Ex Line");
    TEXT(st_created_text, "*created\000k3");
    TEXT(st_outside_reference_text, "[3][Position outside SYNC REFERENCE][CANCEL]");

    /* Raster masks and MIDI file constants */
    TEXT(st_middle_c_byte, "C3");
    BYTES(st_release_hint_byte, 107, 52);
    WORDS(st_text_styles_word, 3, 2, 1, -3, -2, -1);
    /* Indexed by bar width 0-16 pixels (vertical_bar.c): the left-aligned pixel mask, then the edge pixels. */
    WORDS(st_bar_masks_word,
        0x8000, 0x8000, 0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00, 0xFF00, 0xFF80, -64, -32,
        -16, -8, -4, -2, -1);
    WORDS(st_bar_edges_word,
        0, 0, 0, 0, 0x9000, 0x8800, 0x8400, 0x8200, 0x8100, 0x8080, 0x8040, 0x8020,
        0x8010, 0x8008, 0x8004, 0x8002, 0x8001);
    BYTES(st_midi_data_byte_counts_byte, 2, 2, 2, 2, 1, 1, 2, 2);   /* data bytes for status 8x-Fx */
    BYTES(st_midi_event_byte_counts_byte, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7);
    TEXT(st_filename_error_text, "[3][FILENAME ERROR!][CANCEL]");
    TEXT(st_file_key_o1_byte, "o1");
    TEXT(st_file_key_o2_byte, "o2");
    TEXT(st_file_key_b3_open_read_file_byte, "b3");
    TEXT(st_midi_mask_text, "\\*.MID");
    TEXT(st_midi_track_text, "MTrk");
    TEXT(st_midi_file_text, "*MIDIFIL");
    TEXT(st_midi_header_text, "MThd");
    TEXT(st_key_o3_byte, "o3");
    TEXT(st_file_key_o4_byte, "o4");
    BYTES(st_file_key_o5_byte, 111, 53);
    WORDS(st_buffer_depth_word, 0, 0x0200);

    /* Bit interpreter operands and programs (main_memory.c publishes 0x348A0 as the interpreter table) */
    BYTES(0x346CC,
        4, 6, 6, 0, 0, 9, 0, 1, 6, 1, 2, 9,
        1, 3, 6, 2, 4, 9, 2, 5, 6, 3, 6, 9,
        3, 7, 6, 4, 8, 9, 4, 9, 6, 5, 10, 9,
        5, 11, 6, 6, 12, 9, 6, 13, 6, 7, 14, 9,
        7, 15, 6, 8, 16, 9, 9, 17, 6, 10, 18, 6,
        11, 19, 9, 11, 20, 6, 12, 21, 6, 13, 22, 6,
        14, 23, 9, 15, 24, 13, 16, 12, 25, 6, 13, 19,
        14, 26, 1, 17, 17, 16, 27, 17, 20, 18, 28, 17,
        22, 21, 29, 17, 24, 23, 30, 17, 16, 13, 31, 17,
        19, 15, 32, 17, 8, 4, 33, 17, 11, 7, 34, 17,
        16, 9, 35, 17, 19, 10, 36, 17, 14, 0, 37, 17,
        13, 3, 38, 17, 16, 5, 39, 17, 19, 6, 40, 17,
        10, 6, 41, 17, 5, 0, 42, 17, 15, 1, 43, 21,
        21, 1, 7, 17, 13, 2, 44, 17, 12, 3, 45, 21,
        21, 3, 2, 17, 9, 4, 46, 21, 21, 5, 4, 17,
        11, 6, 47, 21, 21, 7, 5, 21, 21, 9, 6, 21,
        21, 11, 1, 21, 21, 13, 0, 21, 21, 15, 3, 17,
        28, 27, 48, 17, 30, 29, 49, 13, 33, 25, 50, 7,
        17, 34, 32, 51, 21, 47, 32, 2, 17, 42, 38, 52,
        17, 46, 38, 53, 21, 26, 1, 3, 21, 31, 1, 3,
        21, 35, 1, 3, 21, 39, 1, 3, 21, 26, 3, 0,
        21, 38, 16, 0, 21, 36, 3, 0, 21, 40, 3, 0,
        21, 26, 5, 7, 21, 39, 13, 7, 21, 39, 9, 7,
        21, 36, 5, 7, 21, 26, 7, 2, 21, 31, 7, 2,
        21, 35, 7, 2, 21, 36, 7, 2, 13, 25, 8, 54,
        4, 17, 38, 8, 55, 21, 26, 9, 4, 21, 35, 13,
        4, 21, 36, 9, 4, 21, 40, 9, 4, 21, 36, 15,
        5, 17, 37, 10, 56, 21, 26, 11, 5, 21, 31, 11,
        5, 21, 35, 11, 5, 21, 39, 11, 5, 21, 26, 13,
        6, 21, 36, 13, 6, 21, 40, 13, 6, 21, 31, 15,
        1, 21, 35, 15, 1, 21, 39, 15, 1, 21, 43, 16,
        1, 21, 44, 19, 6, 68, 49, 48, 8, 0, 1, 2,
        3, 4, 5, 6, 7, 21, 56, 50, 5, 17, 52, 51,
        57, 21, 53, 51, 7, 21, 55, 51, 4, 21, 50, 37,
        1, 21, 51, 45, 6, 13, 54, 4, 58, 7, 21, 51,
        2, 0, 21, 58, 56, 5, 21, 57, 9, 3, 13, 58,
        37, 59, 1, 13, 58, 0, 60, 3, 21, 59, 41, 2,
        13, 60, 14, 61, 1, 21, 61, 41, 2, 13, 61, 10,
        62, 5, 13, 62, 6, 63, 2, 21, 63, 2, 0, 64);
    BYTES(0x348A0,
        74, 15, 1, 0x8B, 1, 1, 74, 64, 0, 112, 3, 3,
        19, 3, 8, 31, 3, 0x8B, 3, 3, 39, 3, 2, 2,
        0x8B, 2, 3, 39, 3, 0x80, 3, 0x8B, 3, 3, 0x8B, 0,
        0, 16, 3, 0, 0, 0, 0x8B, 0, 0, 48, 2, 0x8B,
        0, 0, 11, 0, 0, 7, 0, 56, 1, 1, 1, 0x8B,
        1, 1, 0x8B, 1, 3, 39, 3, 2, 2, 0x8B, 2, 3,
        39, 3, 0x80, 3, 0x8B, 3, 3, 0x8B, 0, 0, 16, 3,
        0, 0, 0, 0x8B, 0, 0, 48, 2, 0x8B, 0, 0, 11,
        0, 0, 7, 0, 0x8B, 0, 2, 112, 2, 3, 0xBD, 3,
        2, 2, 0x8B, 2, 3, 0xBD, 3, 6, 2, 0x8B, 2, 3,
        19, 3, 8, 31, 3, 0x8B, 3, 3, 39, 3, 2, 2,
        0x8B, 2, 3, 39, 3, 0x80, 3, 0x8B, 3, 3, 0x8B, 0,
        0, 16, 3, 0, 0, 0, 0x8B, 0, 0, 48, 2, 0x8B,
        0, 0, 11, 0, 0, 7, 0, 56, 1, 1, 1, 0x8B,
        1, 1, 0x8B, 1, 3, 39, 3, 2, 2, 0x8B, 2, 3,
        39, 3, 0x80, 3, 0x8B, 3, 3, 0x8B, 0, 0, 16, 3,
        0, 0, 0, 0x8B, 0, 0, 48, 2, 0x8B, 0, 0, 11,
        0, 0, 7, 0, 0x8B, 0, 0, 16, 2, 0, 0, 3,
        0x8B, 3, 2, 112, 1, 3, 0xBD, 3, 10, 2, 0x8B, 2,
        3, 0xBD, 3, 6, 2, 0x8B, 2, 3, 19, 3, 8, 31,
        3, 0x8B, 3, 3, 39, 3, 2, 2, 0x8B, 2, 3, 39,
        3, 0x80, 3, 0x8B, 3, 3, 0x8B, 0, 0, 16, 3, 0,
        0, 0, 0x8B, 0, 0, 48, 2, 0x8B, 0, 0, 11, 0,
        0, 7, 0, 56, 1, 1, 1, 0x8B, 1, 1, 0x8B, 1,
        3, 39, 3, 2, 2, 0x8B, 2, 3, 39, 3, 0x80, 3,
        0x8B, 3, 3, 0x8B, 0, 0, 16, 3, 0, 0, 0, 0x8B,
        0, 0, 48, 2, 0x8B, 0, 0, 11, 0, 0, 7, 0,
        0x8B, 0, 0, 16, 2, 0, 0, 2, 0x8B, 2, 2, 112,
        0, 3, 0xBD, 3, 18, 2, 0x8B, 2, 3, 0xBD, 3, 6,
        2, 0x8B, 2, 3, 19, 3, 8, 31, 3, 0x8B, 3, 3,
        39, 3, 2, 2, 0x8B, 2, 3, 39, 3, 0x80, 3, 0x8B,
        3, 3, 0x8B, 0, 0, 16, 3, 0, 0, 0, 0x8B, 0,
        0, 48, 2, 0x8B, 0, 0, 11, 0, 0, 7, 0, 56,
        1, 1, 1, 0x8B, 1, 1, 0x8B, 1, 3, 39, 3, 2,
        2, 0x8B, 2, 3, 39, 3, 0x80, 3, 0x8B, 3, 3, 0x8B,
        0, 0, 16, 3, 0, 0, 0, 0x8B, 0, 0, 48, 2,
        0x8B, 0, 0, 11, 0, 0, 7, 0, 0x8B, 0, 0, 16,
        2, 0, 0, 3, 0x8B, 3, 2, 64);

    /* Parameter text rules (main_window.c stores this address in st_text_rules_ptr) */
    WORDS(0x34A64,
        47, 45, 41, 0, 48, 46, 44, 43, 42, 49, 49, 0,
        36, 34, 32, 48, 21, 21, 37, 36, 35, 34, 33, 32,
        31, 0, 38, 45, 25, 25, 42, 0, 54, 43, 24, 24,
        38, 36, 0, 48, 25, 25, 36, 32, 0, 48, 21, 21,
        38, 0, 31, 45, 25, 25, 34, 32, 0, 48, 24, 24,
        48, 0, 51, 44, 21, 21, 0, 34, 32, 48, 24, 24,
        36, 0, 31, 45, 21, 21, 34, 0, 31, 45, 24, 24,
        49, 24, 24, 36, 31, 0, 48, 27, 27, 34, 0, 35,
        45, 24, 24, 49, 21, 21, 0, 57, 47, 45, 27, 27,
        38, 0, 44, 21, 21, 33, 0, 44, 27, 27, 37, 35,
        34, 33, 32, 31, 0, 36, 45, 21, 21, 0, 55, 46,
        41, 25, 25, 34, 0, 44, 22, 22, 31, 0, 44, 25,
        25, 32, 31, 0, 48, 27, 27, 36, 34, 0, 48, 21,
        21, 38, 32, 0, 48, 25, 25, 49, 27, 27, 34, 0,
        33, 45, 24, 24, 49, 25, 25, 33, 32, 0, 48, 23,
        23, 37, 32, 0, 48, 28, 28, 0, 38, 36, 34, 32,
        48, 25, 25, 36, 0, 44, 24, 24, 0, 31, 45, 27,
        27, 36, 0, 33, 45, 21, 21, 34, 31, 0, 48, 27,
        27, 34, 33, 0, 48, 23, 23, 37, 0, 31, 45, 28,
        28, 0, 38, 36, 34, 32, 31, 48, 27, 27, 46, 0,
        53, 42, 23, 23, 35, 0, 44, 23, 23, 31, 0, 33,
        45, 23, 23, 37, 0, 33, 45, 28, 28, 32, 0, 33,
        45, 22, 22, 36, 33, 0, 48, 23, 23, 35, 33, 31,
        0, 37, 45, 28, 28, 0, 32, 48, 22, 22, 49, 23,
        23, 0, 38, 36, 34, 33, 32, 31, 48, 23, 23, 35,
        34, 0, 48, 26, 26, 32, 0, 35, 45, 22, 22, 0,
        58, 48, 46, 28, 28, 33, 0, 31, 45, 23, 23, 35,
        0, 31, 45, 26, 26, 32, 0, 44, 28, 28, 37, 0,
        35, 45, 28, 28, 32, 0, 31, 45, 22, 22, 35, 0,
        33, 45, 26, 26, 38, 34, 0, 48, 25, 25, 38, 31,
        0, 48, 27, 27, 37, 35, 33, 32, 31, 0, 34, 45,
        24, 24, 49, 28, 28, 0, 38, 37, 36, 35, 34, 33,
        32, 31, 48, 28, 28, 0, 56, 44, 43, 26, 26, 37,
        0, 44, 26, 26, 32, 0, 37, 45, 22, 22, 35, 32,
        0, 48, 26, 26, 49, 26, 26, 0, 38, 36, 35, 34,
        33, 32, 31, 48, 26, 26, 33, 31, 0, 35, 45, 26,
        26, 0, 52, 43, 42, 22, 22, 49, 22, 22, 37, 35,
        33, 31, 0, 32, 45, 22, 22, 22);

    /* Desktop, driver identifiers and window settings */
    TEXT(st_buffer_memory_text, "[3][Not enough Memory for this function!][CANCEL]");
    TEXT(st_buffer_overflow_text, "[3][ERROR!STACK OVERFLOW][OK]");
    TEXT(st_memory_panic_text, "[3][FATAL ERROR!|Memory Panic!(3)][Abort]");
    TEXT(st_language_file_text, "language.t");
    TEXT(st_notator_ftn_text, "NOTATOR.FTN");
    TEXT(st_par_tab_text, "par.tab");
    WORDS(st_lynex_id_word, -1);
    WORDS(st_font_height_word, 16);
    WORDS(st_text_columns_word, 40);
    WORDS(st_screen_width_word, 0x0280);     /* 640 */
    WORDS(st_screen_height_word, 0x0190);    /* 400 */
    WORDS(st_baseline_word, 13, 79);
    WORDS(st_start_display_word, 6);
    WORDS(st_window_kind_word, 0x01EF);
    WORDS(st_clipping_word, 1);
    WORDS(st_palette_one_word, 0x03E8, 0x03E8, 0x03E8);
    WORDS(st_running_word, 1);
    WORDS(st_field_drag_word, 1, 1, 0x2710, 0x03E8, 100, 10, 1);
    /* Stored with every byte plus 1; restore_main_page (editor_commands.c) subtracts 1 once while
       st_exit_pending_word is set, giving the space-padded window title "C R E A T O R   3.16   (c) 1992 Lengeling". */
    TEXT(st_window_title_text,
        "!!!!!!!!!!!!!!!!!!!!!!!D!S!F!B!U!P!S!!4/27!!!)d*!2::2!Mfohfmjoh!!!!!!");
    TEXT(st_window_redraw_word,
        "\000\000CR3.RSC\000sup16.rsc\000                      C R E A T O R   3.16   (c) 1992 Lengeling"
        "      ");
    TEXT(st_missing_resource_text, "[3][ RSC-FILE 1 not found ][ Abort ]");
    TEXT(st_resolution_key_byte, "u1");
    TEXT(st_vdi_prompt_text, "[2][Use Standard VDI\?][Special|VDI]");
    TEXT(st_resource_error_text, "[3][RSC-File 2 not found!][ABORT]");
    TEXT(st_quit_busy_key_byte, "u2");
    TEXT(st_quit_key_byte, "u3");
    TEXT(st_lynex_text, "LYNEX   ");
    TEXT(st_lynex_port_text, "[1][MIDI PORT D is|internally connected!][ OK ]");

    /* parse_language_text splits this mutable catalog at each '~'. It is the built-in language text at
       0x35018 (main_start.h built_in_language); 0x38102 is the first slot of pointer_slots.h after it. */
    static const char *const messages[] = {
#include "messages.inc"
    };
    size_t cursor = 0x35018;
    for (size_t i = 0; i < sizeof messages / sizeof messages[0]; ++i) {
        size_t length = strlen(messages[i]);
        if (length >= 0x38102 - cursor)
            abort();  /* would overwrite the next pointer table */
        memcpy(atari_mem + cursor, messages[i], length);
        cursor += length;
    }

    /* Unmapped ST addresses are used by the standalone layout tests.
       Windows startup maps these same slots via atari_mem_fix_pointers. */
    for (size_t i = 0; i < sizeof pointer_fixups / sizeof pointer_fixups[0]; ++i)
        be_write32(atari_mem + pointer_fixups[i].slot, ATARI_BASE + pointer_fixups[i].target);
}
