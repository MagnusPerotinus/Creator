/* The Copy dialog shares one field table across track, segment,
   pattern and arrangement copies. The table start and length vary. */
#include "song_panel.h"

/* copy_dialog: resource tree number; the *_item values are its objects.
   keyboard_accept: field page result for the Return key.
   *_fields: field counts per mode; pattern_start, arrange_start: first field used.
   dialog_x, dialog_y: offset of the dialog from the work area. */
enum {
    whole_track = 0, track_segment = 1, pattern_segment = 2, arrangement_segment = 3,
    copy_dialog = 10, range_item = 13, pattern_item_id = 28, arrange_item_id = 47,
    tracks_item = 7, destination_item = 12, accept_item = 27, keyboard_accept = -99,
    track_fields = 4, segment_fields = 9, pattern_fields = 23, arrange_fields = 5,
    pattern_start = 2, arrange_start = 4, dialog_x = 384, dialog_y = 3
};

struct copy_request {
    short source, target, pattern, row, channels;
    long start, end, destination;
};

/* Show the dialog objects that belong to the copy mode and run it. Returns
   true when the user accepted. */
static bool ask_copy_mode(void *tree, short mode, bool initial)
{
    object_hide(range_item, tree);
    object_hide(pattern_item_id, tree);
    object_hide(arrange_item_id, tree);
    object_unhide(tracks_item, tree);
    object_unhide(destination_item, tree);
    short count = 0;
    int first = 0;
    switch (mode) {
    case whole_track:
        count = track_fields;
        break;
    case track_segment:
        count = segment_fields;
        object_unhide(range_item, tree);
        break;
    case pattern_segment:
        count = pattern_fields;
        first = pattern_start;
        object_unhide(pattern_item_id, tree);
        object_unhide(range_item, tree);
        object_hide(tracks_item, tree);
        object_unhide(destination_item, tree);
        break;
    case arrangement_segment:
        count = arrange_fields;
        first = arrange_start;
        st_put_long(st_tick_offset_long, 0);
        object_unhide(arrange_item_id, tree);
        object_unhide(range_item, tree);
        break;
    default:
        return false;
    }
    if (initial && (mode == track_segment || mode == pattern_segment))
        check_cartridge_hardware();
    void *fields = atari_mem + st_segment_fields_words + first * field_stride;
    short choice = run_dialog_at(copy_dialog, 0, 0, fields, atari_mem + st_copy_source_word,
                                 (short)(st_word(st_work_x_word) + dialog_x), (short)(st_word(st_work_y_word) + dialog_y), count);
    return choice == keyboard_accept || choice == accept_item;
}

static struct copy_request read_request(short mode)
{
    if (mode == pattern_segment) {
        st_put_word(st_copy_target_track_word, 1);
        st_put_word(st_copy_source_word, 1);
    }
    struct copy_request request;
    request.source = object_number((short)(st_word(st_copy_source_word) - 1), st_word(st_source_pattern_word));
    request.target = object_number((short)(st_word(st_copy_target_track_word) - 1), st_word(st_copy_target_pattern_word));
    request.pattern = st_word(st_copy_target_pattern_word);
    request.row = (short)(st_word(st_copy_target_track_word) - 1);
    request.channels = st_word(st_segment_channels_word);
    request.start = st_long(st_copy_start_long);
    request.end = st_long(st_copy_end_long);
    request.destination = st_long(st_segment_target_long);
    return request;
}

static void copy_range(const struct copy_request *request, short from, short target)
{
    segment_copy(from, target, request->start + first_bar, request->end + first_bar, request->destination + first_bar,
                 st_word(st_segment_repeats_word), st_word(st_segment_option_word));
}

static void perform_copy(const struct copy_request *request, short mode)
{
    short source = request->source;
    short target = request->target;
    if (mode == whole_track) {
        if (source == target)
            alert_from_text(1, atari_mem + st_self_copy_key_byte);
        else
            copy_track_command(source, target);
        return;
    }
    /* A copy within one track whose target lies less than a segment length
       before or inside the source range asks for confirmation (button 2). */
    long earliest = (long)(2u * (uint32_t)request->start - (uint32_t)request->end);
    if (source == target && earliest <= request->destination && request->destination < request->end
        && alert_from_text(1, atari_mem + st_overlap_key_byte) != 2)
        return;
    if (mode == pattern_segment) {
        for (short row = 0; row < tracks_per_pattern; ++row, ++source, ++target) {
            /* A set channel bit excludes that row. */
            if (!test_channel_mask_bit(row, request->channels) && object_has_data(source))
                copy_range(request, source, target);
        }
    } else if (mode == arrangement_segment) {
        copy_range(request, arrange_object, arrange_object);
    } else {
        copy_range(request, source, target);
    }
}

static void refresh_destination(const struct copy_request *request, short mode)
{
    if (st_word(st_editor_open_word)) {
        st_put_word(st_redraw_tracks_word, 1);
        refresh_working_object_in_editor(st_word(st_working_object_word), 0);
        seek_event_position(request->destination + first_bar, st_cell_pointer(st_object_events_ptr));
    } else if (mode == arrangement_segment) {
        st_put_long(st_object_events_ptr, svc_15(object_header, arrange_object));
        st_set_cursor((uint32_t)st_long(st_object_events_ptr));
        redraw_editor();
        st_put_word(st_screen_flags_word, 0);
    } else {
        st_put_word(st_selected_pattern_word, 0);
        st_put_word(st_redraw_depth_word, 1);
        change_pattern(request->pattern);
        redraw_track_list_rows(request->row);
    }
}

/* 0x107CDC segment_copy_command */
void segment_copy_command(short mode)
{
    if (decoded(st_external_sync_ptr) || decoded(st_recording_ptr))
        return;
    renew_song_and_wait_for_header(mode, 0);
    if (check_edit_allowed())
        return;
    void *tree = get_tree_address(copy_dialog);
    st_put_word(st_copy_source_word, current_track_number());
    st_put_word(st_copy_target_track_word, st_word(st_copy_source_word));
    st_put_word(st_source_pattern_word, current_pattern_number());
    st_put_word(st_segment_option_word, 0);
    st_put_word(st_copy_target_pattern_word, st_word(st_source_pattern_word));
    bool first = true;
    while (ask_copy_mode(tree, mode, first)) {
        first = false;
        struct copy_request request = read_request(mode);
        perform_copy(&request, mode);
        refresh_destination(&request, mode);
        if (st_word(st_editor_open_word) || mode > track_segment)
            break;
    }
}
