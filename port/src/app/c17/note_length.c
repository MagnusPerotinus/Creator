/* Note length fields and the editor's paired attack/release rows. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

/* length_dialog is resource tree 11; title_offset and signature_offset are byte offsets of the
   ob_spec of its title and signature objects. length_descriptor is the atari_mem offset of the length
   field descriptor. absolute_length and defer_refresh are special field ids for edit_note_length: set
   the given length, and set it without redrawing. keyboard_accept is the dialog's Return result. */
enum {
    length_dialog = 11,
    title_offset = 0x54,
    signature_offset = 0x84,
    length_fields = 0x195 * 2,
    menu_entry_size = 24,
    menu_label = 12,
    humanize_menu = 17,
    length_descriptor = 0x321e8,
    absolute_length = 0x7a7,
    defer_refresh = 0x7a8,
    minimum_graphic = 24,
    grid_offset = 0x20,
    signature_index = 0x1e,
    keyboard_accept = -99,
    accept_button = 7,
    maximum_spread = 100,
    randomize = 9,
    length_changed = 6,
    position_changed = 5,
    sort_flags = 0xff
};

/* 0x115918 edit_note_length_dialog */
short edit_note_length_dialog(void *title)
{
    unsigned char address[4] = {0};
    rsrc_gaddr(0, length_dialog, address);
    unsigned char *tree = st_read_pointer(address);
    st_write_pointer(st_read_pointer(tree + title_offset), title);
    short resolution = (short)song_header_get(grid_offset);
    short signature = (short)song_header_get(signature_index);
    format_signature_and_resolution(signature, resolution, st_read_pointer(st_read_pointer(tree + signature_offset)));
    short button = run_dialog_default(length_dialog, 0, 0, atari_mem + st_length_fields_words + length_fields,
                                      atari_mem + st_length_input_word, 1);
    return button == keyboard_accept || button == accept_button ? st_word(st_length_input_word) : -1;
}

/* 0x10A8EC humanize_length_command */
void humanize_length_command(short operation, short menu_item)
{
    unsigned char *item = st_cell_pointer(st_menu_tree_ptr) + menu_item * menu_entry_size;
    short ticks = edit_note_length_dialog(st_read_pointer(item + menu_label));
    short object = st_word(st_working_object_word);
    short result = ticks;
    if (st_word(st_editor_open_word) != 1) {
        object = current_object_number();
        result = object;
    }
    if (ticks >= 0) {
        open_object_in_editor(object);
        if (operation == humanize_menu) {
            quantize_events(object, 1, ticks > maximum_spread ? maximum_spread : ticks, randomize);
            if (st_word(st_snap_bar_word))
                snap_early_events_to_bar_one(object);
            result = set_track_name_tag(object, atari_mem + st_humanize_text);
        } else {
            quantize_events(object, 1, ticks, operation);
            result = set_track_name_tag(object, atari_mem + st_length_text);
        }
    }
    restore_mouse_shape(result);
}

/* 0x10621C compute_note_graphic_length */
void compute_note_graphic_length(void)
{
    position_to_bar((long)be_read32(st_cell_pointer(st_editor_origin_ptr)) + position());
    long length = cursor_note_length();
    st_put_long(st_graphic_length_long, length < minimum_graphic ? minimum_graphic : length);
}

/* 0x10EC9E duplicate_cursor_event
   Inserts a copy of the event one grid step later with velocity 0, i.e. a release for a note. */
void duplicate_cursor_event(void)
{
    st_run_cursor(st_decode_callback);
    unsigned char *copy = st_pointer(st_cursor_value() + record_size);
    if (svc_21(copy, copy + record_size))
        return;
    adjust_editor_event_counts(1);
    st_set_cursor(st_address(copy));
    short index = (short)song_header_get(grid_offset);
    short ticks = (short)be_read16(atari_mem + st_grid_ticks_word + index * 2);
    set_position(position() + ticks);
    set_decoded(st_velocity_ptr, 0);
    st_run_cursor(st_encode_callback);
}

static short baseline(short row)
{
    return (short)(st_word(st_arrange_y_word) + st_word(st_font_height_word) * row);
}

/* 0x125FE8 refresh_matching_note_off */
void refresh_matching_note_off(long address)
{
    uint32_t saved = st_cursor_value();
    if (!st_word(st_cached_word)) {
        address = svc_1D() ? (long)st_cursor_value() : -1;
        st_set_cursor(saved);
        if (address == -1)
            return;
    }
    for (short row = 0; row <= st_word(st_visible_rows_word); ++row) {
        if (be_read32(atari_mem + st_row_entries_ptr + row * 4) != (uint32_t)address)
            continue;
        decode_at((uint32_t)address);
        hide_mouse();
        restore_mouse_shape(draw_editor_row_with_background(st_word(st_arrange_x_word), baseline(row)));
        st_set_cursor(saved);
        return;
    }
}

static long length_field(long value, short step)
{
    short offset = (short)(st_word(st_event_column_word) * 2);
    short left = (short)(be_read16(atari_mem + st_length_x_word + offset) + st_word(st_arrange_x_word));
    short top = baseline(st_word(st_cursor_row_word));
    return change_field_value(value, step, (long)st_address(atari_mem + length_descriptor), left, top, 0, 0, 0, 0, 0);
}

/* 0x10ED0C edit_note_length
   Changes the length of the note at the cursor by moving its release; a note without one gets a
   release first. Other field ids step the current length through the length field. */
void edit_note_length(short field_id, long length_ticks)
{
    if (decoded(st_flags_ptr) || !starts_note())
        return;
    uint32_t attack = st_cursor_value();
    long start = position();
    bool found = svc_1D() != 0;
    if (!found) {
        st_set_cursor(attack);
        duplicate_cursor_event();
        if (st_cursor_value() == attack)
            return;
    }
    st_put_long(st_cached_release_long, (long)st_cursor_value());
    bool deferred = field_id == defer_refresh;
    if (deferred || field_id == absolute_length)
        field_id = 0;
    else
        length_ticks = position() - start;

    signature_at_position(start);
    st_put_long(st_header_bar_long, st_long(st_bar_ticks_long));
    st_put_word(st_header_unit_word, st_word(st_signature_unit_word));
    long length = length_field(length_ticks, field_id);
    st_put_long(st_step_length_long, length);
    set_position(start + length);
    st_run_cursor(st_encode_callback);
    st_set_cursor(attack);
    set_decoded(st_preview_length_ptr, length < INT16_MAX ? (short)length : INT16_MAX);
    if (deferred)
        return;

    if ((short)svc_30(st_cell_pointer(st_object_events_ptr)) || !found) {
        set_decoded(st_end_notes_ptr, st_word(st_working_object_word));
        length_field(cursor_note_length(), 0);
        refresh_event_graphic();
        draw_list_rows_below();
        st_put_word(st_cached_word, 0);
    } else {
        refresh_event_graphic();
        refresh_matching_note_off(st_long(st_cached_release_long));
        notify_editors(length_changed);
    }
}

/* 0x110894 quantize_selected_event */
void quantize_selected_event(short use_header)
{
    open_object_in_editor(-1);
    st_run_cursor(st_decode_callback);
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return;
    if (use_header)
        quantize_cursor_to_header_grid();
    else
        quantize_cursor_to_single_tick();
    hide_mouse();
    st_run_cursor(st_decode_callback);
    if (!(svc_1E(st_cell_pointer(st_object_events_ptr)) & sort_flags)) {
        invert_event_column();
        draw_cursor_event_line();
        refresh_matching_note_off(st_long(st_cached_release_long));
        refresh_event_graphic();
        invert_event_column();
        notify_editors(position_changed);
    } else {
        redraw_editor();
        st_run_cursor(st_decode_callback);
    }
    editor_cursor_down();
}
