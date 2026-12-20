/* Extract a track stored inside an event list, or separate a melodic line
   from overlapping notes. Both commands assemble their result in object 1. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    record_object = 1,
    first_track = 16,           /* objects 16..0x64f are the tracks of patterns 0-99 */
    last_track = 0x64f,
    header_size = 44,
    channel_byte = record_size - 1,
    low_nibble = 0xf,
    header_records = (header_size + record_size - 1) / record_size,
    name_offset = 22,
    name_length = 8,
    ghost_field = 20,
    track_marker = 0x45,        /* note number of the status-0 event that starts an embedded track */
    editing = 0x100,            /* st_relocate_ptr values during and after an edit */
    edit_finished = 0xb00,
    descending = 3,             /* third button of the line prompt; button 1 cancels */
    invalid_track = -2
};

static char *track_name(short object)
{
    return (char *)st_pointer((uint32_t)svc_15(name_offset, object));
}

/* 0x10B6EC keep_recording */
short keep_recording(short destination)
{
    set_decoded(st_relocate_ptr, editing);
    short result = (short)svc_0B(destination);
    set_decoded(st_relocate_ptr, edit_finished);
    return result;
}

static bool matches_event(short status, short note)
{
    return !decoded(st_flags_ptr) && decoded(st_status_ptr) == status && decoded(st_note_ptr) == note;
}

/* 0x10B962 seek_event_by_status_and_note */
short seek_event_by_status_and_note(short event_status, short note_number)
{
    while (!matches_event(event_status, note_number)) {
        if (next_event())
            return 0;
    }
    return 1;
}

static void unpack_header(char *name)
{
    const unsigned char *packed = st_pointer(st_cursor_value());
    unsigned char *header = st_pointer((uint32_t)svc_15(0, record_object));
    for (int index = 0; index < header_size; ++index)
        header[index] = packed[index];
    track_parameter_set(2, record_object, header_size);
    header[name_offset + name_length] = 0;
    pc_strcpy(name, track_name(record_object));
}

/* 0x10B73E extract_embedded_track
   The embedded track starts with a marker event whose velocity gives the track
   number in the pattern (destination -1), then records holding the packed object
   header, then its events up to the next marker. All of it is removed from the
   source and the events are moved into the destination. Returns the destination,
   its negative when it is occupied, or invalid_track. */
short extract_embedded_track(short source, short destination)
{
    if (check_edit_allowed())
        return 0;
    set_decoded(st_move_depth_ptr, 1);
    renew_song_and_wait_for_header(0, 0);
    if (object_edit_phase(1, 0, source))
        return invalid_track;
    st_put_word(st_skip_extensions_word, 0);
    if (!seek_event_by_status_and_note(0, track_marker))
        return invalid_track;

    if (destination == -1)
        destination = (short)(first_pattern_object(st_word(st_selected_pattern_word)) + decoded(st_velocity_ptr));
    svc_23();
    /* The original accepts one extra object here, beyond the last regular track. */
    if (next_event() || destination < first_track || destination > last_track + 1)
        return invalid_track;
    if (object_has_data(destination))
        return (short)-destination;
    svc_23();
    if (next_event())
        return invalid_track;

    char name[name_length + 1];
    unpack_header(name);
    bool at_end = false;
    for (int index = 0; index < header_records; ++index) {
        svc_23();
        at_end = next_event() != 0;
        if (at_end && index + 1 != header_records)
            return invalid_track;
    }
    bool header_only = at_end;
    while (!at_end && !matches_event(0, track_marker)) {
        svc_2B();
        svc_23();
        at_end = next_event() != 0;
    }
    if (header_only || keep_recording(destination)) {
        short action = copy_object_header(record_object, 0);
        renew_song_and_wait_for_header(action, 0);
        new_track(destination);
        track_parameter_set(ghost_field, 0, 0);
    }
    if (object_has_data(destination))
        pc_strcpy(track_name(destination), name);
    object_edit_phase(2, 0, source);
    return destination;
}

/* 0x12A9F2 next_free_object */
short next_free_object(short first)
{
    for (short object = first; object <= last_track; ++object) {
        if (!object_has_data(object))
            return object;
    }
    return first;
}

/* 0x113678 count_events */
long count_events(void)
{
    uint32_t first = (uint32_t)st_long(st_object_events_ptr);
    uint32_t cursor = first;
    /* Count continuation records too, even if their payload contains the end tick. */
    for (;;) {
        uint32_t head = be_read32(st_pointer(cursor));
        if ((int32_t)head >= 0 && (head & tick_mask) == tick_mask)
            break;
        cursor += record_size;
    }
    st_put_long(st_editor_end_long, (long)cursor);
    long count = (long)((cursor - first) / record_size);
    st_put_long(st_edited_count_long, count);
    return count;
}

/* 0x10D492 compact_and_count */
long compact_and_count(short object)
{
    set_decoded(st_relocate_ptr, editing);
    long result = svc_22(object);
    set_decoded(st_relocate_ptr, result > 0 ? edit_finished : 0);
    if (result > 0)
        count_events();
    return result;
}

/* 0x10D4D0 compact_object_marked */
void compact_object_marked(short object)
{
    if (svc_22(object) > 0)
        set_decoded(st_relocate_ptr, edit_finished);
}

/* svc_1D leaves the release decoded. An attack exactly at the release
   belongs to the next phrase. In channel mode only channel 1 competes. */
static bool overlaps(uint32_t attack, long tick, bool channel_mode)
{
    if (!svc_1D())
        return false;
    unsigned char *next = st_pointer(attack) + record_size;
    for (;;) {
        long other = find_note_on_after(tick - 1, next);
        if (!other || other >= position())
            return false;
        unsigned char *found = st_cell_pointer(st_found_event_ptr);
        if (!channel_mode || !(found[channel_byte] & low_nibble))
            return true;
        next = found + record_size;
    }
}

/* For each note that overlaps a later one, either move it to output_channel or
   (channel 0) write it to the record buffer and delete it from the source, so
   the remaining notes form a single line. Returns 0 when a note changed channel. */
static short extract_overlaps(short output_channel)
{
    long earliest = -1;
    short unchanged = 1;
    do {
        if (!starts_note() || position() < earliest)
            continue;
        uint32_t attack = st_cursor_value();
        earliest = position();
        if ((!output_channel || decoded(st_status_ptr) == note_on) && overlaps(attack, earliest, output_channel != 0)) {
            decode_at(attack);
            if (output_channel) {
                set_note_channel((short)(output_channel - 1));
                earliest = position();
                unchanged = 0;
            } else {
                set_note_length();
                earliest = position();
                delete_note_and_off();
            }
        }
        st_set_cursor(attack);
    } while (!next_event());
    return unchanged;
}

/* 0x12AA92 extract_lines
   Mode is the line prompt button: 2 sorts notes at one tick ascending, 3
   descending, before the scan. The overlaps go to the next free track, or to
   output_channel within the source. */
short extract_lines(short source, short mode, short output_channel)
{
    if (mode <= 1)
        return 1;
    short destination = next_free_object(source);
    if (object_edit_phase(1, 0, source))
        return 1;

    short saved_order = decoded(st_sort_descending_ptr);
    set_decoded(st_sort_descending_ptr, mode == descending);
    svc_1E(st_cell_pointer(st_object_events_ptr));
    decode_at((uint32_t)st_long(st_object_events_ptr));
    refresh_record_header();
    set_decoded(st_move_depth_ptr, 1);
    reset_note_length_limits();
    short result = extract_overlaps(output_channel);
    set_decoded(st_sort_descending_ptr, saved_order);
    svc_1E(st_cell_pointer(st_object_events_ptr));

    if (output_channel) {
        object_edit_phase(2, 0, source);
        return result;
    }
    result = (short)svc_0B(destination);
    if (!result) {
        copy_object_header(source, destination);
        const char *name = track_name(source);
        pc_strcpy(track_name(destination), name);
        set_track_name_tag(destination, atari_mem + st_line_tag_text);
        st_put_word(st_redraw_tracks_word, 1);
    }
    set_decoded(st_move_depth_ptr, 0);
    compact_object_marked(source);
    object_edit_phase(2, 0, source);
    if (!result)
        reapply_track_loop_length(destination);
    return result;
}

/* 0x12AA5E extract_lines_command */
void extract_lines_command(short source)
{
    short mode = alert_from_text(3, atari_mem + st_line_prompt_byte);
    if (mode > 1) {
        open_object_in_editor(source);
        extract_lines(source, mode, 0);
    }
}
