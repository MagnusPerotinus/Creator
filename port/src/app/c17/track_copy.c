/* Whole tracks and segments are assembled in object 1, the loader's
   record buffer. Committing it moves the old destination to object 2. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    record_object = 1,
    undo_object = 2,
    name_object = 3,
    name_offset = 22,
    last_name_byte = 7,
    header_size = 44,
    ghost_field = 20,
    current_object = 0x24,      /* song header word: the selected object */
    renew_key = 0x72,           /* svc_0C code that recounts where the song's events end */
    renew_request = 0x500,      /* st_request_ptr value; the play routine clears it when done */
    request_timeout = 200000,
    editing = 0x100,            /* st_relocate_ptr values during and after an edit */
    edit_finished = 0xb00,
    buffer_request = 0x8000,    /* st_buffer_request_ptr: reset the record buffer */
    minimum_free = 400,         /* free bytes needed above the events, per operation */
    empty_copy_reserve = 601,
    undo_reserve = 800,
    merge_reserve = 4000,
    large_segment = 20000,      /* segment size in bytes that asks before committing */
    normalize_first = 1,        /* merge_tracks options */
    remove_source = 0x80,
    swap_button = 2,            /* buttons of the "destination occupied" alert */
    merge_button = 3,
    tracks_per_pattern = 16,
    first_row = 0x40            /* added to a row, redraw_track_list_rows reselects it even if unchanged */
};

static unsigned char *object_at(short object, short offset)
{
    return st_pointer((uint32_t)svc_15(offset, object));
}

static void copy_name(short source, short destination)
{
    const char *name = (const char *)object_at(source, name_offset);
    pc_strcpy((char *)object_at(destination, name_offset), name);
}

/* 0x1240DC set_track_name_tag */
short set_track_name_tag(short object, void *tag)
{
    if (!object_has_data(object))
        return 0;
    char *name = (char *)object_at(object, name_offset);
    const char *label = tag;
    if (*name == '*')
        pc_strcpy(name, label);
    else if (label[1] == 'U')
        name[last_name_byte] = 'U';
    return (short)st_address(name);
}

static void request_header(void)
{
    set_decoded(st_request_ptr, renew_request);
    for (long remaining = request_timeout; remaining && decoded(st_request_ptr); --remaining) {
        /* The play routine clears the request. The ST wait is bounded. */
    }
}

/* 0x1159B2 renew_song_and_wait_for_header */
void renew_song_and_wait_for_header(short action, short argument)
{
    renew_song_and_refresh_cursor(action, argument, 0);
    request_header();
}

/* 0x1159DC refresh_record_header
   Renew the song with bit 0 of the active track's velocity and loop fields
   cleared, then restore both fields. */
void refresh_record_header(void)
{
    enum { velocity_field = 6, loop_field = 18 };
    svc_0C(renew_key);
    short track = decoded(st_active_track_ptr);
    short pattern = decoded(st_active_pattern_ptr);
    short velocity = object_header_get(velocity_field, track, pattern);
    short loop = object_header_get(loop_field, track, pattern);
    object_header_set(velocity_field, track, pattern, (short)(velocity & ~1));
    object_header_set(loop_field, track, pattern, (short)(loop & ~1));
    request_header();
    object_header_set(velocity_field, track, pattern, velocity);
    object_header_set(loop_field, track, pattern, loop);
}

static long end_address(void)
{
    return (long)be_read32(st_cell_pointer(st_events_end_ptr));
}

static long free_bytes(void)
{
    return (long)(be_read32(st_cell_pointer(st_limit_ptr)) - (uint32_t)end_address());
}

static void finish_move(void)
{
    set_decoded(st_move_depth_ptr, 0);
    set_decoded(st_relocate_ptr, edit_finished);
}

/* The destination already holds events: refuse a ghost track, otherwise ask
   whether to merge into it or swap the two directory entries. */
static short occupied_destination(short source, short destination)
{
    if (track_parameter_get(ghost_field, destination)) {
        form_alert(1, (const char *)atari_mem + st_destination_ghost_text);
        return 0;
    }
    short button = alert_from_text(merge_button, atari_mem + st_occupied_copy_byte);
    if (button == merge_button)
        return merge_tracks(source, destination, normalize_first | remove_source);
    if (button != swap_button)
        return 0;

    swap_pattern_entries(source, destination);
    long selected = song_header_get(current_object);
    if (selected == source)
        song_header_set(current_object, destination);
    else if (selected == destination)
        song_header_set(current_object, source);
    set_decoded(st_relocate_ptr, edit_finished);
    return 1;
}

/* 0x10809A copy_track_command */
short copy_track_command(short source, short destination)
{
    if (!object_has_data(source)) {
        alert_from_text(1, atari_mem + st_missing_source_byte);
        return 0;
    }
    if (source != destination && object_has_data(destination))
        return occupied_destination(source, destination);

    show_busy_mouse();
    set_decoded(st_move_depth_ptr, 1);
    refresh_record_header();
    set_decoded(st_relocate_ptr, editing);
    bool failed = (short)svc_24(source) != 0;
    if (free_bytes() < minimum_free) {
        alert_from_text(1, atari_mem + st_copy_full_byte);
        failed = true;
    }
    if (!failed && svc_0B(destination)) {
        /* An empty source has no recorded events to commit. */
        if (free_bytes() < empty_copy_reserve)
            failed = true;
        else
            svc_17(destination);
    }
    if (!failed) {
        if (source == destination) {
            copy_object_header(undo_object, destination);
            copy_name(destination, name_object);
            copy_name(undo_object, destination);
            be_write32(st_cell_pointer(st_memory_end_ptr), (uint32_t)st_long(st_copy_limit_long));
        } else {
            copy_object_header(source, destination);
            copy_name(source, destination);
        }
    }
    finish_move();
    show_arrow_mouse();
    return failed ? -1 : 1;
}

/* 0x10914E copy_track_for_undo */
short copy_track_for_undo(short object)
{
    enum { format = 0x4e, field = 0x20, context_offset = 8, last_pattern = 98, status = 0x60 };
    short result = copy_track_command(object, object);
    if (free_bytes() < undo_reserve || result != 1)
        alert_from_text(1, atari_mem + st_undo_space_byte);
    if (result == 1) {
        long context = st_long(st_song_position_ptr) - context_offset;
        draw_main_field_value(*object_at(name_object, name_offset), format, field, context);
    }
    set_track_name_tag(undo_object, atari_mem + st_undo_text);
    unsigned char *limit = st_cell_pointer(st_memory_end_ptr);
    if (be_read32(limit) != UINT32_MAX) {
        be_write32(limit, UINT32_MAX);
        if (st_word(st_selected_pattern_word) < last_pattern)
            st_put_word(st_copy_status_word, status);
    }
    return result;
}

/* 0x1088CE merge_tracks */
short merge_tracks(short source, short destination, short options)
{
    if (!object_has_data(source)) {
        alert_from_text(1, atari_mem + st_merge_source_byte);
        return 0;
    }
    if (!object_has_data(destination)) {
        form_alert(1, (const char *)atari_mem + st_use_copy_text);
        return 0;
    }
    if (options & normalize_first) {
        normalize_track(source, destination);
        normalize_track(destination, source);
    }
    short mouse = show_busy_mouse();
    set_decoded(st_move_depth_ptr, 1);
    if (source != record_object) {
        renew_song_and_wait_for_header(mouse, 0);
        apply_loop_length_to_object(source, 0);
    }

    set_decoded(st_relocate_ptr, editing);
    long before = end_address();
    if (source != record_object)
        svc_24(source);
    svc_24(destination);
    long available = free_bytes();
    if (available < minimum_free) {
        finish_move();
        renew_song_and_refresh_cursor((short)available, 0, 0);
        alert_from_text(1, atari_mem + st_merge_full_byte);
        return 0;
    }
    if (end_address() - before > available - merge_reserve) {
        short choice = alert_from_text(2, atari_mem + st_merge_space_byte);
        if (choice != 2) {
            finish_move();
            renew_song_and_refresh_cursor(choice, 0, 0);
            return 0;
        }
    }

    show_busy_mouse();
    svc_0B(destination);
    unsigned char *events = object_at(destination, header_size);
    svc_2C(events, events);
    copy_object_header(undo_object, destination);
    set_decoded(st_move_depth_ptr, 0);
    copy_name(undo_object, destination);
    set_track_name_tag(destination, atari_mem + st_merged_text);
    if (source != undo_object && source != record_object) {
        if (options & remove_source)
            svc_28(source);
        else
            svc_19(source);
    }
    if (decoded(st_relocate_ptr))
        set_decoded(st_relocate_ptr, edit_finished);
    show_arrow_mouse();
    return 1;
}

/* 0x10880C merge_tracks_command
   Merge all tracks of the selected bank of sixteen, from the bottom up, into
   the first track that holds data. */
void merge_tracks_command(short confirm)
{
    if (check_edit_allowed() || (confirm && alert_from_text(1, atari_mem + st_confirm_merge_byte) != 1))
        return;
    short bank = st_word(st_selected_track_word) < tracks_per_pattern ? 0 : tracks_per_pattern;
    short last = (short)(bank + tracks_per_pattern - 1);
    short source = object_number(last, st_word(st_selected_pattern_word));
    short candidate = source;
    for (short row = last; row > bank; --row) {
        --candidate;
        redraw_track_list_rows((short)(first_row + row));
        if (!object_has_data(source))
            --source;
        else if (object_has_data(candidate)) {
            merge_tracks(source, candidate, normalize_first);
            source = candidate;
        }
    }
    short pattern = st_word(st_selected_pattern_word);
    st_put_word(st_selected_pattern_word, 0);
    st_put_word(st_redraw_depth_word, 1);
    change_pattern(pattern);
}

/* 0x1087AE for_events_in_range */
void for_events_in_range(long start, long end)
{
    if (start < 0 || end < start)
        return;
    st_run_cursor(st_decode_callback);
    while (position() < end) {
        if (position() >= start)
            mark_event_and_paired_off_deleted();
        if (check_panic_key())
            break;
    }
}

/* Replace mode: delete the record buffer's events in the range the copies will cover. */
static void clear_target_range(long target, short copies, long duration)
{
    uint32_t saved = st_cursor_value();
    st_set_cursor((uint32_t)svc_15(header_size, record_object));
    long limit = (long)((uint32_t)target + (uint32_t)pc_lmul(copies, duration));
    if (limit > tick_mask)
        limit = tick_mask - 1;
    for_events_in_range(target, limit);
    svc_22(record_object);
    decode_at(saved);
}

/* Emit notes in [start, end). set_note_length writes the release with
   its attack, including any extension records, and limits its duration. */
static bool append_segment(long start, long end, long shift)
{
    st_put_long(st_note_start_long, shift);
    do {
        if (decoded(st_flags_ptr))
            continue;
        long tick = position();
        if (tick >= end)
            break;
        if (tick >= start) {
            long moved = (long)((uint32_t)tick + (uint32_t)shift);
            if (moved < 0 || moved >= tick_mask)
                return false;
            set_position(moved);
            set_note_length();
        }
    } while (!next_event());
    decode_at((uint32_t)st_long(st_object_events_ptr));
    return true;
}

/* Move the record buffer into the destination; its previous contents become the undo track. */
static void commit_segment(short destination)
{
    if (svc_0B(destination))
        return;
    copy_name(undo_object, destination);
    copy_object_header(undo_object, destination);
    set_track_name_tag(destination, atari_mem + st_segment_text);
    set_track_name_tag(undo_object, atari_mem + st_undo_text);
    uint32_t saved = st_cursor_value();
    unsigned char *events = object_at(destination, header_size);
    svc_2C(events, events);
    decode_at(saved);
}

/* 0x10830E segment_copy */
void segment_copy(short source, short destination, long start, long end, long target, short copies, short replace)
{
    if (!object_has_data(source)) {
        alert_from_text(1, atari_mem + st_missing_source_byte);
        return;
    }
    if (!object_has_data(destination)) {
        svc_17(destination);
        copy_object_header(source, destination);
        copy_name(source, destination);
    }
    if (check_edit_allowed())
        return;

    set_decoded(st_move_depth_ptr, 1);
    renew_song_and_wait_for_header(0, 0);
    set_decoded(st_relocate_ptr, editing);
    if (object_edit_phase(1, 0, source)) {
        finish_move();
        return;
    }
    svc_24(destination);
    if (!check_edit_allowed()) {
        long duration = end - start;
        if (replace)
            clear_target_range(target, copies, duration);
        st_put_word(st_segment_copy_word, 0);
        st_put_long(st_note_end_long, duration);
        long shift = target - start;
        bool commit = true;
        for (;;) {
            if (copies <= 0) {
                if (end_address() - svc_15(header_size, record_object) > large_segment) {
                    commit = alert_from_text(2, atari_mem + st_large_segment_byte) == 2;
                    show_busy_mouse();
                }
                break;
            }
            if (!append_segment(start, end, shift) || check_edit_allowed())
                break;
            shift = (long)((uint32_t)shift + (uint32_t)duration);
            --copies;
        }
        if (commit)
            commit_segment(destination);
    }
    set_decoded(st_move_depth_ptr, 0);
    set_decoded(st_buffer_request_ptr, buffer_request);
    set_decoded(st_relocate_ptr, edit_finished);
    object_edit_phase(2, 0, source);
    reapply_track_loop_length(destination);
    open_object_in_editor(-2);
}
