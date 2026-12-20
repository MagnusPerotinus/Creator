/* UI-free driver for the standalone and archived-code comparisons.

   Linked into c17_check and x64_song, which do not link the Windows layer. The
   file provides three kinds of definitions:
   - wrappers for the routines declared in editor_fixture.h (linked with --wrap);
   - the TOS, GEM and VDI calls and loader services the tested code reaches;
   - stubs that abort() because the tests must never reach them.
   The recording stubs write into struct editor_fixture, and the scripted ones
   return what the test stored there. Address checks against ST memory cells
   make a stub abort if it is called with arguments it does not model. */
#include "editor_fixture.h"
#include "editor_services.h"
#include "creator_c.h"
#include "services.h"
#include "st_memory.h"
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

struct editor_fixture *editor_fixture_state(void)
{
    static struct editor_fixture state;
    return &state;
}

/* Keep the editor's row table, scrolling and selection logic live.
   Only the actual drawing and input devices are replaced here. */
/* GEM OBJECT size and its ob_x/ob_y offsets, the objc_draw/objc_find depth the
   editor uses, and the highest graf_mouse shape number accepted. */
enum { gem_size = 24, gem_left = 16, gem_top = 18, gem_depth = 8, max_mouse = 6 };

void *Logbase(void)
{
    return st_cell_pointer(st_screen_ptr);
}

/* Record the page switch. As in XBIOS, an address of -1 leaves that page
   unchanged; a resolution change is not expected. */
void Setscreen(void *logical, void *physical, short resolution)
{
    if (resolution != -1)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    if (st_address(physical) != UINT32_MAX)
        state->physical_page = physical;
    if (st_address(logical) != UINT32_MAX)
        state->page = logical;
    ++state->screens;
}

void st_count_down(long rounds)
{
    (void)rounds;
    abort(); /* Opening must have been acknowledged during layout. */
}

/* Record title and vertical slider updates of the main window. */
short wind_set(short handle, short field, short first, short second, short third, short fourth)
{
    enum { title = 2, position = 9, size = 16 }; /* WF_NAME, WF_VSLIDE, WF_VSLSIZE */
    if (handle != st_word(st_main_window_word) || third || fourth)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    switch (field) {
    case title:
        if (st_pointer((uint32_t)(uint16_t)first << 16 | (uint16_t)second) != atari_mem + st_window_title_text)
            abort();
        ++state->titles;
        break;
    case position:
        state->slider = first;
        ++state->sliders;
        break;
    case size:
        state->thumb = first;
        ++state->slider_sizes;
        break;
    default:
        abort();
    }
    return 1;
}

/* Count the dongle check made before an undo copy (make_undo_copy); it returns 0. */
short __wrap_check_dongle_in_editor(long base, short offset, void *data)
{
    enum { check_base = 0x8000, check_offset = 0x300 }; /* the arguments editor_object.c passes */
    if (base != check_base || offset != check_offset || data != atari_mem + st_shared_value_long)
        abort();
    ++editor_fixture_state()->undo_checks;
    return 0;
}

void __wrap_set_object_two_offset(long address)
{
    if (address != st_long(st_exit_object_long))
        abort();
    ++editor_fixture_state()->object_checks;
}

/* The isolated dialog comparison supplies the GEM services. */
void vro_cpyfm(short handle, short mode, editor_gem_word *points, struct MFDB *source, struct MFDB *destination)
{
    (void)handle;
    (void)mode;
    (void)points;
    (void)source;
    (void)destination;
    abort();
}

short form_do(struct OBJECT *tree, short start)
{
    (void)tree;
    (void)start;
    abort();
}

short form_dial(short flag, short start_x, short start_y, short start_width, short start_height,
                short end_x, short end_y, short end_width, short end_height)
{
    (void)flag;
    (void)start_x;
    (void)start_y;
    (void)start_width;
    (void)start_height;
    (void)end_x;
    (void)end_y;
    (void)end_width;
    (void)end_height;
    abort();
}

short form_center(struct OBJECT *tree, editor_gem_word *left, editor_gem_word *top,
                  editor_gem_word *width, editor_gem_word *height)
{
    (void)tree;
    (void)left;
    (void)top;
    (void)width;
    (void)height;
    abort();
}

short __wrap_save_page_screen(void) { return refresh_object_and_redraw(); }
void __wrap_edit_list_event_value(short step) { editor_fixture_state()->operation = step; }
short __wrap_draw_text_in_box(short left, short baseline, void *text)
{
    struct editor_fixture *state = editor_fixture_state();
    state->text_hash = state->text_hash * 31u + 1;
    return draw_text_fast(left, baseline, text);
}

void __wrap_draw_free_events(void) { ++editor_fixture_state()->free_draws; }

void __wrap_load_midi_file_data(long mode)
{
    enum { fresh_page = -999 }; /* reload_page in editor_session.c */
    if (mode != fresh_page)
        abort();
    ++editor_fixture_state()->page_loads;
}

/* Count the editor's driver reads (returning the scripted result) and sync changes. */
short __wrap_driver_command(short command)
{
    enum { read_step = 16, sync_command = 9 }; /* driver_read (editor_session.c), driver_sync_command (song_fields.c) */
    if (command == sync_command) {
        ++editor_fixture_state()->sync_changes;
        return 0;
    }
    if (command != read_step)
        abort();
    ++editor_fixture_state()->driver_reads;
    return editor_fixture_state()->result;
}

short vswr_mode(short handle, short mode)
{
    if (handle != st_word(st_vdi_word))
        abort();
    editor_fixture_state()->write_mode = mode;
    return mode;
}

/* Hash every filled rectangle. In XOR mode (3) it is an inversion: keep its
   corners; other modes only count as fills. */
void vr_recfl(short handle, editor_gem_word *points)
{
    struct editor_fixture *state = editor_fixture_state();
    if (handle != st_word(st_vdi_word))
        abort();
    for (int index = 0; index < 4; ++index)
        state->fill_hash = state->fill_hash * 31u + be_read16((unsigned char *)points + 2 * index);
    if (state->write_mode != 3) {
        ++state->fills;
        return;
    }
    for (int index = 0; index < 4; ++index)
        state->rectangle[index] = (short)be_read16((unsigned char *)points + 2 * index);
    ++state->column_inverts;
}

/* Record the item and clip box. Item 4 of the editor tree drawn alone (depth 0)
   is the signature object. */
short objc_draw(struct OBJECT *tree, short item, short depth, short left, short top, short width, short height)
{
    if (!tree || (depth != gem_depth && depth != 1 && depth != 0))
        abort();
    struct editor_fixture *state = editor_fixture_state();
    if (!depth && item == 4 && tree == (void *)st_cell_pointer(st_editor_tree_ptr))
        ++state->signatures;
    state->drawn = item;
    state->clip[0] = left;
    state->clip[1] = top;
    state->clip[2] = width;
    state->clip[3] = height;
    return refresh_object_and_redraw();
}

short objc_find(struct OBJECT *tree, short item, short depth, short mouse_x, short mouse_y)
{
    if (!tree || depth != gem_depth || mouse_y != st_word(st_mouse_y_word))
        abort();
    /* The group lookup exposes a child object and probes one pixel
       to the right of the original hit. */
    if (!item && mouse_x == st_word(st_mouse_x_word) + 1)
        return editor_fixture_state()->child_hit;
    if ((item != 0 && item != 1) || mouse_x != st_word(st_mouse_x_word))
        abort();
    return editor_fixture_state()->hit;
}

short objc_offset(struct OBJECT *tree, short item, editor_gem_word *left, editor_gem_word *top)
{
    editor_fixture_state()->offset_item = item;
    /* Stand in for the playback worker during the first layout pass.
       The archived caller also polls this word after positioning item 6. */
    enum { list_item = 6, open_request = 0xf0 };
    if (item == list_item && tree == (void *)st_cell_pointer(st_editor_tree_ptr) &&
        be_read16(st_cell_pointer(st_preview_request_ptr)) == open_request) {
        be_write16(st_cell_pointer(st_preview_request_ptr), 0);
        ++editor_fixture_state()->entries;
    }
    unsigned char *object = (unsigned char *)tree + gem_size * item;
    be_write16(left, be_read16(object + gem_left));
    be_write16(top, be_read16(object + gem_top));
    return 1;
}

/* Resizing a note bar in the graphic editor: answer the scripted size. */
short graf_rubberbox(short left, short top, short min_width, short min_height,
                     editor_gem_word *width, editor_gem_word *height)
{
    struct editor_fixture *state = editor_fixture_state();
    state->drag_kind = 3;
    state->clip[0] = left;
    state->clip[1] = top;
    state->clip[2] = min_width;
    state->clip[3] = min_height;
    be_write16(width, (uint16_t)state->resize_width);
    be_write16(height, (uint16_t)state->resize_height);
    return 1;
}

short graf_dragbox(short width, short height, short left, short top, short bound_x, short bound_y,
                   short bound_width, short bound_height, editor_gem_word *end_x, editor_gem_word *end_y)
{
    /* A note bar moved sideways in the graphic editor, bounded by the bar plus
       editor_margin (128): drop it at drop_x on the same row. */
    if (bound_width == width + 128 && bound_height == height && bound_y == top) {
        struct editor_fixture *state = editor_fixture_state();
        state->drag_kind = 4;
        state->clip[0] = left;
        state->clip[1] = top;
        state->clip[2] = width;
        state->clip[3] = height;
        be_write16(end_x, (uint16_t)state->drop_x);
        be_write16(end_y, (uint16_t)top);
        return 1;
    }
    /* Otherwise a 2-pixel divider line dragged vertically (editor_mouse.c):
       record its bounds and drop it at drop_y. */
    if (width != bound_width || height != 2 || left != bound_x)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    state->divider[0] = top;
    state->divider[1] = bound_y;
    state->divider[2] = bound_height;
    state->divider[3] = width;
    be_write16(end_x, (uint16_t)left);
    be_write16(end_y, (uint16_t)state->drop_y);
    return 1;
}

short wind_update(short mode)
{
    editor_fixture_state()->update_mode = mode;
    return 1;
}

void __wrap_send_unitor_position(void) { ++editor_fixture_state()->transport; }
void __wrap_update_transport_menu_text(void) { ++editor_fixture_state()->menu_updates; }
void __wrap_apply_song_tempo(void) { ++editor_fixture_state()->tempo_updates; }

short __wrap_send_unitor_command(short command)
{
    if (command != 11) /* locate_command in song_transport.c */
        abort();
    ++editor_fixture_state()->locate_commands;
    return 0;
}

long svc_39(void)
{
    ++editor_fixture_state()->tempo_records;
    return 0;
}
void __wrap_handle_softlink_command(void) { ++editor_fixture_state()->softlinks; }
void __wrap_key_command(void) { ++editor_fixture_state()->keys; }
short __wrap_poll_mouse_button_repeat(void) { return editor_fixture_state()->drag_button; }
void __wrap_main_page_mouse_click(void) { ++editor_fixture_state()->keys; }
void __wrap_apply_current_track_parameter(void) { ++editor_fixture_state()->edits; }
void __wrap_open_midi_control_panel(void) { ++editor_fixture_state()->dialog; }
void __wrap_update_bar_zoom_label(void) { ++editor_fixture_state()->labels; }
void __wrap_goto_position_command(void) { ++editor_fixture_state()->locate_commands; }
long svc_1A(void) { ++editor_fixture_state()->transport; return 0; }

void __wrap_post_key_message_to_loader(void *message)
{
    (void)message;
    abort();
}

void __wrap_send_key_message_and_wait(char key, void *message)
{
    (void)key;
    (void)message;
    abort();
}

long xbios(short function_number, ...)
{
    (void)function_number;
    abort();
}

long Rsconf(short baud, short control, short ucr, short rsr, short tsr, short scr)
{
    (void)baud;
    (void)control;
    (void)ucr;
    (void)rsr;
    (void)tsr;
    (void)scr;
    abort();
}
void __wrap_locate_song_at_cursor(void) { ++editor_fixture_state()->transport; }
/* File and menu requests are traced in the isolated menu comparison.
   Other probes must never start file, device or application commands. */
short menu_tnormal(struct OBJECT *tree, short title, short normal)
{
    (void)tree;
    (void)title;
    (void)normal;
    abort();
}
void __wrap_run_dialog(short dialog, short mode, short field, void *tree, short left, short top)
{
    (void)dialog;
    (void)mode;
    (void)field;
    (void)tree;
    (void)left;
    (void)top;
    abort();
}
short __wrap_cut_insert_time_range(short object, long start, long end, short operation)
{
    (void)object;
    (void)start;
    (void)end;
    (void)operation;
    abort();
}
void __wrap_segment_copy_command(short mode) { (void)mode; abort(); }
void __wrap_double_half_command(short object, short twice)
{
    (void)object;
    (void)twice;
    abort();
}
void __wrap_load_settings_command(void) { abort(); }
void __wrap_format_disk_command(void) { abort(); }
void __wrap_load_arrange_command(short mode) { (void)mode; abort(); }
void __wrap_load_arrange(void) { abort(); }
void __wrap_load_pattern_command(void) { abort(); }
void __wrap_save_pattern_command(void) { abort(); }
void __wrap_sequence_file_command(short object) { (void)object; abort(); }
void __wrap_load_sequence_command(short object, short mode)
{
    (void)object;
    (void)mode;
    abort();
}
void __wrap_save_song_command(void) { abort(); }
void __wrap_load_song_command(short mode) { (void)mode; abort(); }
void __wrap_delete_file_command(void) { abort(); }
void __wrap_edit_capture_parameters(void) { abort(); }
void __wrap_edit_disable_transpose(void) { abort(); }
void __wrap_edit_count_in(void) { abort(); }
void __wrap_update_flag_by_index(short enabled, short index, void *flags)
{
    (void)enabled;
    (void)index;
    (void)flags;
    abort();
}
long svc_13(short tempo) { (void)tempo; abort(); }
void __wrap_copy_song_parameter_block(void *destination) { (void)destination; abort(); }
short __wrap_configure_softlink_position_display(void) { abort(); }
short __wrap_convert_song_format(short object) { (void)object; abort(); }
void __wrap_init_export_names(void) { abort(); }
void __wrap_upgrade_song_object_six(void) { abort(); }
void __wrap_apply_sync_reference_settings(void) { abort(); }
void __wrap_unused_softlink_hook(void) { abort(); }
long __wrap_init_object_seven_defaults(void) { abort(); }

void __wrap_new_song(void) { abort(); }
void __wrap_store_song_settings(void) { abort(); }
short __wrap_apply_song_settings(void) { abort(); }
short __wrap_check_transport_mode_four(void) { abort(); }
void __wrap_toggle_play_algorithm(void) { abort(); }
void __wrap_double_resolution_command(void) { abort(); }
void __wrap_toggle_byte_menu_option(short item, void *option)
{
    (void)item;
    (void)option;
    abort();
}
void __wrap_edit_drum_map(void) { abort(); }
void __wrap_edit_soft_link_settings(void) { abort(); }
void __wrap_load_midi_file(void) { abort(); }
void __wrap_save_midi_file(void) { abort(); }
/* Startup is exercised in the isolated desktop comparison. */
void __wrap_parse_language_text(void) { abort(); }
void __wrap_load_autoload_song(void) { abort(); }
short __wrap_dongle_song_offset(void) { abort(); }
void __wrap_share_event_variables(void) { abort(); }
void linea_get_vars(void) { abort(); }
void __wrap_set_memory_limits(long block_bytes) { (void)block_bytes; abort(); }
void __wrap_run_notator_ftn(void) { abort(); }
void __wrap_load_par_tab(void) { abort(); }
void __wrap_start_par_tab(void) { abort(); }
void __wrap_open_vdi_workstation(void) { abort(); }
void __wrap_save_work_area(void) { abort(); }
short __wrap_load_second_resource(void *filename) { (void)filename; abort(); }
short __wrap_main_event_loop(void) { abort(); }
void __wrap_notify_lynex(short closing) { (void)closing; abort(); }
void megaste_cache_off(void) { abort(); }
void megaste_cache_restore(void) { abort(); }
short clab_check_trap8_handler(void) { abort(); }
long Fread(short handle, long count, void *buffer) { (void)handle; (void)count; (void)buffer; abort(); }
short Fclose(short handle) { (void)handle; abort(); }
void *Malloc(long size) { (void)size; abort(); }
long Super(void *stack) { (void)stack; abort(); }
long Fopen(const char *fname, short mode) { (void)fname; (void)mode; abort(); }
short Getrez(void) { abort(); }
short vst_color(short handle, short color) { (void)handle; (void)color; abort(); }
void v_clsvwk(short handle) { (void)handle; abort(); }
short appl_init(void) { abort(); }
short appl_exit(void) { abort(); }
short rsrc_load(char *fname) { (void)fname; abort(); }
short menu_bar(struct OBJECT *tree, short show) { (void)tree; (void)show; abort(); }
short graf_handle(editor_gem_word *wchar, editor_gem_word *hchar,
                  editor_gem_word *wbox, editor_gem_word *hbox)
{
    (void)wchar;
    (void)hchar;
    (void)wbox;
    (void)hbox;
    abort();
}
short graf_growbox(short start_x, short start_y, short start_width, short start_height,
                   short final_x, short final_y, short final_width, short final_height)
{
    (void)start_x;
    (void)start_y;
    (void)start_width;
    (void)start_height;
    (void)final_x;
    (void)final_y;
    (void)final_width;
    (void)final_height;
    abort();
}
short wind_create(short kind, short x_position, short y_position, short width, short height)
{
    (void)kind;
    (void)x_position;
    (void)y_position;
    (void)width;
    (void)height;
    abort();
}
short wind_open(short handle, short x_position, short y_position, short width, short height)
{
    (void)handle;
    (void)x_position;
    (void)y_position;
    (void)width;
    (void)height;
    abort();
}
short wind_delete(short handle) { (void)handle; abort(); }
short wind_close(short handle) { (void)handle; abort(); }
void __wrap_dummy_callback_rts_1(void) { abort(); }
void __wrap_dummy_callback_rts_2(void) { abort(); }
long svc_0E(void) { abort(); }
long svc_0F(void) { abort(); }
long svc_10(void) { abort(); }
long svc_11(void) { abort(); }
long svc_12(void) { abort(); }
long svc_1F(void) { abort(); }
long svc_25(void) { abort(); }
long svc_2D(void) { abort(); }
long svc_31(void) { abort(); }
long svc_32(void) { abort(); }
long svc_33(void) { abort(); }
long svc_34(void) { abort(); }
long svc_36(void) { abort(); }
long svc_35(short command, short value, short extra)
{
    (void)command;
    (void)value;
    (void)extra;
    abort();
}
long svc_37(void) { abort(); }

short __wrap_quit_program(short confirm) { (void)confirm; abort(); }
long svc_38(short enabled, short bit)
{
    (void)enabled;
    (void)bit;
    abort();
}

void __wrap_main_button_command(short button) { editor_fixture_state()->setting = button; }
void __wrap_dispatch_page_key(void) { ++editor_fixture_state()->keys; }
void __wrap_test_all_messages(void) { ++editor_fixture_state()->graphics; }
/* Commands that open a dialog only record which one (dialog 1..6). */
void __wrap_edit_midi_thru(void) { editor_fixture_state()->dialog = 1; }
void __wrap_edit_input_handling(void) { editor_fixture_state()->dialog = 2; }
void __wrap_sync_reference_command(void) { editor_fixture_state()->dialog = 3; }
void __wrap_run_fittime_calculator(void) { editor_fixture_state()->dialog = 4; }
void __wrap_edit_tempo_interpreter(void) { editor_fixture_state()->dialog = 5; }
void __wrap_notepad_dialog(void) { editor_fixture_state()->dialog = 6; }
void __wrap_set_colors_inverted(void) { editor_fixture_state()->mode = 1; }
void __wrap_set_colors_normal(void) { editor_fixture_state()->mode = 0; }

short __wrap_update_file_menu_texts(short mode, long text)
{
    struct editor_fixture *state = editor_fixture_state();
    state->setting = mode;
    state->saved_events = (uint32_t)text;
    ++state->menu_updates;
    return 0;
}

long __wrap_get_play_start_position(short recording)
{
    editor_fixture_state()->setting = recording;
    return (long)be_read32(st_cell_pointer(st_song_position_ptr));
}

long svc_18(void)
{
    ++editor_fixture_state()->transport;
    return 0;
}

long svc_27(long tick)
{
    ++editor_fixture_state()->transport;
    editor_fixture_state()->last_tick = tick;
    return 0;
}
void __wrap_scrub_from_editor_cursor(void) { ++editor_fixture_state()->transport; }
void __wrap_transport_click_loop(void) { ++editor_fixture_state()->transport; }
void __wrap_set_hyper_display(short enabled) { st_put_word(st_hyper_enabled_word, enabled); }
void __wrap_follow_play_position(long tick)
{
    ++editor_fixture_state()->follows;
    editor_fixture_state()->last_tick = tick;
}

short __wrap_dispatch_menu_shortcut(short menu_index)
{
    editor_fixture_state()->setting = menu_index;
    return editor_fixture_state()->result;
}

/* Record the requested signature change instead of inserting it. */
void __wrap_insert_signature_change(long tick, short beats, short unit, short mode)
{
    if (mode)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    ++state->signature_changes;
    state->signature_tick = tick;
    state->beats = beats;
    state->unit = unit;
}

long __wrap_sync_reference_to_position(long reference, short mode)
{
    if (mode != 1)
        abort();
    return reference;
}

void __wrap_encode_note_and_preview(void) { st_run_cursor(st_encode_callback); }
void __wrap_insert_text_event(void) { ++editor_fixture_state()->dialog; }
/* Return the scripted shift state (4 = Control), or the mouse buttons when none is
   held, and store it where the program keeps the event keys. */
short __wrap_read_shift_state(void)
{
    short state = editor_fixture_state()->drag_modifiers;
    // End the scripted Ctrl drag when its last mouse sample is released.
    if (st_word(st_dragging_value_word) && !st_word(st_mouse_buttons_word))
        state = (short)(state & ~4);
    if (!state)
        state = st_word(st_mouse_buttons_word);
    st_put_word(st_event_keys_word, state);
    return state;
}

short __wrap_drag_list_item(short left, short top, short width, void *mouse_x, void *mouse_y, short height)
{
    (void)left;
    (void)top;
    (void)width;
    (void)height;
    if (mouse_x != atari_mem + st_mouse_x_word || mouse_y != atari_mem + st_mouse_y_word)
        abort();
    return editor_fixture_state()->result;
}

/* The real Hyper Edit routines run against a trace of ST drawing calls.
   Hash every argument in order, and keep the last bar for direct checks. */
void __wrap_draw_vertical_bar(short left, short bottom, short height, short filled_height, short width, short style)
{
    struct editor_fixture *state = editor_fixture_state();
    if (!state->bar_count)
        state->first_bar_bottom = bottom;
    const short fields[] = {left, bottom, height, filled_height, width, style};
    for (int index = 0; index < 6; ++index) {
        state->last_bar[index] = fields[index];
        state->bar_hash = state->bar_hash * 31u + (uint16_t)fields[index];
    }
    ++state->bar_count;
}

short vsl_type(short handle, short style)
{
    if (handle != st_word(st_vdi_word))
        abort();
    editor_fixture_state()->line_style = style;
    return style;
}

void v_pline(short handle, short count, editor_gem_word *points)
{
    if (handle != st_word(st_vdi_word) || (count != 2 && count != 5) || !points)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    for (int index = 0; index < 2 * count; ++index)
        state->line_hash = state->line_hash * 31u + be_read16((unsigned char *)points + 2 * index);
    ++state->lines;
}

short vsf_color(short handle, short color)
{
    if (handle != st_word(st_vdi_word))
        abort();
    return color;
}

short vsf_interior(short handle, short style) { return vsf_color(handle, style); }

/* Trace the bytes consumed by each field. Device names are fixed-width
   slices of one table and do not have individual terminators. */
static short record_text(int length, short left, short baseline, const unsigned char *text)
{
    struct editor_fixture *state = editor_fixture_state();
    state->text_left = left;
    state->text_top = baseline;
    ++state->text_count;
    unsigned int hash = state->text_hash;
    int boxed = st_word(st_boxed_text_word);
    if (boxed)
        state->boxed_left = left;
    hash = ((hash * 31u + left) * 31u + baseline) * 31u + boxed;
    hash = hash * 31u + length;
    int index = 0;
    for (; index < length && text[index]; ++index) {
        hash = hash * 31u + text[index];
        if (index < (int)sizeof state->last_text - 1)
            state->last_text[index] = (char)text[index];
    }
    state->last_text[index < (int)sizeof state->last_text ? index : (int)sizeof state->last_text - 1] = 0;
    state->text_hash = hash;
    return 0;
}

void __wrap_fill_object_rectangle(short left, short top, short width, short height)
{
    set_clip_rect(left, top, width, height);
}

void __wrap_request_midi_event_preview(short status, short channel, short note, char velocity)
{
    struct editor_fixture *state = editor_fixture_state();
    state->preview_status = status;
    state->preview_channel = channel;
    state->preview_note = note;
    state->preview_velocity = velocity;
}

/* Sent while the score is active: record the task and count layout requests. */
long svc_2E(short task)
{
    enum { layout = 13 };
    if (task == layout)
        ++editor_fixture_state()->layout_calls;
    editor_fixture_state()->operation = task;
    return 0;
}
void __wrap_interpret_byte_code(void) { ++editor_fixture_state()->graphics; }
void __wrap_dispatch_remote_note_command(void) { ++editor_fixture_state()->keys; }
void __wrap_dispatch_remote_button(void) { ++editor_fixture_state()->keys; }
void __wrap_refresh_screen_and_status_field(short status) { editor_fixture_state()->setting = status; }
void __wrap_refresh_transport_buttons(void) { ++editor_fixture_state()->transport; }
void __wrap_compare_song_settings_block(void) { ++editor_fixture_state()->sync_changes; }
void __wrap_refresh_default_event_pointer(void) { ++editor_fixture_state()->object_checks; }
void __wrap_unchanged_settings_hook(void) { ++editor_fixture_state()->layout_calls; }

void __wrap_object_list_hide(void *tree, void *items)
{
    (void)tree;
    (void)items;
    ++editor_fixture_state()->layout_calls;
}

void __wrap_object_list_change_state(short state, void *tree, void *items)
{
    (void)tree;
    (void)items;
    editor_fixture_state()->setting = state;
    ++editor_fixture_state()->layout_calls;
}

short wind_calc(short type, short kind, short left, short top, short width, short height,
                editor_gem_word *out_x, editor_gem_word *out_y, editor_gem_word *out_width, editor_gem_word *out_height)
{
    (void)type;
    (void)kind;
    (void)left;
    (void)top;
    (void)width;
    (void)height;
    (void)out_x;
    (void)out_y;
    (void)out_width;
    (void)out_height;
    abort();
}

short wind_get(short handle, short field, editor_gem_word *first, editor_gem_word *second,
               editor_gem_word *third, editor_gem_word *fourth)
{
    (void)field;
    be_write16(first, (uint16_t)handle);
    be_write16(second, 0);
    be_write16(third, 0);
    be_write16(fourth, 0);
    return 1;
}

void __wrap_update_screen(void) { ++editor_fixture_state()->screens; }
/* Font switches go into the text hash: 1 normal, 2 small, 3 medium. */
static void record_font(unsigned int size)
{
    struct editor_fixture *state = editor_fixture_state();
    state->text_hash = state->text_hash * 31u + size;
}

short __wrap_set_font_normal(void) { record_font(1); return 0; }
void __wrap_set_font_small(void) { record_font(2); }
void __wrap_set_font_medium(void) { record_font(3); }

void __wrap_draw_object_text_padded(short length, short item, void *text, void *tree)
{
    if (tree != st_cell_pointer(st_main_tree_ptr))
        abort();
    record_text(length, item, 0, text);
}

void __wrap_draw_track_meters(short action)
{
    if (action)
        abort();
    ++editor_fixture_state()->redraws;
}

short __wrap_update_signature_object(short action)
{
    editor_fixture_state()->setting = action;
    return refresh_object_and_redraw();
}

short evnt_multi(short flags, short clicks, short mask, short state,
                 short first, short left1, short top1, short width1, short height1,
                 short second, short left2, short top2, short width2, short height2,
                 editor_gem_word *message, short timer_low, short timer_high,
                 editor_gem_word *mouse_x, editor_gem_word *mouse_y, editor_gem_word *buttons,
                 editor_gem_word *modifiers, editor_gem_word *key, editor_gem_word *count)
{
    struct editor_fixture *fixture = editor_fixture_state();
    /* Only one wait is modelled: keyboard, button, message and timer events (0x33),
       left button double click, no rectangles, zero timer. */
    if (flags != 0x33 || clicks != 2 || mask != 1 || state != 1 ||
        first || left1 || top1 || width1 || height1 || second || left2 || top2 || width2 || height2 ||
        timer_low || timer_high || fixture->event_next >= fixture->event_count || fixture->event_next >= 8)
        abort();
    const struct page_event *event = &fixture->events[fixture->event_next++];
    be_write16(message, (uint16_t)event->message);
    be_write16(mouse_x, (uint16_t)fixture->drag_x);
    be_write16(mouse_y, (uint16_t)fixture->drag_y);
    be_write16(buttons, (uint16_t)fixture->drag_button);
    be_write16(modifiers, (uint16_t)event->modifiers);
    be_write16(key, (uint16_t)event->key);
    be_write16(count, 1);
    return event->flags;
}

void __wrap_enter_supervisor(void) { ++editor_fixture_state()->clock_reads; }
void __wrap_leave_supervisor(void) { ++editor_fixture_state()->clock_returns; }
void __wrap_begin_input_driver_interval(void) { ++editor_fixture_state()->interval_starts; }
short __wrap_end_input_driver_interval(void) { return ++editor_fixture_state()->interval_ends; }
void __wrap_forward_key_to_loader(void) { ++editor_fixture_state()->forwarded; }
long Bconin(short device) { (void)device; abort(); }
short vsf_style(short handle, short style) { return vsf_color(handle, style); }
void vsl_udsty(short handle, short pattern)
{
    if (handle != st_word(st_vdi_word) || pattern != 0x5555) /* dotted line */
        abort();
}

/* BIOS device 3 (MIDI) never has input; device 2 (console) returns key_ready. */
short Bconstat(short device)
{
    if (device == 3)
        return 0;
    if (device != 2)
        abort();
    ++editor_fixture_state()->polls;
    return editor_fixture_state()->key_ready;
}

void __wrap_call_loader_when_song_allocated(short service, short mode)
{
    editor_fixture_state()->operation = service;
    editor_fixture_state()->mode = mode;
}

short __wrap_invert_event_row(void)
{
    ++editor_fixture_state()->row_inverts;
    return 0;
}
void v_gtext(short handle, short left, short baseline, char *text)
{
    struct editor_fixture *state = editor_fixture_state();
    state->text_hash = state->text_hash * 31u + (unsigned short)handle;
    record_text(80, left, baseline, (unsigned char *)text);
}

void __wrap_draw_text_on_fill(short handle, short left, short baseline, void *text)
{
    struct editor_fixture *state = editor_fixture_state();
    state->text_hash = state->text_hash * 31u + 1;
    v_gtext(handle, left, baseline, text);
}

/* Check the GEM descriptors and copy the requested rectangle bit by bit,
   independent of the application's aligned and shifted byte writers. */
void __wrap_copy_raster_block(short handle, short mode, long points, short high, short low, long destination)
{
    const unsigned char *source = st_pointer(((uint32_t)(uint16_t)high << 16) | (uint16_t)low);
    const unsigned char *screen = st_pointer((uint32_t)destination);
    const unsigned char *box = st_pointer((uint32_t)points);
    /* Replace mode (3) from the label scratch MFDB (320 x 100, 20 words a row) to
       the screen MFDB (null address, 640 x 400, 40 words), both one plane; see
       parameter_raster.c. The box is source x1, 0, x2, y2 then the destination corners. */
    if (handle != st_word(st_vdi_word) || mode != 3 || be_read32(screen) ||
        be_read16(source + 4) != 320 || be_read16(source + 6) != 100 || be_read16(source + 8) != 20 ||
        be_read16(screen + 4) != 640 || be_read16(screen + 6) != 400 || be_read16(screen + 8) != 40 ||
        be_read32(source + 10) != 1 || be_read32(screen + 10) != 1)
        abort();
    int start = be_read16(box);
    int end = be_read16(box + 4);
    int bottom = be_read16(box + 6);
    int left = be_read16(box + 8);
    int top = be_read16(box + 10);
    /* The scratch area holds 120 rows even though its MFDB advertises 100. */
    if (be_read16(box + 2) || start > end || end >= 320 || bottom >= 120 ||
        left + end >= 640 || top + bottom >= 400 ||
        be_read16(box + 12) != left + end || be_read16(box + 14) != top + bottom)
        abort();
    const unsigned char *pixels = st_read_pointer(source);
    unsigned char *out = st_cell_pointer(st_screen_ptr);
    for (int row = 0; row <= bottom; ++row) {
        for (int bit = start; bit <= end; ++bit) {
            int target = left + bit - start;
            unsigned char *pixel = out + (top + row) * 80 + target / 8;
            unsigned char mask = (unsigned char)(0x80 >> (target & 7));
            if (pixels[row * 40 + bit / 8] & (0x80 >> (bit & 7)))
                *pixel |= mask;
            else
                *pixel &= (unsigned char)~mask;
        }
    }
}

/* Trace all text; also count ruler labels and blank list lines (with their baseline). */
short __wrap_draw_text_fast(short left, short baseline, void *text)
{
    struct editor_fixture *state = editor_fixture_state();
    if (text == atari_mem + st_ruler_one_text || text == atari_mem + st_middle_c_byte)
        ++state->labels;
    if (text == st_cell_pointer(st_blank_line_ptr) || text == st_read_pointer(atari_mem + st_blank_line_ptr + 8)) {
        state->baseline = baseline;
        ++state->blanks;
    }
    return record_text(80, left, baseline, text);
}

void __wrap_scroll_text_rows_up(short height, void *left, void *right, long bottom)
{
    (void)left;
    (void)right;
    (void)bottom;
    editor_fixture_state()->scroll += height;
}

void __wrap_scroll_text_rows_down(short height, void *left, void *right, long bottom)
{
    scroll_text_rows_up((short)-height, left, right, bottom);
}

/* Phase 1 saves the cursor and event pointer and moves to the object's first
   event under the filter (1 = nothing to edit); phase 2 restores both. */
short __wrap_object_edit_phase(short phase, short filter, short object)
{
    struct editor_fixture *state = editor_fixture_state();
    ++state->edits;
    if (phase == 1) {
        state->saved_cursor = st_cursor_value();
        state->saved_events = (unsigned int)st_long(st_object_events_ptr);
        if (!object_has_data(object) || seek_first_event_and_test_empty(object)) {
            st_set_cursor(state->saved_cursor);
            return 1;
        }
        save_restore_filter_flags(1, filter);
        st_put_long(st_object_events_ptr, (long)st_cursor_value());
        return 0;
    }
    if (phase != 2 || filter)
        abort();
    save_restore_filter_flags(0, 0);
    st_set_cursor(state->saved_cursor);
    st_put_long(st_object_events_ptr, (long)state->saved_events);
    if (state->saved_cursor)
        st_run_cursor(st_decode_callback);
    return 0;
}

short __wrap_refresh_object_and_redraw(void)
{
    ++editor_fixture_state()->redraws;
    return 0;
}

/* Record the final rendering request after the real numeric edit. */
short __wrap_draw_parameter_field(long value, short format, short left, short top, long context, short field_index)
{
    struct editor_fixture *state = editor_fixture_state();
    ++state->field_count;
    state->field_left = left;
    state->field_top = top;
    state->last_number = value;
    state->last_context = context;
    state->last_format = format;
    int boxed = st_word(st_boxed_text_word);
    if (boxed)
        state->boxed_left = left;
    unsigned int hash = state->field_hash;
    hash = ((hash * 31u + value) * 31u + format) * 31u + left;
    // Name buffers live on different native stacks. Compare their text,
    // keeping the exact context word for non-text formats.
    unsigned int content = (uint32_t)context;
    if (context && (format == 0xbe || format == 0xbf)) { /* text and name pointer formats */
        const unsigned char *text = st_pointer((uint32_t)context);
        content = 0;
        while (*text)
            content = content * 31u + *text++;
    }
    hash = ((hash * 31u + top) * 31u + content) * 31u + field_index;
    state->field_hash = hash * 31u + boxed;
    if (format == 0x42 || format == 0x47) { /* editor time and bar number formats count as rows */
        state->baseline = top;
        ++state->rows;
    }
    /* Count locator times drawn at item 0x43. Item 73 holds the Transform page's
       progress (see reset_editor_trees in x64_loader.cpp). */
    enum { locator = 0x3c, right_edge = 0x43, transform_target = 73, target_format = 15 };
    if (format == locator && state->offset_item == right_edge)
        ++state->locator_draws;
    state->object = state->offset_item;
    if (state->offset_item == transform_target && format == target_format) {
        ++state->drawn;
        state->object = (short)value;
    }
    state->setting = (short)value;
    state->mode = format;
    state->offset_item = -1;
    return 0;
}

void __wrap_redraw_main_page_callback(void) { refresh_object_and_redraw(); }
void *__wrap_find_text(void *text_data) { return text_data; }

void __wrap_format_signature_and_resolution(short signature, short resolution, void *destination)
{
    be_write16(destination, (uint16_t)signature);
    be_write16((unsigned char *)destination + 2, (uint16_t)resolution);
}

short graf_mouse(short number, void *form)
{
    if (number < 0 || number > max_mouse || form)
        abort();
    return 0;
}

void __wrap_menu_check_item(short item, void *tree)
{
    (void)tree;
    editor_fixture_state()->setting = item;
}

/* Item 4 gets a fixed rectangle: 20, 30, 600 x 100. */
void __wrap_object_rectangle(short item, void *tree, void *left, long top, long width, long height)
{
    (void)tree;
    if (item != 4)
        abort();
    be_write16(left, 20);
    be_write16(st_pointer((uint32_t)top), 30);
    be_write16(st_pointer((uint32_t)width), 600);
    be_write16(st_pointer((uint32_t)height), 100);
}

void __wrap_wait_mouse_press(short delay) { editor_fixture_state()->mode = delay; }

/* A single editable TEDINFO is sufficient for the three pop-up dialogs.
   Keep the descriptor outside the program image, like the GEM resources. */
/* input_spec is ob_spec of object 1 (24 + 12); the TEDINFO (28 bytes) follows the two objects. */
enum { input_dialog_first = 4, number_dialog = 5, input_dialog_last = 6, input_spec = 0x24 };
static unsigned char *dialog_storage(void)
{
    static unsigned char tree[2 * gem_size + 28];
    return tree;
}

/* Trees 4..6 are the input dialogs above; tree 11 is the current page tree. */
short rsrc_gaddr(short type, short index, void *address)
{
    if (!type && index >= input_dialog_first && index <= input_dialog_last) {
        unsigned char *tree = dialog_storage();
        st_write_pointer(address, tree);
        st_write_pointer(tree + input_spec, tree + 2 * gem_size);
        return 1;
    }
    if (type || index != 11)
        abort();
    st_write_pointer(address, st_cell_pointer(st_page_tree_ptr));
    return 1;
}

/* Answer only the dialog calls the tests make, matched by dialog number and field
   count, with the scripted result; any other call aborts. */
short __wrap_run_dialog_default(short dialog, short mode, short flags, void *fields, void *data, short count)
{
    struct editor_fixture *state = editor_fixture_state();
    /* Dialog 24 runs on the main tree and calls the page update hook once. */
    if (dialog == 24 && count == 1 && !mode && !flags) {
        state->dialog = dialog;
        st_write_pointer(atari_mem + st_page_tree_ptr, st_cell_pointer(st_main_tree_ptr));
        short (*refresh)(void) = (short (*)(void))(uintptr_t)st_cell_pointer(st_page_update_hook);
        refresh();
        short result = state->result;
        state->result = 0;
        return result;
    }
    if ((dialog == 11 && count == 1) || (dialog == 26 && (count == 8 || count == 10))
        || (dialog == 27 && count == 1)) {
        if (mode || flags || !fields || !data)
            abort();
        state->dialog = dialog;
        /* Dialog 11 returns its value from setting. */
        if (dialog == 11)
            be_write16(data, (uint16_t)state->setting);
        return state->result;
    }
    /* Dialog 2 is the range subdialog: return from and to as bytes. */
    if (dialog == 2 && count == 4 && !mode && !flags) {
        state->dialog = dialog;
        unsigned char *range = data;
        range[0] = (unsigned char)state->from;
        range[1] = (unsigned char)state->to;
        /* The range subdialog takes over the page used by Transform. */
        st_write_pointer(atari_mem + st_page_data_long, range);
        return state->range_result;
    }
    /* Dialogs 19 and 7 (and -4 below) keep their data in page for the test to check. */
    if ((dialog == 19 && count == 40) || (dialog == 7 && count == 8)) {
        if (mode || flags || !fields || !data)
            abort();
        state->dialog = dialog;
        state->page = data;
        short button = state->result;
        state->result = 0;
        return button;
    }
    if (dialog != -4 || mode || flags != 1 || !fields || count != 6)
        abort();
    editor_fixture_state()->dialog = dialog;
    editor_fixture_state()->page = data;
    return editor_fixture_state()->result;
}

/* Positioned dialogs: -8 (range on the arrangement start), 25 (row dialog), 15 and 13.
   Dialog 15 writes to, target_pattern and target_channel into its data words 2..4,
   and returns 0 when called again while state->dialog is still 15; dialog 13 writes from and to. */
short __wrap_run_dialog_at(short dialog, short mode, short flags, void *fields, void *data, short left, short top, short count)
{
    (void)left;
    (void)top;
    if (dialog == -8 && !mode && !flags && fields == atari_mem + st_range_fields_words &&
        data == atari_mem + st_arrange_start_long && count == 6) {
        editor_fixture_state()->dialog = dialog;
        return editor_fixture_state()->result;
    }
    if (dialog == 25 && mode == 0 && flags == 1 && fields == atari_mem + st_row_dialog_words && count == 6) {
        editor_fixture_state()->dialog = dialog;
        return editor_fixture_state()->result;
    }
    if (dialog == 15) {
        struct editor_fixture *state = editor_fixture_state();
        if (mode || flags || !fields || count != 5)
            abort();
        if (state->dialog == dialog)
            return 0;
        state->dialog = dialog;
        state->initial_channel = (short)be_read16((unsigned char *)data + 8);
        be_write16((unsigned char *)data + 4, (uint16_t)state->to);
        be_write16((unsigned char *)data + 6, (uint16_t)state->target_pattern);
        be_write16((unsigned char *)data + 8, (uint16_t)state->target_channel);
        return state->result;
    }
    if (dialog != 13 || mode || flags || !fields || count != 2)
        abort();
    editor_fixture_state()->dialog = dialog;
    be_write16(data, (uint16_t)editor_fixture_state()->from);
    be_write16((unsigned char *)data + 2, (uint16_t)editor_fixture_state()->to);
    return editor_fixture_state()->result;
}

void __wrap_renew_song_and_refresh_cursor(short action, short argument, short mode)
{
    (void)mode;
    svc_0C(0x72); /* renew_service in editor_links.c */
    editor_fixture_state()->mode = action;
    editor_fixture_state()->operation = argument;
}

short __wrap_check_edit_allowed(void)
{
    return 0;
}

short __wrap_alert_from_text(short button, void *key)
{
    if (button < 1 || button > 3 || !key)
        abort();
    ++editor_fixture_state()->alerts;
    return editor_fixture_state()->choice;
}

void __wrap_copy_saved_screen_area(void)
{
    ++editor_fixture_state()->redraws;
}

short __wrap_show_busy_mouse(void)
{
    ++editor_fixture_state()->busy;
    return 0;
}

short __wrap_show_arrow_mouse(void)
{
    return 0;
}

short form_alert(short button, const char *text)
{
    if (!text || button < 0 || button > 2)
        abort();
    ++editor_fixture_state()->alerts;
    return editor_fixture_state()->choice;
}

/* A real row change completes the handoff to the recording service.
   Capture both track numbers without starting the transport. */
short __wrap_finish_recording(short from, short target, short mode)
{
    if (mode != 1)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    state->previous_object = from;
    state->next_object = target;
    ++state->rows;
    return 0;
}

long clab_trap8(short service, ...)
{
    (void)service;
    abort();
}

short Kbrate(short initial, short repeat)
{
    editor_fixture_state()->key_delay = initial;
    editor_fixture_state()->key_repeat = repeat;
    return 0;
}

long Random(void)
{
    return editor_fixture_state()->random_value;
}

short __wrap_draw_frame_and_check_dongle(short mode, short action, short left, short top, short width, short height)
{
    struct editor_fixture *state = editor_fixture_state();
    const short words[] = {mode, action, left, top, width, height};
    for (size_t index = 0; index < sizeof words / sizeof words[0]; ++index)
        state->frame_hash = 31u * state->frame_hash + (uint16_t)words[index];
    return 0;
}

short __wrap_move_dialog_object(short item)
{
    editor_fixture_state()->move_item = item;
    return editor_fixture_state()->result;
}

short __wrap_edit_dialog_layout(short item, short mode)
{
    if (mode != 1)
        abort();
    editor_fixture_state()->layout_item = item;
    return editor_fixture_state()->result;
}

short __wrap_hide_mouse(void) { return 0; }
short __wrap_restore_mouse_shape(short previous) { return previous; }
short __wrap_compact_edited_track(void) { return (short)svc_22(st_word(st_working_object_word)); }
void __wrap_check_cartridge_hardware(void) {}
/* Play back a scripted drag: while drag_samples remain, each read puts the mouse at
   drag_x (unless 0), drag_y with drag_button held (default left); then release. */
short __wrap_read_mouse(void)
{
    struct editor_fixture *state = editor_fixture_state();
    if (state->drag_samples > 0) {
        if (state->drag_x)
            st_put_word(st_mouse_x_word, state->drag_x);
        st_put_word(st_mouse_y_word, state->drag_y);
        st_put_word(st_mouse_buttons_word, state->drag_button ? state->drag_button : 1);
        --state->drag_samples;
    } else {
        st_put_word(st_mouse_buttons_word, 0);
    }
    return 0;
}
void __wrap_redraw_open_windows(void) { refresh_object_and_redraw(); }
short __wrap_redraw_work_area(void) { return refresh_object_and_redraw(); }
void __wrap_edit_universal_map(void) { abort(); }

short __wrap_set_clip_rect(short left, short top, short width, short height)
{
    (void)left;
    (void)top;
    (void)width;
    (void)height;
    return 0;
}

/* The items come as a zero-terminated word list in memory when flags has 0x100,
   otherwise as zero-terminated arguments; bit 0 of flags is stored per item. */
void __wrap_set_objects_hidden(int flags, ...)
{
    va_list args = {0};
    va_start(args, flags);
    const unsigned char *list = flags & 0x100 ? va_arg(args, unsigned char *) : NULL;
    for (;;) {
        int item = list ? be_read16(list) : va_arg(args, int);
        if (!item)
            break;
        if (item < 0 || item > 40)
            abort();
        editor_fixture_state()->hidden[item] = (unsigned char)(flags & 1);
        if (list)
            list += 2;
    }
    va_end(args);
}

/* Type input_name into the input dialog's text, as the user would, and record
   where the edit field starts. */
void __wrap_show_dialog_at(short dialog, short mode, short field, short left, short top)
{
    if (mode || field != 1 || dialog < input_dialog_first || dialog > input_dialog_last)
        abort();
    struct editor_fixture *state = editor_fixture_state();
    unsigned char *text = st_read_pointer(dialog_storage() + 2 * gem_size);
    if (state->input_name[0] && text) {
        if (dialog != number_dialog)
            memcpy(state->previous_name, text, sizeof state->previous_name);
        memcpy(text, state->input_name, sizeof state->input_name);
        state->input_name[0] = 0;
        ++state->edits;
    }
    state->field_left = (short)(left + 4);
    state->field_top = (short)(top + st_word(st_font_height_word));
}

void v_hide_c(short handle)
{
    if (handle != st_word(st_vdi_word))
        abort();
    ++editor_fixture_state()->cursor_hides;
}

void v_show_c(short handle, short reset)
{
    if (handle != st_word(st_vdi_word) || reset != 1)
        abort();
    ++editor_fixture_state()->cursor_shows;
}

/* Only 31 x 24 fields are expected. Style 0 draws the blank field text, styles 1
   and 2 the choice text; style 2 is counted but not added to the text trace. */
void __wrap_draw_padded_parameter_text(short left, short top, short width, void *text, short height, short style)
{
    if (width != 31 || height != 24 || style < 0 || style > 2)
        abort();
    if (text != atari_mem + (style ? st_field_choices_byte : st_field_space_text + 1))
        abort();
    if (style != 2)
        record_text(width, left, top, text);
    ++editor_fixture_state()->choice_draws;
    editor_fixture_state()->field_left = left;
    editor_fixture_state()->field_top = top;
}

/* Device and application calls outside the editor fixture. */
void __wrap_shift_events_by(long delta)
{
    (void)delta;
    abort();
}
short __wrap_check_event_reserve(void) { abort(); }
short __wrap_set_drive_and_path(void *name)
{
    (void)name;
    abort();
}
void __wrap_write_variable_length(long value)
{
    (void)value;
    abort();
}
short Dfree(void *buffer, short drive)
{
    (void)buffer;
    (void)drive;
    abort();
}
long Pexec(short mode, char *name, void *command, void *environment)
{
    (void)mode;
    (void)name;
    (void)command;
    (void)environment;
    abort();
}
short Flopwr(void *buffer, long filler, short drive, short sector, short track, short side, short count)
{
    (void)buffer;
    (void)filler;
    (void)drive;
    (void)sector;
    (void)track;
    (void)side;
    (void)count;
    abort();
}
short Flopfmt(void *buffer, long filler, short drive, short sectors, short track, short side,
              short interleave, long magic, short pattern)
{
    (void)buffer;
    (void)filler;
    (void)drive;
    (void)sectors;
    (void)track;
    (void)side;
    (void)interleave;
    (void)magic;
    (void)pattern;
    abort();
}
void Midiws(short count, void *buffer)
{
    (void)count;
    (void)buffer;
    abort();
}
void Protobt(void *buffer, long serial, short type, short executable)
{
    (void)buffer;
    (void)serial;
    (void)type;
    (void)executable;
    abort();
}
void vq_key_s(short handle, editor_gem_word *status)
{
    (void)handle;
    (void)status;
    abort();
}
void vq_mouse(short handle, editor_gem_word *status, editor_gem_word *left, editor_gem_word *top)
{
    (void)handle;
    (void)status;
    (void)left;
    (void)top;
    abort();
}
short vst_point(short handle, short point, editor_gem_word *width, editor_gem_word *height,
                editor_gem_word *cell_width, editor_gem_word *cell_height)
{
    (void)handle;
    (void)point;
    (void)width;
    (void)height;
    (void)cell_width;
    (void)cell_height;
    abort();
}
void vs_clip(short handle, short flag, editor_gem_word *points)
{
    (void)handle;
    (void)flag;
    (void)points;
    abort();
}
void vs_color(short handle, short index, editor_gem_word *values)
{
    (void)handle;
    (void)index;
    (void)values;
    abort();
}
void v_circle(short handle, short left, short top, short radius)
{
    (void)handle;
    (void)left;
    (void)top;
    (void)radius;
    abort();
}
void v_opnvwk(editor_gem_word *input, editor_gem_word *handle, editor_gem_word *output)
{
    (void)input;
    (void)handle;
    (void)output;
    abort();
}
short appl_write(short application, short length, void *buffer)
{
    (void)application;
    (void)length;
    (void)buffer;
    abort();
}
short appl_find(char *name)
{
    (void)name;
    abort();
}

/* Song, track, sync reference and file-reading routines the tests must not reach. */
void __wrap_prepare_record_track(short mode, short object)
{
    (void)mode;
    (void)object;
    abort();
}
void __wrap_insert_signature_event_pair(long address, long tick, short beats, short unit, short check_position)
{
    (void)address;
    (void)tick;
    (void)beats;
    (void)unit;
    (void)check_position;
    abort();
}
void __wrap_tidy_recorded_track(short object)
{
    (void)object;
    abort();
}
void __wrap_load_sync_reference(short mode)
{
    (void)mode;
    abort();
}
void __wrap_save_sync_reference(void) { abort(); }
void __wrap_capture_midi_panel_transform(void) { abort(); }
short __wrap_update_panel_object_visibility(short action, short item, void *tree)
{
    (void)action;
    (void)item;
    (void)tree;
    abort();
}
void __wrap_set_up_object7_tables(void) { abort(); }
void __wrap_offset_sync_extension_events(long delta)
{
    (void)delta;
    abort();
}
void __wrap_retime_sync_reference_events(long tick, long tempo, long time)
{
    (void)tick;
    (void)tempo;
    (void)time;
    abort();
}
long __wrap_find_tempo_event(long start)
{
    (void)start;
    abort();
}
void __wrap_write_tempo_events(long start, long end, long tempo, long time)
{
    (void)start;
    (void)end;
    (void)tempo;
    (void)time;
    abort();
}
void __wrap_cursor_to_list_start(void) { abort(); }
short __wrap_read_file_bytes(long count, void *data)
{
    (void)count;
    (void)data;
    abort();
}
short __wrap_skip_file_bytes(long count)
{
    (void)count;
    abort();
}

short __wrap_finish_embedded_track_extraction(short object, short mode)
{
    (void)object;
    (void)mode;
    abort();
}

void __wrap_locate_object_end_after_marker(short object, void *address)
{
    (void)object;
    (void)address;
    abort();
}

long __wrap_repair_object_header(short object)
{
    (void)object;
    abort();
}

void __wrap_renew_object_and_end_song_move(short result, short mode)
{
    (void)result;
    (void)mode;
    abort();
}

void Fsetdta(void *transfer_area)
{
    (void)transfer_area;
    abort();
}

short Fsfirst(const char *fspec, short attribs)
{
    (void)fspec;
    (void)attribs;
    abort();
}

short Dgetdrv(void)
{
    abort();
}

long Dsetdrv(short drive)
{
    (void)drive;
    abort();
}

short Dsetpath(char *path)
{
    (void)path;
    abort();
}

short Fdelete(char *fname)
{
    (void)fname;
    abort();
}

long Fwrite(short handle, long count, void *buffer)
{
    (void)handle;
    (void)count;
    (void)buffer;
    abort();
}

short Frename(short zero, char *oldname, char *newname)
{
    (void)zero;
    (void)oldname;
    (void)newname;
    abort();
}

short Dgetpath(char *path, short drive)
{
    (void)path;
    (void)drive;
    abort();
}

long Fcreate(char *fname, short attr)
{
    (void)fname;
    (void)attr;
    abort();
}

long Fseek(long offset, short handle, short seekmode)
{
    (void)offset;
    (void)handle;
    (void)seekmode;
    abort();
}

short fsel_input(char *path, char *file, creator_button *button)
{
    (void)path;
    (void)file;
    (void)button;
    abort();
}
