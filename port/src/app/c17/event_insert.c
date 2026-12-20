/* The editor works on six-byte song records. The loader owns allocation,
   relocation, packing and the stable ordering of a newly inserted pair. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"
#include <string.h>

enum {
    pseudo_slot = 8,           /* st_defaults_long slot of pseudo events; 0x80-0xF0 use slots 0-7 */
    default_slots = 10,
    status_step = 16,
    channel_mask = 15,
    max_channel = 16,
    /* Pseudo event numbers 5-12 hold a plain value; the others store it in an extension */
    first_channel_event = 5,
    last_short_event = 12,
    default_step = 192,        /* one quarter note in ticks */
    event_removed = 17,        /* notify_editors change code */
    tracks_per_pattern = 16,
    object_directory = 0x400,  /* song header: table of object offsets (long each) */
    ghost_field = 20,          /* track parameter number */
    name_offset = 22,          /* object header: track name */
    flags_offset = 37,         /* object header byte masked before the undo copy */
    retained_flags = 0x9f,     /* bits of that byte that survive saving the track for undo */
    /* Values for the loader's relocate word around svc_19 */
    editing = 0x100,
    edit_finished = 0xb00,
    marker_index = 8,
    preview_offset = 0x4c,
    preview_pitch = 16,
    preview_velocity = 29,
    preview_scale = 16,
    meter_updates = 400,       /* meter redraws while the preview note sounds */
    first_bar = 0x1e00,        /* song position of bar 1 */
    last_tick = 0xffff0,
    pseudo = 0x70,
    system_event = 0xf0,
    /* insert_event options */
    redraw_after = 1,
    keep_fields = 2,           /* insert the decoded event as it is, without the status defaults */
    preview_records = 17,      /* events of the preview track (st_default_*_word tables) */
    preview_bytes = 20 * record_size
};

/* 0x10FE9A event_type_defaults */
/* Each status keeps the last edited event as the default for new ones: save = 0 loads the defaults into
   the decoded event, otherwise the decoded event is stored (not extensions, not note-on releases). */
void event_type_defaults(short save)
{
    short status = decoded(st_status_ptr);
    int slot = status == pseudo ? pseudo_slot : (short)(status - note_off) / status_step;
    if (slot < 0 || slot >= default_slots)
        return;

    unsigned char *defaults = atari_mem + st_defaults_long + slot * record_size;
    unsigned char *fields = st_cell_pointer(st_status_ptr);
    if (!save) {
        set_decoded(st_flags_ptr, 0);
        set_decoded(st_port_ptr, neutral_port);
        memcpy(fields, defaults, record_size);
    } else if (!decoded(st_flags_ptr) && (slot != 1 || decoded(st_velocity_ptr))) {
        memcpy(defaults, fields, record_size);
    }
}

/* 0x10FF70 insert_event_after */
void insert_event_after(short status)
{
    insert_event(status, redraw_after);
}

/* 0x10FF7A insert_event */
short insert_event(short status, short options)
{
    if (check_edit_allowed())
        return 1;
    open_object_in_editor(-1);
    bool after_system = (position() < tick_mask || decoded(st_flags_ptr))
                        && (decoded(st_status_ptr) & status_mask) == system_event;
    if (!decoded(st_flags_ptr)) {
        if (options & keep_fields) {
            status = decoded(st_status_ptr);
        } else {
            set_decoded(st_status_ptr, status);
            event_type_defaults(0);
        }
        clamp_event_position();
        set_decoded(st_port_ptr, neutral_port);
    }
    if (position() >= last_tick)
        set_position(first_bar);

    hide_mouse();
    int type = status & status_mask;
    uint32_t original = st_cursor_value();
    if (!decoded(st_flags_ptr) && type == system_event && after_system) {
        /* Two successive system events start another block of six bytes. */
        set_decoded(st_flags_ptr, record_size);
        memset(st_cell_pointer(st_status_ptr), 0, record_size * 2);
        st_set_cursor(original + record_size);
    }

    /* A note on gets its release (note on, velocity 0) one step length later. */
    bool pair = type == note_on && decoded(st_velocity_ptr);
    int count = pair ? 2 : 1;
    uint32_t address = st_cursor_value();
    unsigned char *event = st_pointer(address);
    if (svc_21(event, event + count * record_size)) {
        decode_at(original);
        restore_mouse_shape(0);
        return 1;
    }
    adjust_editor_event_counts(count);
    st_set_cursor(address);
    if (pair || !decoded(st_flags_ptr)) {
        set_decoded(st_status_ptr, type | (decoded(st_status_ptr) & channel_mask));
        clamp_event_position();
        st_run_cursor(st_encode_callback);
        st_put_long(st_cursor_tick_long, position());
        if (pair) {
            set_position(position() + st_long(st_step_length_long));
            st_set_cursor(address + record_size);
            set_decoded(st_velocity_ptr, 0);
            clamp_event_position();
            st_run_cursor(st_encode_callback);
        }
    } else {
        st_run_cursor(st_encode_callback);
    }
    st_set_cursor(address);
    svc_1E(st_cell_pointer(st_object_events_ptr));
    if (options & redraw_after)
        redraw_editor();
    return 0;
}

/* 0x10D8EC insert_step_note */
short insert_step_note(long tick, short status, short note, short velocity)
{
    st_run_cursor(st_decode_callback);
    if (decoded(st_flags_ptr))
        return 0;
    set_decoded(st_status_ptr, status);
    set_decoded(st_note_ptr, note);
    set_decoded(st_velocity_ptr, velocity);
    if (!starts_note())
        return 0;

    event_type_defaults(1);
    st_run_cursor(st_decode_callback);
    set_position(decoded(st_run_ptr) ? tick : st_long(st_cursor_tick_long));
    short row = st_word(st_cursor_row_word);
    if (row < st_word(st_half_rows_word))
        st_put_word(st_cursor_row_word, row + 1);
    if (insert_event(status, 0)) {
        st_put_word(st_cursor_row_word, row);
        return 0;
    }
    return 1;
}

/* 0x10DE86 insert_event_from_editor_button */
short insert_event_from_editor_button(short item_index)
{
    st_put_word(st_mouse_y_word, st_word(st_mouse_y_word) - st_word(st_baseline_word));
    short row = arrange_row_at_mouse();
    st_put_word(st_mouse_y_word, st_word(st_mouse_y_word) + st_word(st_baseline_word));
    if (row && decoded(st_flags_ptr) && item_index != system_event) {
        while (!check_panic_key() && decoded(st_flags_ptr)) {
            /* Skip continuation records before inserting a new head. */
        }
        if (decoded(st_flags_ptr)) {
            st_set_cursor(st_cursor_value() + record_size);
            set_decoded(st_flags_ptr, 0);
            set_position(st_long(st_cursor_tick_long) + default_step);
        }
        st_put_word(st_cursor_row_word, st_word(st_half_rows_word));
    }
    if (item_index == note_on && !decoded(st_velocity_ptr))
        set_decoded(st_velocity_ptr, velocity_center);
    if (item_index == pseudo) {
        set_decoded(st_note_ptr, st_word(st_default_note_word));
        set_decoded(st_velocity_ptr, st_word(st_default_velocity_word));
    }
    insert_event_after(item_index);
    return 0;
}

/* 0x123DA8 insert_event_at_song_position */
short insert_event_at_song_position(short status, short note, short value)
{
    /* Extended pseudo events need st_screen_record_word, and recording or external sync running. */
    bool extended = status == pseudo && (note < first_channel_event || note > last_short_event);
    if (extended && (!st_word(st_screen_record_word)
                     || (!(decoded(st_external_sync_ptr) & 3) && !decoded(st_recording_ptr))))
        return 0;

    set_position((long)be_read32(st_cell_pointer(st_song_position_ptr)));
    set_decoded(st_flags_ptr, 0);
    set_decoded(st_status_ptr, status);
    set_decoded(st_note_ptr, note);
    if (!extended) {
        set_decoded(st_velocity_ptr, value);
        svc_2B();
    } else if ((note != 3 && note != 4) || value <= max_channel) { /* pseudo events 3 and 4 take 1..16 */
        write_extended_event_value((short)(value < 0 ? 0 : value > UINT8_MAX ? UINT8_MAX : value));
        svc_2B();
    }
    st_run_cursor(st_decode_callback);
    return 1;
}

/* 0x10FCDC remove_cursor_event */
/* Delete the event at the cursor (a note on with its note off; a release only after the alert). On an
   extension line column 0 deletes that record, another column shortens the extension to it. */
void remove_cursor_event(short compact)
{
    open_object_in_editor(-1);
    st_run_cursor(st_decode_callback);
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return;

    short result = 0;
    if (ends_note()) {
        result = alert_from_text(1, atari_mem + st_remove_release_byte);
        if (result != 2)
            return;
    }
    hide_mouse();
    invert_event_column();
    uint32_t address = st_cursor_value();
    if (!decoded(st_flags_ptr)) {
        if (starts_note() && svc_1D())
            svc_23();
        st_set_cursor(address);
        if (!compact)
            notify_editors(event_removed);
        svc_23();
        if (compact) {
            short object = st_word(st_working_object_word);
            compact_and_count(object);
            seek_matching_decoded_event(object);
            address = st_cursor_value();
        }
    } else if (!st_word(st_event_column_word)) {
        compact = 1;
        if (!svc_20(st_pointer(address), st_pointer(address + record_size)))
            adjust_editor_event_counts(-1);
    } else {
        set_decoded(st_flags_ptr, st_word(st_event_column_word));
        st_run_cursor(st_encode_callback);
        draw_cursor_event_line();
        invert_event_column();
    }
    decode_at(address);
    if (address > (uint32_t)st_long(st_object_events_ptr) && position() >= tick_mask && !decoded(st_flags_ptr))
        previous_filtered_event();
    if (compact) {
        normalize_editor_cursor();
        result = redraw_editor();
    } else {
        draw_cursor_event_line();
        invert_event_column();
        editor_cursor_down();
    }
    restore_mouse_shape(result);
}

/* 0x113B38 delete_event_block */
short delete_event_block(long block_start, short event_count)
{
    /* Historical symbol. Service 21 actually opens space for a copy. */
    short bytes = (short)(event_count * record_size);
    return (short)svc_21(st_pointer((uint32_t)block_start), st_pointer((uint32_t)(block_start + bytes)));
}

/* 0x11E8EA save_track_for_undo */
long save_track_for_undo(void)
{
    int slot = st_word(st_selected_track_word) + tracks_per_pattern * (st_word(st_selected_pattern_word) + 1);
    long track = song_header_get((short)(object_directory + 4 * slot));
    long empty = song_header_get(object_directory);
    if (track == empty)
        return empty;
    short object = current_object_number();
    track_parameter_set(ghost_field, object, 0);
    track_parameter_set(0, object, 0);
    unsigned char *flags = st_pointer((uint32_t)svc_15(flags_offset, object));
    *flags &= retained_flags;
    copy_object_header(current_object_number(), 1);
    copy_object_header(1, 0);
    const char *name = (const char *)st_pointer((uint32_t)svc_15(name_offset, object));
    pc_strcpy((char *)(atari_mem + st_recorded_name_byte), name);
    st_put_word(st_saved_track_word, object);

    /* The loader transfers ownership to object 2 and empties the track. */
    set_decoded(st_relocate_ptr, editing);
    svc_19(object);
    set_decoded(st_relocate_ptr, edit_finished);
    set_track_name_tag(2, atari_mem + st_undo_tag_text);
    if (st_word(st_midi_panel_word))
        return (uint16_t)st_word(st_midi_panel_word);
    enable_boxed_text();
    redraw_track_row();
    disable_boxed_text();
    return (uint16_t)refresh_object_and_redraw();
}

/* 0x110222 write_object_end_marker */
void write_object_end_marker(long base)
{
    static const unsigned char marker[record_size] = {0xff, 0xf6, 0x4e, 0x75, 0x4a, 0x39};
    set_position(tick_mask);
    st_run_cursor(st_encode_callback);
    be_write32(st_pointer(st_cursor_value()), 0);
    st_set_cursor((uint32_t)base + marker_index * record_size);
    memcpy(st_pointer(st_cursor_value()), marker, record_size);
    st_put_long(st_default_base_long, st_long(st_default_base_long) + preview_offset);
}

/* Insert the preview events (from the st_default_* tables) at the cursor, followed by an end marker. */
static bool open_preview(void)
{
    uint32_t base = st_cursor_value();
    if (svc_21(st_pointer(base), st_pointer(base + preview_bytes)))
        return false;
    st_put_long(st_default_base_long, (long)base);
    st_set_cursor(base);
    set_decoded(st_flags_ptr, 0);
    for (int index = 0; index < preview_records; ++index) {
        int status = be_read16(atari_mem + st_default_statuses_word + 2 * index);
        int channel = be_read16(atari_mem + st_default_channels_word + 2 * index);
        set_position((long)be_read32(atari_mem + st_default_ticks_long + 4 * index));
        set_decoded(st_status_ptr, status + channel - 1);
        set_decoded(st_note_ptr, be_read16(atari_mem + st_default_notes_word + 2 * index));
        set_decoded(st_velocity_ptr, be_read16(atari_mem + st_default_velocities_word + 2 * index));
        set_decoded(st_port_ptr, be_read16(atari_mem + st_default_ports_word + 2 * index));
        st_run_cursor(st_encode_callback);
        st_set_cursor(st_cursor_value() + record_size);
    }
    write_object_end_marker((long)base);
    st_set_cursor(base);
    return true;
}

/* 0x110158 insert_default_track_events */
void insert_default_track_events(void)
{
    open_preview();
}

/* 0x10FCBA delete_default_track_events */
void delete_default_track_events(void)
{
    uint32_t base = st_cursor_value();
    svc_20(st_pointer(base), st_pointer(base + preview_bytes));
}

/* 0x116B5C update_default_event_preview */
void update_default_event_preview(void)
{
    if (decoded(st_run_ptr) || decoded(st_external_sync_ptr) || decoded(st_recording_ptr)
        || st_word(st_default_pending_word))
        return;

    st_put_word(st_default_pending_word, 1);
    set_decoded(st_preview_track_ptr, decoded(st_active_track_ptr));
    if (!open_preview()) {
        st_put_word(st_default_pending_word, 0);
        return;
    }
    store_default_event_base();
    set_decoded(st_note_ptr, preview_pitch);
    set_decoded(st_velocity_ptr, preview_velocity);
    encode_note_and_preview();
    for (int index = 0; index < meter_updates; ++index)
        draw_track_meters(0);
    st_run_cursor(st_decode_callback);
    st_put_word(st_preview_value_word, (decoded(st_velocity_ptr) + 4) * preview_scale);
    delete_default_track_events();
}
