/* Offline Transform (0x10CBD8). A4 points into the 68000 stack frame.
   The five longs at A4+8 through A4+24 are one indexed working table. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "transform_rule.h"

enum {
    channel_slot = 2,
    note_slot,
    velocity_slot,
    length_slot,
    tick_slot,
    slot_count,
    /* rule_operations bits */
    add = 1,
    multiply = 2,
    ramp = 4,
    randomize = 8,
    lookup = 16,
    /* Two-bit conditions in rule_time (tick in bits 0-1, position in bar in
       bits 2-3, note length in bits 4-5): 0 any, 1 equal, 2 inside, 3 outside. */
    interval = 2,
    outside = 3,
    condition_mask = 3,
    bar_shift = 2,
    length_shift = 4,
    ramp_steps = 512,
    map_base = 0x958,           /* byte offset of the 128-byte maps in object 7 (universal_map.c) */
    map_size = 128,
    map_count = 6,
    percent = 100,
    maximum_hundredths = 2500000,
    high_value = 8,             /* pseudo event status bit that adds 128 to the value */
    first_bank = 5,             /* pseudo events with a lower note number carry a value */
    default_length = 24,        /* ticks of a new note-off when the rule sets no length */
    editing = 0x100,            /* st_relocate_ptr values during and after an edit */
    finished = 0xb00
};

struct transform {
    const unsigned char *rule;
    long begin;
    long end;
    long span;
    long origin;
    short ramp_value;
    short difference;
    bool copy;
};

/* 0x126BEC read_hundredths_extension */
long read_hundredths_extension(void)
{
    const unsigned char *extra = st_pointer(st_cursor_value()) + record_size;
    if (!(extra[0] & continuation))
        return 0;
    return (short)be_read16(extra + 4) * percent + decoded(st_velocity_ptr);
}

static bool in_range(unsigned mode, long value, long low, long high)
{
    switch (mode) {
    case 1: return value == low;
    case interval: return value >= low && value < high;
    case outside: return value < low || value >= high;
    default: return true;
    }
}

static bool matches_time(const struct transform *edit, long tick)
{
    const unsigned char *rule = edit->rule;
    unsigned mode = rule[rule_time] & condition_mask;
    if (!in_range(mode, tick, edit->begin, edit->end))
        return false;
    mode = (rule[rule_time] >> bar_shift) & condition_mask;
    if (!mode)
        return true;
    position_to_bar(edit->origin + tick + first_bar);
    return in_range(mode, st_long(st_within_bar_long), rule_word(rule, rule_bar_begin), rule_word(rule, rule_bar_end));
}

static bool matches_event(const unsigned char *rule, int type, long *length)
{
    st_put_long(st_note_off_long, 0);
    if (starts_note()) {
        *length = cursor_note_length();
        unsigned mode = (rule[rule_time] >> length_shift) & condition_mask;
        /* Both comparisons at 0x10CDC0 use offset 12. The original
           outside-length test consequently accepts every length. */
        if (mode != outside && !in_range(mode, *length, rule_long(rule, rule_min_length), rule_long(rule, rule_max_length)))
            return false;
    } else if (type == note_on || type == note_off) {
        int field = type == note_on ? rule_output_status : rule_status;
        if (rule[field] != note_off || !(rule[rule_match] & match_status))
            return false;
    }

    /* Loader entry 7 shares the channel, pitch and velocity predicate
       with the input sequencer. The address travels through the x64 map. */
    typedef long (*predicate)(const void *settings);
    predicate matches = (predicate)(uintptr_t)st_cell_pointer(st_match_predicate);
    if (!(short)matches(rule))
        return false;
    int pitch = decoded(st_note_ptr);
    return (rule[rule_match] & exclude_note) || type != note_on || (pitch && pitch != reserved_note);
}

static long modify_value(struct transform *edit, long value, long tick)
{
    const unsigned char *rule = edit->rule;
    unsigned operations = rule[rule_operations];
    if (operations & multiply)
        value = scale_by_ten_thousandths(value, rule_long(rule, rule_scale));
    if (operations & add)
        value += rule_word(rule, rule_add);
    if (operations & ramp) {
        value += edit->ramp_value;
        if ((rule[rule_time] & condition_mask) == interval) {
            long step = pc_ldiv(pc_lmul(tick - edit->begin, ramp_steps), edit->span);
            value += pc_ldiv(pc_lmul(step, edit->difference), ramp_steps);
        } else {
            edit->ramp_value = (short)(edit->ramp_value + (edit->difference < 0 ? -1 : 1));
        }
    }
    if (operations & randomize) {
        long fraction = pc_lmul(Random() & maximum_velocity, edit->difference);
        value += edit->ramp_value + pc_ldiv(fraction, maximum_velocity);
    }
    if (operations & lookup) {
        /* Maps live in object 7. A malformed rule must not address an
           unrelated part of the song through the signed index. */
        if (rule[rule_map] < map_count && value >= 0 && value < map_size) {
            const unsigned char *settings = st_pointer((uint32_t)svc_15(header_size, settings_object));
            value = (signed char)settings[map_base + map_size * rule[rule_map] + value];
        }
    }
    return value;
}

/* A non-negative selector is a fixed value; -2 .. -6 take a working slot. */
static long from_slot(const long *fields, short selector, long original)
{
    if (selector >= 0)
        return selector;
    int index = -(int)selector;
    return index >= channel_slot && index < slot_count ? fields[index] : original;
}

static void write_value(int type, int pitch, long value, bool extended)
{
    if (type == pseudo_status && pitch < first_bank) {
        set_decoded(st_status_ptr, pseudo_status);
        if (extended) {
            if (value > maximum_hundredths)
                value = maximum_hundredths;
            unsigned char *extra = st_pointer(st_cursor_value()) + record_size;
            be_write16(extra + 4, (uint16_t)pc_ldiv(value, percent));
            value = pc_lmod(value, percent);
        } else if (value > maximum_velocity) {
            set_decoded(st_status_ptr, pseudo_status | high_value);
            value &= maximum_velocity;
        }
    } else if (value > maximum_velocity) {
        value = maximum_velocity;
    }
    set_decoded(st_velocity_ptr, value < 0 ? 0 : (short)value);
}

/* Move the note-off of a transformed note to match its channel, pitch and
   length; if the event is no longer a note-on, delete the note-off. */
static void update_release(const struct transform *edit, long tick, long length, uint32_t release)
{
    uint32_t attack = st_cursor_value();
    int status = decoded(st_status_ptr);
    if ((status & status_mask) == note_on) {
        if (decoded(st_velocity_ptr) < 1) {
            set_decoded(st_velocity_ptr, 1);
            st_run_cursor(st_encode_callback);
        }
        short pitch = decoded(st_note_ptr);
        decode_at(release);
        if (edit->copy)
            svc_2B();
        set_decoded(st_status_ptr, (decoded(st_status_ptr) & status_mask) | (status & channel_mask));
        set_decoded(st_note_ptr, pitch);
        set_position(tick + length);
        st_run_cursor(st_encode_callback);
    } else {
        st_set_cursor(release);
        if (edit->copy) {
            st_run_cursor(st_decode_callback);
            svc_2B();
        }
        svc_23();
    }
    st_set_cursor(attack);
}

static void transform_one(struct transform *edit, int type, long tick, long length)
{
    const unsigned char *rule = edit->rule;
    if (edit->copy)
        svc_2B();
    short status = decoded(st_status_ptr);
    int pitch = decoded(st_note_ptr);
    long velocity = decoded(st_velocity_ptr);
    long extended = 0;
    if (type == pseudo_status && pitch < first_bank) {
        if (pitch == 1)
            extended = read_hundredths_extension();
        if (extended)
            velocity = extended;
        else if (status & high_value)
            velocity += map_size;
    }

    long fields[slot_count] = {
        [channel_slot] = status & channel_mask, [note_slot] = pitch,
        [velocity_slot] = velocity, [length_slot] = length, [tick_slot] = tick
    };
    int target = rule[rule_target] + 1;
    if (target >= channel_slot && target < slot_count)
        fields[target] = modify_value(edit, fields[target], tick);

    pitch = (short)from_slot(fields, rule_word(rule, rule_note_source), pitch);
    pitch = pitch < 0 ? 0 : pitch > reserved_note ? reserved_note : pitch;
    set_decoded(st_note_ptr, pitch);
    velocity = from_slot(fields, rule_word(rule, rule_velocity_source), decoded(st_velocity_ptr));
    if (rule[rule_match] & match_status)
        type = rule[rule_output_status];
    short selector = rule_word(rule, rule_channel_source);
    int channel = selector >= 0 ? selector : (int)(from_slot(fields, selector, status) & channel_mask);
    set_decoded(st_status_ptr, type + channel);
    write_value(type, pitch, velocity, extended != 0);

    long start = fields[tick_slot] + first_bar;
    set_position(start);
    uint32_t release = (uint32_t)st_long(st_note_off_long);
    short duration = rule_word(rule, rule_length);
    if (!release && starts_note()) {
        /* Reserve the release before replacing the original event. A
           refused insertion must leave both it and its successor intact. */
        unsigned char *next = st_pointer(st_cursor_value()) + record_size;
        if (svc_21(next, next + record_size)) {
            st_run_cursor(st_decode_callback);
            return;
        }
        st_run_cursor(st_encode_callback);
        st_set_cursor(st_address(next));
        set_decoded(st_velocity_ptr, 0);
        set_position(start + (duration > 0 ? duration : default_length));
        st_run_cursor(st_encode_callback);
        return;
    }
    st_run_cursor(st_encode_callback);
    if (release) {
        if (duration)
            length = duration > 0 ? duration : fields[length_slot];
        update_release(edit, start, length, release);
    }
}

/* 0x10CBD8 transform_events
   Apply a rule to an object. edit_mode 0 runs a whole edit phase; 1 stops after
   the first transformed event; other modes work from the current cursor. Copy
   rules collect the results in the record buffer and merge them back. */
void transform_events(short object_index, short edit_mode, void *settings)
{
    const unsigned char *rule = settings;
    struct transform edit = {.rule = rule};
    if (st_word(st_editor_open_word) == 1)
        edit.origin = (long)be_read32(st_cell_pointer(st_editor_origin_ptr));
    if (!edit_mode && object_edit_phase(1, 0, object_index))
        return;
    st_run_cursor(st_decode_callback);
    edit.begin = rule_long(rule, rule_begin);
    edit.end = rule_long(rule, rule_end);
    edit.span = edit.end - edit.begin;
    if (edit.span < 1)
        edit.span = 1;
    edit.ramp_value = rule_word(rule, rule_ramp_start);
    edit.difference = (short)(rule_word(rule, rule_ramp_end) - edit.ramp_value);
    edit.copy = rule[rule_action] == copy_events;
    if (edit.copy) {
        set_decoded(st_move_depth_ptr, 1);
        renew_song_and_wait_for_header(1, edit.ramp_value);
    }

    long length = 0;
    do {
        if (decoded(st_flags_ptr))
            continue;
        long tick = position() - first_bar;
        unsigned range = rule[rule_time] & condition_mask;
        if ((range == 1 && tick > edit.begin) || (range == interval && tick >= edit.end && tick >= edit.begin))
            break;
        if (!matches_time(&edit, tick))
            continue;
        int type = decoded(st_status_ptr) & status_mask;
        if (!matches_event(rule, type, &length))
            continue;
        if (rule[rule_action] == remove_events) {
            delete_note_and_off();
        } else {
            transform_one(&edit, type, tick, length);
            if (edit_mode == 1)
                break;
        }
    } while (!next_event());

    if (!edit_mode) {
        if (edit.copy)
            merge_tracks(1, object_index, 0);
        if (rule[rule_action] == remove_events) {
            set_decoded(st_relocate_ptr, editing);
            svc_22(object_index);
        }
    }
    svc_1E(st_pointer((uint32_t)svc_15(header_size, object_index)));
    set_decoded(st_relocate_ptr, finished);
    if (!edit_mode)
        object_edit_phase(2, 0, object_index);
}
