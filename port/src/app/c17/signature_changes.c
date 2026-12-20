/* Signature changes are pairs. The continuation holds the unsnapped
   position, a priority bit and the bar number calculated for the head. */
#include "song_panel.h"

/* signature_track: object that holds the signature changes. A change is a special event
   (status 0x70) with note 55, beats in the velocity and the unit in the channel nibble.
   initial_bar: bar length (ticks, 4/4) until the first change. bar_number_offset: byte of the pair
   where the head's bar number is stored (in the continuation record). new_signature:
   object_edit_phase mode used when inserting. repeat_meter: st_bar_mode_word value set when a
   change repeats the current meter. */
enum {
    signature_track = 15, signature_note = 55, signature_status = 0x70, initial_bar = 768,
    pair_size = 2 * record_size, bar_number_offset = 10, priority_bit = 64,
    new_signature = 0x101, repeat_meter = 10
};

/* 0x109CB2 insert_signature_change
   Without signature changes (or at bar 1 of an empty track) this sets the song header meter.
   Otherwise it adds a change pair to the signature track; beats == -1 rewrites the following
   pair as a special event with note = mode and velocity = unit. */
void insert_signature_change(long tick, short beats, short unit, short mode)
{
    if (beats != -1 && (!st_word(st_signature_changes_word)
                       || (tick <= first_bar && !object_has_data(signature_track)))) {
        song_header_set(beats_offset, beats & maximum_velocity);
        song_header_set(unit_offset, unit);
        update_signature_object(0);
        return;
    }
    short created = new_track(signature_track);
    if (object_edit_phase(new_signature, 1, signature_track))
        return;
    st_put_word(st_special_filter_word, 0);
    if (!created) {
        find_signature_event_at_tick(tick);
    } else {
        short previous_unit = (short)song_header_get(unit_offset);
        short previous_beats = (short)song_header_get(beats_offset);
        insert_signature_event_pair((long)st_cursor_value(), 0, previous_beats, previous_unit, 0);
        st_put_long(st_signature_ptr, (long)st_cursor_value());
    }
    if (beats == -1) {
        unsigned char *event = st_cell_pointer(st_signature_ptr) + pair_size;
        svc_21(event, event + pair_size);
        set_decoded(st_status_ptr, signature_status);
        set_decoded(st_note_ptr, mode);
        set_decoded(st_velocity_ptr, unit);
        set_position(tick & tick_mask);
        write_marked_event_pair((long)st_address(event));
    } else {
        insert_signature_event_pair(st_long(st_signature_ptr), tick, beats, unit, 1);
    }
    svc_22(signature_track);
    set_decoded(st_relocate_ptr, relocation_mask);
    rebuild_signature_changes(1, 0);
    object_edit_phase(2, 0, signature_track);
}

/* Moves every head back to the unsnapped position kept in its continuation record, then re-sorts. */
static void restore_positions(uint32_t start)
{
    for (decode_at(start); position() < tick_mask || decoded(st_flags_ptr);
         decode_at(st_cursor_value() + record_size)) {
        if (!decoded(st_flags_ptr)) {
            long next = (long)be_read32(st_pointer(st_cursor_value() + record_size));
            if (next < 0) {
                set_position(next & tick_mask);
                st_run_cursor(st_encode_callback);
            }
        }
    }
    svc_1E(st_pointer(start));
}

struct meter {
    long length, tick;
    uint32_t previous;
    short beats, unit, bar;
    bool priority;
};

static void remove_pair(uint32_t address)
{
    svc_20(st_pointer(address), st_pointer(address + pair_size));
}

/* Snaps one event to the nearest bar line of the current meter; a signature change then starts a
   new meter. Of two changes on one bar the earlier is removed unless it has the priority bit (then
   the later one is); false is returned so the caller starts over. With prune, a change repeating the meter is removed. */
static bool align_event(struct meter *meter, bool prune, short *changed)
{
    uint32_t cursor = st_cursor_value();
    unsigned char *event = st_pointer(cursor);
    bool signature = decoded(st_note_ptr) == signature_note;
    short beats = decoded(st_velocity_ptr);
    short unit = (short)(decoded(st_status_ptr) & channel_mask);
    if (signature && beats == meter->beats && unit == meter->unit) {
        if (prune) {
            remove_pair(cursor);
            st_set_cursor(cursor - record_size);
            *changed = 1;
            return true;
        }
        st_put_word(st_bar_mode_word, repeat_meter);
    }

    long raw = (long)(be_read32(event + record_size) & tick_mask);
    long rounded = raw + pc_ldiv(meter->length, 2);
    long delta = rounded - meter->tick;
    long tick = rounded - pc_lmod(delta, meter->length);
    set_position(tick);
    if (signature) {
        if (meter->previous && tick == meter->tick) {
            remove_pair(meter->priority ? cursor : meter->previous);
            return false;
        }
        long bars = pc_ldiv(delta, meter->length);
        meter->length = (short)(beats * tick_interval(st_loop_ticks_word, unit));
        if (!meter->previous) {
            set_position(pc_lmod(first_bar, meter->length));
            meter->bar = (short)-pc_ldiv(first_bar - position(), meter->length);
        } else {
            meter->bar = (short)(meter->bar + bars);
        }
        meter->tick = position();
        meter->previous = cursor;
        meter->beats = beats;
        meter->unit = unit;
        meter->priority = (event[record_size] & priority_bit) != 0;
        event[record_size] &= (unsigned char)~priority_bit;
        be_write16(event + bar_number_offset, (uint16_t)meter->bar);
    }
    st_run_cursor(st_encode_callback);
    return true;
}

/* 0x109F30 rebuild_signature_changes
   Re-snaps all signature changes to bar lines and numbers the bars. A track left with only the
   initial pair is emptied (svc_28). Returns 1 when something changed. */
short rebuild_signature_changes(short enabled, short prune)
{
    compute_bar_length();
    if (!enabled || !object_has_data(signature_track))
        return 0;
    short changed = 0;
    for (;;) {
        uint32_t start = (uint32_t)svc_15(object_header, signature_track);
        restore_positions(start);
        struct meter meter = {.length = initial_bar};
        decode_at(start);
        bool restart = false;
        while (position() < tick_mask || decoded(st_flags_ptr)) {
            if (!decoded(st_flags_ptr) && !align_event(&meter, prune != 0, &changed)) {
                restart = true;
                break;
            }
            decode_at(st_cursor_value() + record_size);
        }
        if (restart) {
            changed = 1;
            continue;
        }
        uint32_t end = st_cursor_value();
        decode_at(start);
        if (end > start + pair_size && decoded(st_note_ptr) == signature_note)
            return changed;
        svc_28(signature_track);
        compute_bar_length();
        return 1;
    }
}
