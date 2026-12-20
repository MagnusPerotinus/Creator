/* Ghost tracks have their own settings and refer to a source object by
   number. Only links within a copied pattern follow the destination. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "st_memory.h"
#include <stdbool.h>

enum {
    channel_field = 3,
    ghost_field = 20,
    track_name = 22,
    header_size = 44,
    settings_object = 7,
    names_offset = 0x100,
    name_length = 8,
    tracks_per_pattern = 16,
    last_object = 0x64f,
    relocate_once = 0x100,
    relocate_default = 0xb00,
    field_size = 14,
    channel_control = 0x7b,
    grid_control = 0x7c,
    groove_control = 0x7d,
    loop_control = 0x81,
    ghost_control = 0x85,
    matching_channels = 1,
    all_channels = 2,
    whole_song = 3
};

/* 0x11CA2E first_pattern_object */
short first_pattern_object(short pattern_index)
{
    return object_number(0, pattern_index);
}

/* 0x11CA52 current_object_number */
short current_object_number(void)
{
    return object_number(st_word(st_selected_track_word), st_word(st_selected_pattern_word));
}

/* 0x11F9B4 pattern_name_address */
void *pattern_name_address(short pattern_index)
{
    unsigned char *settings = st_pointer((uint32_t)svc_15(header_size, settings_object));
    return settings + names_offset + (short)(pattern_index * name_length);
}

static void name_object(short object, enum st_cell text)
{
    char *destination = (char *)st_pointer((uint32_t)svc_15(track_name, object));
    pc_strcpy(destination, (const char *)atari_mem + text);
}

/* 0x108AD6 new_track */
short new_track(short object)
{
    if (object_has_data(object))
        return 0;
    be_write16(st_cell_pointer(st_relocate_ptr), relocate_once);
    svc_17(object);
    be_write16(st_cell_pointer(st_relocate_ptr), relocate_default);
    copy_object_header(0, object);
    name_object(object, st_new_name_text);
    refresh_object_and_redraw();
    return 1;
}

/* 0x109876 new_ghost_track */
short new_ghost_track(short object, short create)
{
    if (!create || !new_track(object))
        return 0;
    /* The field editor writes the chosen source after creating the row. */
    name_object(object, st_ghost_name_text);
    return 1;
}

/* 0x122D3A prepare_track_header_copy */
void prepare_track_header_copy(void)
{
    /* Object one is the staging header. Never turn the empty template
       into a ghost just because the selected track is linked. */
    copy_object_header(current_object_number(), 1);
    track_parameter_set(ghost_field, 1, 0);
    track_parameter_set(0, 1, 0);
    copy_object_header(1, 0);
}

/* 0x11FFFE apply_parameter_to_tracks */
void apply_parameter_to_tracks(short scope, short previous, short value, short field, short first, short count)
{
    int offset = field * field_size;
    short control = (short)be_read16(atari_mem + st_field_table_word + offset);
    if ((value == previous && control != groove_control) || scope < matching_channels || scope > whole_song)
        return;

    if (scope == whole_song) {
        scope = matching_channels;
        first = first_pattern_object(1);
        count = (short)(last_object + 1 - first);
    }
    short parameter = (short)be_read16(atari_mem + st_field_offsets_word + offset);
    short channel = control == channel_control ? previous : track_parameter_get(channel_field, current_object_number());
    /* Never propagate a ghost link through a multi-track edit. */
    for (short index = 0; index < count && control != ghost_control; ++index) {
        short target = (short)(first + index);
        if (scope != all_channels && track_parameter_get(channel_field, target) != channel)
            continue;
        track_parameter_set(parameter, target, value);
        switch (control) {
        case grid_control: set_track_quantize(target, previous, value); break;
        case groove_control: apply_track_quantize(target, value, 0, 0); break;
        case loop_control: apply_loop_length_to_object(target, value); break;
        default: break;
        }
    }
    be_write16(st_cell_pointer(st_relocate_ptr), relocate_default);
}

static void copy_linked_row(short source, short destination, short first)
{
    copy_track_command(source, destination);
    short link = track_parameter_get(ghost_field, destination);
    if (link && link >= first && link < first + tracks_per_pattern)
        track_parameter_set(ghost_field, destination, (short)(link + destination - source));
}

/* 0x107B1A copy_track_to_command */
void copy_track_to_command(short action, short argument)
{
    enum { dialog = 13, accept = 10, confirm = -99, row_base = 0x40 };
    renew_song_and_wait_for_header(action, argument);
    if (check_edit_allowed())
        return;

    /* Keep the original frame size and the two big-endian pattern words. */
    enum { frame_size = 28, fields_offset = 20, dialog_x = 390, dialog_y = 5 };
    unsigned char fields[frame_size] = {0};
    short selected = st_word(st_selected_pattern_word);
    be_write16(fields, (uint16_t)selected);
    be_write16(fields + 2, (uint16_t)selected);
    short result = run_dialog_at(dialog, 0, 0, atari_mem + st_pattern_dialog_words + fields_offset, fields,
                                 (short)(st_word(st_work_x_word) + dialog_x),
                                 (short)(st_word(st_work_y_word) + dialog_y), 2);
    if (result != confirm && result != accept)
        return;
    short from = (short)be_read16(fields);
    short destination_pattern = (short)be_read16(fields + 2);
    short first = first_pattern_object(from);
    short target = first_pattern_object(destination_pattern);
    if (first == target) {
        alert_from_text(1, atari_mem + st_same_pattern_byte);
        return;
    }

    copy_bytes(name_length, pattern_name_address(destination_pattern), pattern_name_address(from));
    copy_saved_screen_area();
    st_put_word(st_selected_pattern_word, 0);
    st_put_word(st_redraw_depth_word, 1);
    change_pattern(destination_pattern);
    for (short row = 0; row <= st_word(st_last_row_word); ++row) {
        short source = (short)(first + row);
        short destination = (short)(target + row);
        if (source > last_object || destination > last_object)
            break;
        bool occupied = object_has_data(source) && object_has_data(destination);
        if (!occupied && object_has_data(source))
            copy_linked_row(source, destination, first);
        redraw_track_list_rows((short)(row_base + row));
        if (occupied && alert_from_text(1, atari_mem + st_occupied_track_byte) != 1)
            break;
    }
}
