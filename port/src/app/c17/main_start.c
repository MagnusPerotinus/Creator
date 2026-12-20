/* Desktop, resource trees and the handoff to the main event loop. */
#include "main_start.h"

/* color_window is the wind_create kind used outside high resolution; window_name is WF_NAME and
   title_high/title_low form the Atari address 0x134F24 of the window title. The color_* values are the
   text metrics of medium resolution (640x200). */
enum {
    medium_resolution = 1, color_window = 0x1cb, desktop_border = 3,
    color_height = 200, color_columns = 80, color_font = 8, color_baseline = 6,
    display_mode = 3, screen_pixels = 640, screen_words = 40, shift_mask = 3,
    window_name = 2, title_high = 0x13, title_low = 0x4f24, startup_mode = 4,
    remote_mode = 0x41, timer_extra = 9, start_driver = 9, start_offset = 4
};

/* True when the C-Lab loader's trap #8 handler is installed (checked in supervisor mode). */
static bool loader_available(void)
{
    void *stack = st_pointer(Super(NULL));
    short present = clab_check_trap8_handler();
    Super(stack);
    return present == 1;
}

/* 0x120122 init_sequencer */
void init_sequencer(void)
{
    use_builtin_language();
    st_put_word(st_selected_mode_word, 1);
    menu_check_item(st_word(st_second_mode_word), st_cell_pointer(st_menu_tree_ptr));
    rsrc_gaddr(0, 0, atari_mem + st_main_tree_ptr);
    rsrc_gaddr(0, 1, atari_mem + st_editor_tree_ptr);
    st_put_word(st_init_mode_word, startup_mode);
    st_put_word(st_selected_track_word, 0);
    st_put_word(st_active_field_word, 0);
    object_select(first_parameter_item, st_cell_pointer(st_main_tree_ptr));
    if (!loader_available()) {
        form_alert(1, (const char *)atari_mem + st_loader_error_text);
        return;
    }
    read_shift_state();
    if (init_memory())
        return;

    set_decoded(st_remote_key_ptr, 0);
    set_decoded(st_remote_mode_ptr, remote_mode);
    st_put_word(st_editor_open_word, 0);
    be_write32(atari_mem + st_start_state_long, be_read32(st_cell_pointer(st_desk_source_ptr) + start_offset));
    /* Only the marker address survives startup. Give it application lifetime. */
    static uint32_t stack_anchor;
    st_write_pointer(atari_mem + st_initial_stack_ptr, &stack_anchor);
    new_song();
    st_put_word(st_song_offset_word, dongle_song_offset());
    layout_main_screen();
    st_put_word(st_timer_slots_word, (short)song_header_get(beats_offset) + timer_extra);
    set_decoded(st_relocate_ptr, relocation_mask);
    refresh_record_header();
    /* Moves the song base by the dongle-derived song offset less 2. */
    unsigned char *loader = st_cell_pointer(st_loader_ptr);
    short displacement = (short)(st_word(st_song_offset_word) - 2);
    be_write32(loader, be_read32(loader) + (uint32_t)displacement);
    load_autoload_song();
    driver_command(start_driver);
    renew_song_and_wait_for_header(apply_song_settings(), 0);
}

static void set_bitmap_geometry(enum st_cell width)
{
    /* The address precedes these eight words in each GEM bitmap. */
    uint16_t fields[] = {
        screen_pixels, (uint16_t)st_word(st_screen_height_word), screen_words, 0,
        (uint16_t)(3 - st_word(st_resolution_word)), 0, 0, 0
    };
    for (size_t index = 0; index < sizeof fields / sizeof fields[0]; ++index)
        be_write16(atari_mem + width + index * sizeof(uint16_t), fields[index]);
}

static void start_desktop(void)
{
    st_put_word(st_resolution_word, Getrez());
    if (st_word(st_resolution_word) != high_resolution)
        st_put_word(st_window_kind_word, color_window);
    st_put_word(st_gem_ap_id_word, appl_init());
    megaste_cache_off();
    short handle = graf_handle(atari_mem + st_gem_char_width_word, atari_mem + st_gem_char_height_word,
                               atari_mem + st_gem_box_width_word, atari_mem + st_gem_box_height_word);
    st_put_word(st_gem_phys_handle_word, handle);
    wind_get(0, work_rectangle, atari_mem + st_desk_x_word, atari_mem + st_desk_y_word,
             atari_mem + st_desk_w_word, atari_mem + st_desk_h_word);
    st_put_word(st_desk_w_word, st_word(st_desk_w_word) + desktop_border);
    open_vdi_workstation();
    if (st_word(st_resolution_word) == medium_resolution) {
        st_put_word(st_font_height_word, color_font);
        st_put_word(st_text_columns_word, color_columns);
        st_put_word(st_screen_height_word, color_height);
        st_put_word(st_baseline_word, color_baseline);
        st_put_word(st_start_display_word, display_mode);
    }
    linea_get_vars();
    st_write_pointer(atari_mem + st_screen_ptr, Logbase());
    linea_get_vars();
    select_screen_font(1);
    set_bitmap_geometry(st_source_width_word);
    set_bitmap_geometry(st_target_width_word);
}

static bool load_desktop_resources(void)
{
    bool supported = st_word(st_resolution_word) != 0;
    if (!supported)
        alert_from_text(1, atari_mem + st_resolution_key_byte);
    if (read_shift_state() & shift_mask) {
        short choice = form_alert(2, (const char *)atari_mem + st_vdi_prompt_text);
        st_put_word(st_desktop_application_index_word, choice - 1);
    }
    if (!supported)
        return false;
    if (!rsrc_load((char *)st_cell_pointer(st_resource_file_ptr))) {
        form_alert(1, (const char *)atari_mem + st_resource_error_text);
        return false;
    }

    /* Tree six is loaded after tree thirteen in the original resource order. */
    static const struct {
        short index;
        enum st_cell address;
    } trees[] = {
        {0, st_menu_tree_ptr}, {1, st_tree_01_byte}, {2, st_tree_02_byte}, {3, st_tree_03_byte},
        {4, st_fourth_tree_ptr}, {5, st_tree_05_byte}, {7, st_sync_tree_ptr}, {8, st_tree_08_byte},
        {9, st_tree_09_byte}, {10, st_tree_10_byte}, {11, st_eleventh_tree_ptr}, {12, st_tree_12_byte},
        {13, st_tree_13_byte}, {6, st_tree_06_byte}, {14, st_tree_14_byte}, {15, st_tree_15_byte},
        {16, st_tree_16_byte}
    };
    for (size_t index = 0; index < sizeof trees / sizeof trees[0]; ++index)
        rsrc_gaddr(0, trees[index].index, atari_mem + trees[index].address);
    return load_second_resource(st_cell_pointer(st_additional_file_ptr)) == 0;
}

/* 0x12EFEC open_main_window */
void open_main_window(void)
{
    short left = st_word(st_desk_x_word);
    short top = st_word(st_desk_y_word);
    short width = st_word(st_desk_w_word);
    short height = st_word(st_desk_h_word);
    short window = wind_create(st_word(st_window_kind_word), left, top, width, height);
    st_put_word(st_main_window_word, window);
    wind_set(window, window_name, title_high, title_low, 0, 0);
    graf_growbox((short)(left + width / 2), (short)(top + height / 2),
                 st_word(st_gem_box_width_word), st_word(st_gem_box_height_word), left, top, width, height);
    wind_open(window, left, top, width, height);
    wind_get(window, work_rectangle, atari_mem + st_work_x_word, atari_mem + st_work_y_word,
             atari_mem + st_work_width_word, atari_mem + st_work_height_word);
    st_put_word(st_top_window_word, window);
}

/* 0x12F226 creator_main */
short creator_main(short argc, creator_argument *argv, creator_argument *envp)
{
    (void)argc;
    (void)argv;
    (void)envp;
    start_desktop();
    if (!load_desktop_resources()) {
        v_clsvwk(st_word(st_vdi_word));
        return appl_exit();
    }

    init_sequencer();
    menu_bar((struct OBJECT *)st_cell_pointer(st_menu_tree_ptr), 1);
    open_main_window();
    save_work_area();
    graf_mouse(0, NULL);
    st_put_word(st_mouse_hide_word, 0);
    st_put_word(st_window_is_full_word, 0);
    st_put_word(st_startup_input_mode_word, display_mode);
    set_default_fill_style();
    notify_lynex(0);
    return main_event_loop();
}
