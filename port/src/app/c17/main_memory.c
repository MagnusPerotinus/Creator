/* Bind the loader's shared blocks before allocating the song. Each
   destination holds an ST address, including on 64-bit Windows. */
#include "main_start.h"

/* slot_objects and slot_data are offsets in the svc_25 slot table; the hooks and services are offsets
   in LOADER_VARS (svc_0E); link_* and task_end, shared_parameters are offsets in the soft link block
   (svc_2D). Song memory is at most max_song bytes, reserved_bytes are left to GEMDOS, and below min_song
   Creator refuses to start. The language file is read into the start of song memory. */
enum {
    slot_objects = 0x110, slot_data = 0x440, slot_bytes = 4,
    first_hook = 0x138, second_hook = 0x14c, first_service = 0x158, second_service = 0x15c,
    interpreter_words = 0x39136, interpreter_table = 0x348a0, interpreter_count = 10,
    link_offset = 0x44, link_state = 0x70, task_end = 0x90, shared_parameters = 0x9c,
    task_padding = 10, max_song = 2700000, reserved_bytes = 5000, min_song = 52000,
    language_limit = 30000, language_minimum = 2001, initial_relocation = 0x100
};

struct binding {
    enum st_cell destination;
    unsigned offset;
};

/* Service 0E includes additional fields beyond the 336-byte base record. */
static const struct binding variables[] = {
    {st_limit_ptr, 0x4}, {st_memory_end_ptr, 0x8},
    {st_song_position_ptr, 0x10}, {st_note_table_ptr, 0x14},
    {st_tick_ptr, 0x1c}, {st_cursor_ptr, 0x20},
    {st_left_locator_ptr, 0x24}, {st_right_locator_ptr, 0x28},
    {st_dongle_routine_ptr, 0x2c}, {st_loader_30_ptr, 0x30},
    {st_desk_target_ptr, 0x34}, {st_desk_source_ptr, 0x38},
    {st_keyboard_tree_ptr, 0x44}, {st_logo_ptr, 0x48},
    {st_loader_4c_ptr, 0x4c}, {st_sort_end_ptr, 0x50},
    {st_sync_position_ptr, 0x54}, {st_sync_step_ptr, 0x58},
    {st_tempo_point_ptr, 0x5c}, {st_reference_tick_ptr, 0x70},
    {st_reference_time_ptr, 0x74}, {st_midi_filter_table_ptr, 0x7c},
    {st_midi_out_routine_ptr, 0x80}, {st_events_end_ptr, 0x8c},
    {st_editor_origin_ptr, 0x90}, {st_saved_position_ptr, 0x9c},
    {st_loader_d4_ptr, 0xd4}, {st_display_start_ptr, 0xdc},
    {st_reference_format_ptr, 0xe0}, {st_transport_origin_ptr, 0xe8},
    {st_pre_roll_ptr, 0xec}, {st_loader_f8_ptr, 0xf8},
    {st_published_origin_ptr, 0x100}, {st_song_request_ptr, 0x104},
    {st_loader_13c_ptr, 0x13c}, {st_loader_144_ptr, 0x144},
    {st_loader_148_ptr, 0x148}, {st_loader_14c_ptr, 0x14c},
    {st_loader_154_ptr, 0x154}, {st_sync_event_ptr, 0x160},
    {st_loader_164_ptr, 0x164},
};

static const struct binding status_fields[] = {
    {st_tempo_ptr, 0x2}, {st_active_track_ptr, 0x4},
    {st_active_pattern_ptr, 0x6}, {st_solo_ptr, 0x8},
    {st_selected_object_ptr, 0xa}, {st_sync_mode_ptr, 0xc},
    {st_status_ptr, 0xe}, {st_note_ptr, 0x10},
    {st_velocity_ptr, 0x12}, {st_flags_ptr, 0x1a},
    {st_port_ptr, 0x1c}, {st_click_ticks_ptr, 0x1e},
    {st_preview_object_ptr, 0x20}, {st_preview_length_ptr, 0x22},
    {st_stop_slot_ptr, 0x24}, {st_column_off_ptr, 0x26},
    {st_svc11_2e_ptr, 0x2e}, {st_published_track_ptr, 0x30},
    {st_record_output_ptr, 0x32}, {st_strength_ptr, 0x34},
    {st_svc11_36_ptr, 0x36}, {st_transport_mode_ptr, 0x38},
    {st_svc11_3a_ptr, 0x3a}, {st_frame_scale_ptr, 0x3c},
    {st_svc11_46_ptr, 0x46}, {st_svc11_48_ptr, 0x48},
    {st_tempo_fraction_ptr, 0x58}, {st_song_settings_ptr, 0x5a},
};

static const struct binding control_fields[] = {
    {st_run_ptr, 0x4}, {st_svc12_06_ptr, 0x6},
    {st_relocate_ptr, 0xa}, {st_end_notes_ptr, 0xc},
    {st_recording_ptr, 0xe}, {st_punched_in_ptr, 0x10},
    {st_move_depth_ptr, 0x12}, {st_request_ptr, 0x14},
    {st_preview_request_ptr, 0x16}, {st_tempo_override_ptr, 0x18},
    {st_cycle_flags_ptr, 0x1c}, {st_key_check_ptr, 0x1e},
    {st_option_ptr, 0x20}, {st_chord_preview_ptr, 0x22},
    {st_step_mode_ptr, 0x24}, {st_preview_track_ptr, 0x26},
    {st_loop_update_ptr, 0x28}, {st_page_request_ptr, 0x2a},
    {st_svc12_2c_ptr, 0x2c}, {st_transpose_ptr, 0x2e},
    {st_record_channel_ptr, 0x30}, {st_play_option_ptr, 0x32},
    {st_stop_request_ptr, 0x34}, {st_transport_options_ptr, 0x36},
    {st_record_select_ptr, 0x38}, {st_svc12_42_ptr, 0x42},
    {st_paired_tracks_ptr, 0x44}, {st_click_on_ptr, 0x46},
    {st_click_port_ptr, 0x4a}, {st_buffer_request_ptr, 0x54},
    {st_remote_key_ptr, 0x56}, {st_svc12_58_ptr, 0x58},
    {st_svc12_5a_ptr, 0x5a}, {st_remote_mode_ptr, 0x5c},
    {st_remote_button_ptr, 0x5e}, {st_remote_note_ptr, 0x60},
    {st_channel_request_ptr, 0x62}, {st_svc12_64_ptr, 0x64},
    {st_svc12_66_ptr, 0x66}, {st_requested_pattern_ptr, 0x68},
    {st_svc12_6a_ptr, 0x6a}, {st_sync_flags_ptr, 0x6c},
    {st_svc12_6e_ptr, 0x6e}, {st_scrub_70_ptr, 0x70},
    {st_scrub_72_ptr, 0x72}, {st_double_rate_ptr, 0x74},
    {st_svc12_76_ptr, 0x76}, {st_svc12_7a_ptr, 0x7a},
    {st_svc12_7c_ptr, 0x7c}, {st_header_request_ptr, 0x7e},
    {st_frame_format_ptr, 0x82}, {st_accessory_ptr, 0x8e},
    {st_option_9c_ptr, 0x9c}, {st_option_9e_ptr, 0x9e},
    {st_sort_descending_ptr, 0xaa}, {st_svc12_ae_ptr, 0xae},
    {st_svc12_b2_ptr, 0xb2}, {st_inserting_ptr, 0xb4},
    {st_quit_busy_ptr, 0xb8}, {st_upper_ptr, 0xc8},
    {st_svc12_d0_ptr, 0xd0}, {st_sync_source_ptr, 0xd2},
    {st_sync_quality_ptr, 0xd4}, {st_svc12_d6_ptr, 0xd6},
    {st_svc12_d8_ptr, 0xd8}, {st_svc12_da_ptr, 0xda},
};

static void bind_fields(enum st_cell slot, long address, const struct binding *fields, size_t count)
{
    st_put_long(slot, address);
    for (size_t index = 0; index < count; ++index)
        st_put_long(fields[index].destination, (long)((uint32_t)address + fields[index].offset));
}

/* Points the ten slots of the byte code interpreter (byte_code.c) at their words in program data. */
static void bind_interpreter(void)
{
    unsigned char *slots = atari_mem + st_interpreter_slots_long;
    for (int index = 0; index < interpreter_count; ++index) {
        int offset = index * slot_bytes;
        st_write_pointer(slots + offset, atari_mem + interpreter_words + offset);
    }
    st_write_pointer(atari_mem + st_interpreter_ptr, slots);
    st_write_pointer(atari_mem + st_interpreter_data_long, atari_mem + interpreter_table);
}

static void bind_services(void)
{
    /* Service 33 publishes encoded callback addresses. Slot four is unused. */
    static const struct binding routines[] = {
        {st_decode_callback, 0}, {st_find_sync_callback, 4}, {st_encode_callback, 8},
        {st_direct_3_callback, 12}, {st_direct_5_callback, 20}, {st_direct_6_callback, 24},
        {st_match_predicate, 28}
    };
    for (size_t index = 0; index < sizeof routines / sizeof routines[0]; ++index) {
        unsigned char *table = st_pointer(svc_33());
        be_write32(atari_mem + routines[index].destination, be_read32(table + routines[index].offset));
    }
}

/* Asks the loader for its shared blocks and stores the address of every field the program uses. */
static void bind_loader(void)
{
    st_put_long(st_default_data_ptr, svc_1F());
    long table = svc_25();
    st_put_long(st_slot_table_ptr, table);
    st_put_long(st_slot_object_ptr, table + slot_objects);
    st_put_long(st_slot_data_ptr, table + slot_data);
    st_put_long(st_svc32_ptr, svc_32());
    st_put_long(st_svc31_ptr, svc_31());

    bind_fields(st_loader_ptr, svc_0E(), variables, sizeof variables / sizeof variables[0]);
    unsigned char *loader = st_cell_pointer(st_loader_ptr);
    st_write_pointer(loader + first_hook, (const void *)(uintptr_t)dummy_callback_rts_1);
    st_write_pointer(loader + second_hook, (const void *)(uintptr_t)dummy_callback_rts_2);
    be_write32(atari_mem + st_loader_158_callback, be_read32(loader + first_service));
    be_write32(atari_mem + st_loader_15c_callback, be_read32(loader + second_service));

    bind_fields(st_loader_status_ptr, svc_11(), status_fields, sizeof status_fields / sizeof status_fields[0]);
    bind_fields(st_external_sync_ptr, svc_12(), control_fields, sizeof control_fields / sizeof control_fields[0]);
    bind_interpreter();
    bind_services();

    long link = svc_2D();
    st_put_long(st_softlink_ptr, link);
    st_put_long(st_link_offset_ptr, link + link_offset);
    st_put_long(st_link_state_ptr, link + link_state);
    st_put_long(st_svc34_ptr, svc_34());
    svc_0F();
}

/* Starts the score (Notator) task and allocates the memory up to the end it reports, so that the
   song allocation that follows cannot overlap it. */
static void reserve_score_task(void)
{
    st_put_long(st_par_tab_long, 0);
    st_put_long(st_memory_init_long, 0);
    st_put_long(st_song_block_ptr, 0);
    st_put_word(st_score_active_word, 0);
    share_event_variables();
    load_par_tab();
    start_par_tab();

    uint32_t base = be_read32(st_cell_pointer(st_desk_source_ptr));
    be_write32(atari_mem + st_aligned_loader_long, (base + 1u) & ~1u);
    st_write_pointer(atari_mem + st_song_block_ptr, Malloc(slot_bytes));
    run_notator_ftn();
    long end = (long)be_read32(st_cell_pointer(st_softlink_ptr) + task_end);
    st_put_long(st_score_end_long, end);
    if (st_long(st_song_block_ptr) > 0) {
        long start = (long)st_address(Malloc(task_padding));
        if (start < end)
            Malloc(end + task_padding - start);
    }
}

/* Reads the language file to the start of song memory and returns the bytes it keeps there; with no
   usable file (fewer than language_minimum bytes) the built-in texts are used and nothing is kept. */
static long load_language(unsigned char *song)
{
    use_builtin_language();
    long bytes = 0;
    short file = (short)Fopen((char *)atari_mem + st_language_file_text, 0);
    if (file > 0) {
        bytes = Fread(file, language_limit, song);
        Fclose(file);
    }
    if (bytes < language_minimum) {
        parse_language_text();
        return 0;
    }

    st_write_pointer(atari_mem + st_language_start_ptr, song);
    parse_language_text();
    /* The parser can stop before the last byte read. Keep only the parsed
       text, rounding up to the next even address for the song. */
    uint32_t used = be_read32(atari_mem + st_language_end_ptr) - be_read32(atari_mem + st_language_start_ptr);
    return (long)((used + 1u) & ~1u);
}

/* 0x12E194 init_memory */
short init_memory(void)
{
    bind_loader();
    reserve_score_task();

    /* GEMDOS returns a byte count for Malloc(-1), an address otherwise. */
    long available = (long)st_address(Malloc(-1));
    long bytes = (available > max_song ? max_song : available) - reserved_bytes;
    unsigned char *song = st_pointer(st_address(Malloc(bytes)) & ~1u);
    if (bytes < min_song) {
        form_alert(1, (const char *)atari_mem + st_memory_panic_text);
        return 1;
    }

    long used = load_language(song);
    unsigned char *link = st_cell_pointer(st_softlink_ptr);
    be_write32(link + shared_parameters, be_read32(atari_mem + st_note_names_ptr));
    set_decoded(st_relocate_ptr, initial_relocation);
    st_write_pointer(st_cell_pointer(st_loader_ptr), song + used);
    set_memory_limits(bytes - used);
    svc_0D();
    return 0;
}
