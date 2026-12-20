/* Edits to the event under the loader cursor. A successful svc_1D moves
   the cursor to the matching release and decodes that record. Restoring
   just the address does not restore the decoded words. */
#include "creator_c.h"
#include "services.h"
#include "event_fields.h"

enum {
    channel_byte = record_size - 1,
    port_bits = 0xf0,
    marked_pair = 0xc0,
    late_tick = 0xfff00,
    offset_step = 8,
    missing_length = 3000,   /* length reported for a note without a release */
    highest_note = reserved_note - 1,
    mode_two_length = 32,
    default_length = 23,
    double_rate_length = 47,
    octave = 12
};

/* 0x10908E scale_velocity */
void scale_velocity(short amount)
{
    if (!starts_note() || decoded(st_note_ptr) == 0 || decoded(st_note_ptr) == reserved_note)
        return;

    /* Expand or compress the distance from velocity 64. A zero result
       would turn a note-on into a release. */
    short velocity = decoded(st_velocity_ptr);
    switch (amount) {
    case -2: velocity = (short)(velocity_center + (velocity - velocity_center) * 4); break;
    case -1: velocity = (short)(velocity_center + (velocity - velocity_center) * 2); break;
    case 1:
    case 2:
    case 3: velocity = (short)(velocity_center + ((velocity - velocity_center) >> amount)); break;
    case 4: velocity = velocity_center; break;
    default: return;
    }
    if (velocity < 1)
        velocity = 1;
    if (velocity > maximum_velocity)
        velocity = maximum_velocity;
    set_decoded(st_velocity_ptr, velocity);
}

/* 0x109570 end_note_before */
void end_note_before(long limit)
{
    uint32_t saved = st_cursor_value();
    if (starts_note() && svc_1D() && position() >= limit) {
        set_position(limit - 1);
        st_run_cursor(st_encode_callback);
    }
    st_set_cursor(saved);
}

/* 0x1095D0 delete_note_and_off */
void delete_note_and_off(void)
{
    if (starts_note()) {
        uint32_t saved = st_cursor_value();
        if (svc_1D())
            svc_23();
        st_set_cursor(saved);
    }
    svc_23();
}

/* 0x10962A mark_event_and_paired_off_deleted */
void mark_event_and_paired_off_deleted(void)
{
    if (!ends_note())
        delete_note_and_off();
}

/* 0x109BB6 write_marked_event_pair
   Encodes the decoded event at address and again in the record after it, and sets the top two bits
   (marked_pair) of that second record's first byte. */
void write_marked_event_pair(long address)
{
    st_set_cursor((uint32_t)address);
    set_decoded(st_flags_ptr, 0);
    set_decoded(st_port_ptr, neutral_port);
    st_run_cursor(st_encode_callback);
    st_set_cursor(st_cursor_value() + record_size);
    st_run_cursor(st_encode_callback);
    *st_pointer(st_cursor_value()) |= marked_pair;
    st_set_cursor((uint32_t)address);
}

/* Quantize remembers a timing change in the two five-bit port fields.
   The attack stores whole groups of eight ticks and the release stores
   the remainder. Both fields are biased by 16. */
static short coarse_offset(void)
{
    return (short)((decoded(st_port_ptr) - neutral_port) * offset_step);
}

static short store_coarse_offset(long delta)
{
    short groups = (short)((delta + offset_step * neutral_port) >> 3);
    set_decoded(st_port_ptr, groups);
    return groups;
}

static void store_fine_offset(long delta, short groups)
{
    /* ADD.W #$ff90 at 0x10B07A and 0x129DEA. The packed low five bits
       hold 16 + remainder, but the decoded word retains the negative
       high byte until the next decode. */
    const int release_adjustment = -112;
    set_decoded(st_port_ptr, (short)delta - groups * offset_step + release_adjustment);
}

static bool moves_both_ends(void)
{
    return (short)be_read16(atari_mem + st_operation_word) < 3;
}

/* 0x10AF44 shift_note_by_offset */
void shift_note_by_offset(void)
{
    short offset = coarse_offset();
    if (starts_note()) {
        uint32_t saved = st_cursor_value();
        long attack = position();
        if (svc_1D()) {
            short release_offset = coarse_offset();
            if (moves_both_ends()) {
                offset = (short)(offset + decoded(st_port_ptr) - neutral_port);
                release_offset = offset;
            }
            long release = position() - release_offset;
            if (release <= attack - offset)
                release = attack - offset + 1;
            set_position(release);
            set_decoded(st_port_ptr, neutral_port);
            st_run_cursor(st_encode_callback);
        }
        decode_at(saved);
    }
    set_position(position() - offset);
    set_decoded(st_port_ptr, neutral_port);
}

/* 0x10B002 move_event_keep_length */
long move_event_keep_length(long target)
{
    long delta = target - position();
    set_position(target);
    int status = decoded(st_status_ptr) & status_mask;
    short groups = store_coarse_offset(delta);
    st_run_cursor(st_encode_callback);
    uint32_t saved = st_cursor_value();
    if (status == note_on && decoded(st_velocity_ptr) && svc_1D()) {
        if (moves_both_ends()) {
            store_fine_offset(delta, groups);
            set_position(position() + delta);
            if (position() <= target && target < late_tick) {
                short mode = (short)be_read16(atari_mem + st_event_mode_word);
                if (mode == 2)
                    set_position(target + mode_two_length);
                else if (mode == 3)
                    set_position(target + 1);
            }
        } else if (position() < target) {
            set_position(target);
        }
        st_run_cursor(st_encode_callback);
    }
    st_set_cursor(saved);
    return delta;
}

/* 0x10B0DE move_event_with_note_off */
void move_event_with_note_off(long target)
{
    if (ends_note())
        return;

    bool attack = (decoded(st_status_ptr) & status_mask) == note_on;
    long delta = target - position();
    set_position(target);
    set_decoded(st_port_ptr, neutral_port);
    st_run_cursor(st_encode_callback);
    uint32_t saved = st_cursor_value();
    if (attack && decoded(st_velocity_ptr)) {
        if (svc_1D()) {
            set_position(position() + delta);
            clamp_event_position();
            set_decoded(st_port_ptr, neutral_port);
            st_run_cursor(st_encode_callback);
        }
        st_set_cursor(saved);
    }
}

/* 0x10EC12 cursor_note_length */
long cursor_note_length(void)
{
    if (decoded(st_flags_ptr) || !starts_note())
        return -1;

    uint32_t saved = st_cursor_value();
    long start = position();
    bool found = svc_1D() != 0;
    long length = found ? position() - start : missing_length;
    be_write32(atari_mem + st_note_off_long, found ? st_cursor_value() : 0);
    decode_at(saved);
    return length;
}

/* 0x1185AA transpose_notes_range
   Returns the highest note in [first, limit); with apply set it also transposes those notes and their
   releases. */
short transpose_notes_range(short apply, long first, long limit, void *events, short semitones)
{
    short highest = 0;
    for (unsigned char *event = events; ; event += record_size) {
        if (event[0] & continuation)
            continue;
        long tick = (long)(be_read32(event) & tick_mask);
        if (tick == tick_mask || tick >= limit)
            break;
        short pitch = event[0];
        if (tick < first || (event[1] & status_mask) != note_on || !(event[4] >> 1) ||
            pitch == 0 || pitch > highest_note)
            continue;
        if (pitch > highest)
            highest = pitch;
        if (!apply)
            continue;

        /* Keep the pitch class. Creator reserves keys 0 and 127. */
        pitch = (short)(pitch + semitones);
        while (pitch > highest_note)
            pitch -= octave;
        while (pitch < 1)
            pitch += octave;
        decode_at(st_address(event));
        if (svc_1D() > 0) {
            st_run_cursor(st_decode_callback);
            set_decoded(st_note_ptr, pitch);
            st_run_cursor(st_encode_callback);
        }
        event[0] = (unsigned char)pitch;
    }
    return highest;
}

/* 0x129D34 quantize_note_and_matching_off */
void quantize_note_and_matching_off(long target, void *event)
{
    uint32_t saved = st_address(event);
    decode_at(saved);
    short offset = coarse_offset();
    uint32_t release = 0;
    if (starts_note() && svc_1D()) {
        offset = (short)(offset + decoded(st_port_ptr) - neutral_port);
        release = st_cursor_value();
    }

    decode_at(saved);
    long delta = target - (position() - offset);
    set_position(target);
    short groups = store_coarse_offset(delta);
    st_run_cursor(st_encode_callback);
    if (release) {
        decode_at(release);
        store_fine_offset(delta, groups);
        set_position(position() + delta - offset);
        if (position() <= target && target < late_tick)
            set_position(target + (decoded(st_double_rate_ptr) ? double_rate_length : default_length));
        st_run_cursor(st_encode_callback);
    }
}

/* 0x129E56 smooth_quantize_offset */
void smooth_quantize_offset(short delta)
{
    short previous = (short)be_read16(atari_mem + st_smoothed_word);
    short maximum = (short)be_read16(atari_mem + st_max_offset_word);
    short minimum = (short)be_read16(atari_mem + st_min_offset_word);
    int offset = (short)(previous + delta) / 3;
    if (offset > maximum)
        offset = maximum;
    if (offset < minimum)
        offset = minimum;
    be_write16(atari_mem + st_smoothed_word, (uint16_t)offset);
}

static void change_channel(short channel)
{
    unsigned char *event = st_pointer(st_cursor_value());
    event[channel_byte] = (unsigned char)((event[channel_byte] & port_bits) + channel);
}

/* 0x12AA1A set_note_channel */
void set_note_channel(short channel)
{
    /* The search still uses the original decoded channel. */
    change_channel(channel);
    if (svc_1D())
        change_channel(channel);
}
