/* SoftLink delivers editor requests through a shared command word and
   a separate block containing the tick and signature arguments. */
#include "song_panel.h"

/* request_offset: command word in the link state block; beats/unit_argument: byte offsets in the
   argument block. preview_mode, reload_mode: refresh_working_object_in_editor modes.
   deleted_signature: word written over the head of a removed signature change. */
enum {
    request_offset = 2, beats_argument = 6, unit_argument = 10,
    preview_mode = 0x80, reload_mode = 0x45, deleted_signature = 0x7f00
};

enum link_command {
    link_move_to_tick = 1,
    link_select_tick = 2,
    link_reload_object = 5,
    link_scroll_to_tick = 6,
    link_add_text = 9,
    link_set_signature = 10,
    link_replace_signature = 11,
    link_remove_signature = 12,
    link_alternate_signature = 13,
    link_refresh_signature = 14,
    link_reserved_request = 15
};

static long link_tick(void)
{
    return (long)be_read32(st_cell_pointer(st_link_offset_ptr));
}

static void insert_link_signature(bool alternate)
{
    if (configure_softlink_position_display()) {
        unsigned char *request = st_cell_pointer(st_link_offset_ptr);
        short beats = (short)be_read16(request + beats_argument);
        short unit = (short)be_read16(request + unit_argument);
        if (alternate)
            insert_signature_change(link_tick(), -1, beats, unit);
        else
            insert_signature_change(link_tick(), beats, unit, 0);
    }
    if (!alternate) {
        select_editor_screen(1);
        draw_position_fields();
        hide_mouse();
        draw_main_field_value(st_word(st_signature_numerator_word), 1, beats_item, 0);
        draw_main_field_value(st_word(st_signature_unit_word), unit_format, unit_item, 0);
        select_editor_screen(0);
    }
    redraw_editor();
}

/* 0x1106F0 handle_softlink_command
   Follows a change of the previewed object, then runs the pending SoftLink request. */
void handle_softlink_command(void)
{
    short preview = decoded(st_preview_object_ptr);
    bool changed = preview != st_word(st_working_object_word);
    if (changed) {
        refresh_working_object_in_editor(preview, preview_mode);
        if (st_word(st_hyper_enabled_word))
            redraw_list_editor();
    }

    unsigned request = be_read16(st_cell_pointer(st_link_state_ptr) + request_offset);
    switch (request) {
    case link_move_to_tick:
        goto_event_position(link_tick(), 0);
        break;
    case link_select_tick:
    case link_reload_object:
        if (request == link_reload_object)
            refresh_working_object_in_editor(st_word(st_working_object_word), reload_mode);
        goto_event_position(link_tick(), 1);
        break;
    case link_scroll_to_tick:
        goto_event_position(link_tick(), 3);
        break;
    case link_add_text:
        goto_event_position(link_tick(), 0);
        insert_text_event();
        break;
    case link_set_signature:
    case link_replace_signature:
    case link_alternate_signature:
        insert_link_signature(request == link_alternate_signature);
        break;
    case link_remove_signature:
        if (configure_softlink_position_display() && find_signature_event_at_tick(link_tick())) {
            be_write16(st_cell_pointer(st_signature_ptr), deleted_signature);
            update_signature_object(0);
        }
        redraw_editor();
        break;
    case link_refresh_signature:
        update_signature_object(0);
        redraw_editor();
        break;
    case link_reserved_request:
        unused_softlink_hook();
        break;
    default:
        if (changed)
            draw_editor_view(0);
    }
}
