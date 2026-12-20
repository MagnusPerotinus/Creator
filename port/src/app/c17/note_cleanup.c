/* Note repair works in two passes. Rebuild the track with explicit
   releases, then discard older duplicates within each status window. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    channel_mask = 15,
    paired_channels = 14,
    default_duration = 24,
    name_offset = 22,
    header_size = 44,
    undo_object = 2,
    moving = 0x100,
    relocated = 0xb00,
    mark_deleted = 0x7f00,
    duplicate_distance = 96,
    short_note_title = 0x129 * 2,   /* language key of the dialog title, inside the transform field table */
    minimum_length = 12,
    channel_byte = 5,
    first_scoped_type = 5,
    last_scoped_type = 6,
    fill_gaps = 2,
    trim_overlaps = 3
};

static short edit_target(void)
{
    return st_word(st_editor_open_word) == 1 ? st_word(st_working_object_word) : current_object_number();
}

/* 0x106A8C delete_short_notes */
void delete_short_notes(void)
{
    if (check_edit_allowed())
        return;
    void *title = find_text(atari_mem + st_transform_fields_words + short_note_title);
    short minimum = edit_note_length_dialog(title);
    if (minimum >= 0) {
        short object = edit_target();
        delete_short_notes_in_track(object, 0, minimum);
        set_track_name_tag(object, atari_mem + st_delete_short_text);
    }
}

/* 0x106AEE delete_double_notes_command */
void delete_double_notes_command(void)
{
    if (check_edit_allowed() || alert_from_text(2, atari_mem + st_double_prompt_byte) != 2)
        return;
    short object = edit_target();
    short channel = track_parameter_get(3, object);
    quantize_events(object, 1, 1, minimum_length);
    st_put_word(st_edit_interrupt_word, 0);
    delete_short_notes_in_track(object, channel, 1);
    st_put_word(st_edit_interrupt_word, 0);
    delete_double_events(object);
    st_put_word(st_redraw_tracks_word, 1);
    if (st_word(st_editor_open_word) == 1)
        redraw_editor();
}

/* A repeated attack closes the previous note one tick earlier. A
   dangling attack gets a short release before the end marker. */
static long release_tick(bool merge_channels)
{
    short pitch = decoded(st_note_ptr);
    int channel = decoded(st_status_ptr) & channel_mask;
    long fallback = position() + default_duration;
    while (!next_event()) {
        if (decoded(st_note_ptr) != pitch)
            continue;
        if (!merge_channels && (decoded(st_status_ptr) & channel_mask) != channel)
            continue;
        if (starts_note())
            return position() - 1;
        if (ends_note())
            return position();
    }
    return fallback >= tick_mask ? tick_mask - 1 : fallback;
}

static void copy_attack(bool merge_channels, long minimum)
{
    uint32_t attack = st_cursor_value();
    long end = release_tick(merge_channels);
    decode_at(attack);
    if (position() + minimum <= end) {
        svc_2B();
        append_event_extensions();
        set_position(end);
        set_decoded(st_velocity_ptr, 0);
        svc_2B();
    }
}

/* 0x106B8A delete_short_notes_in_track
   Copies the track into the record buffer, giving every note an explicit release and leaving out
   notes shorter than minimum and the old releases; svc_0B then makes the copy the track and the old
   events the Undo object 2. */
void delete_short_notes_in_track(short object, short merge_channels, long minimum)
{
    set_decoded(st_move_depth_ptr, 1);
    renew_song_and_wait_for_header(object, merge_channels);
    if (object_edit_phase(1, 0, object)) {
        set_decoded(st_move_depth_ptr, 0);
        return;
    }
    set_decoded(st_relocate_ptr, moving);
    do {
        if (decoded(st_flags_ptr) || ends_note())
            continue;
        if (starts_note()) {
            copy_attack(merge_channels != 0, minimum);
        } else {
            svc_2B();
            append_event_extensions();
        }
    } while (!next_event());

    if (!svc_0B(object)) {
        copy_object_header(undo_object, object);
        const char *name = (const char *)st_pointer((uint32_t)svc_15(name_offset, undo_object));
        pc_strcpy((char *)st_pointer((uint32_t)svc_15(name_offset, object)), name);
        set_track_name_tag(object, atari_mem + st_short_note_tag_byte);
        set_track_name_tag(undo_object, atari_mem + st_undo_text);
    }
    svc_1E(st_pointer((uint32_t)svc_15(header_size, object)));
    set_decoded(st_move_depth_ptr, 0);
    set_decoded(st_relocate_ptr, relocated);
    object_edit_phase(2, 0, object);
    open_object_in_editor(-2);
}

/* 0x12C5C6 seek_event_position */
short seek_event_position(long tick, void *event)
{
    decode_at(st_address(first_at_or_after(tick, event)));
    return (short)(position() < tick_mask);
}

/* Marks earlier events of the same status within that status's duplicate window (ticks) as deleted,
   so the later event survives. The per-status mode says what else must match: 0 the channel; 1 the
   channel and the first byte (note, controller); 2 is for pseudo events: types 5 and 6 as mode 1,
   type 1 by first byte on any channel, other types never; 3 the first byte and the channel pair. */
static void mark_previous(unsigned char *first, unsigned char *event)
{
    int status = event[1] & status_mask;
    int window = (int8_t)atari_mem[st_duplicate_window_byte + (status >> 4)];
    if (!window || event[0] >= continuation)
        return;
    int mode = (int8_t)atari_mem[st_duplicate_mode_byte + (status >> 4)];
    if (mode == 2) {
        if (event[0] == first_scoped_type || event[0] == last_scoped_type)
            mode = 1;
        else if (event[0] != 1)
            return;
    }
    int mask = mode < 2 ? channel_mask : mode == 2 ? 0 : paired_channels;
    int channel = mode > 3 ? 0 : event[channel_byte] & mask;
    long earliest = (long)(be_read32(event) & tick_mask) - window;
    for (unsigned char *cursor = event; cursor > first; ) {
        cursor -= record_size;
        if ((long)(be_read32(cursor) & tick_mask) <= earliest)
            break;
        if ((cursor[1] & status_mask) == status && (cursor[channel_byte] & mask) == channel
            && (!mode || cursor[0] == event[0]) && cursor[0] < continuation)
            be_write16(cursor, mark_deleted);
    }
}

/* 0x10A6B2 delete_double_events
   Walks the track backwards marking duplicates, then compacts it. With the duplicate option the note
   on and note off windows are set to 96 ticks first. */
void delete_double_events(short object)
{
    if (object_edit_phase(1, 0, object))
        return;
    unsigned char *first = st_pointer(st_cursor_value());
    seek_event_position(tick_mask, first);
    if (st_word(st_duplicate_option_word)) {
        atari_mem[st_duplicate_on_byte] = duplicate_distance;
        atari_mem[st_duplicate_off_byte] = duplicate_distance;
    }
    unsigned char *end = st_pointer(st_cursor_value());
    while (end - first > record_size) {
        end -= record_size;
        mark_previous(first, end);
    }
    if (svc_22(object) > 0)
        set_decoded(st_relocate_ptr, relocated);
    object_edit_phase(2, 0, object);
}

/* 0x12A8D2 correct_note_lengths
   Legato (fill_gaps) extends each note to just before the next note on; Overlap (trim_overlaps)
   shortens notes that reach the next one, and asks once whether chord notes at the same tick are
   deleted (button 2). */
void correct_note_lengths(short object_index, short mode)
{
    open_object_in_editor(object_index);
    if (object_edit_phase(1, 0, object_index))
        return;
    long previous = -1;
    short choice = 0;
    do {
        if (!starts_note())
            continue;
        if (mode == trim_overlaps && previous == position()) {
            if (!choice)
                choice = alert_from_text(1, atari_mem + st_chord_prompt_byte);
            if (choice == 2) {
                svc_23();
                continue;
            }
        }
        uint32_t saved = st_cursor_value();
        previous = position();
        if (svc_1D()) {
            long next = find_note_on_after(previous, st_pointer(saved + record_size));
            if (next && ((mode == fill_gaps && position() < next)
                         || (mode == trim_overlaps && next <= position()))) {
                set_position(next - 1);
                st_run_cursor(st_encode_callback);
            }
        }
        st_set_cursor(saved);
    } while (!next_event());
    svc_1E(st_cell_pointer(st_object_events_ptr));
    if (choice == 2)
        compact_object_marked(object_index);
    object_edit_phase(2, 0, object_index);
}
