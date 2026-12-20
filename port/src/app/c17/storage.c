/* Creator's packed event, table and screen data. */
#include "creator_c.h"
#include "st_memory.h"
#include "page_storage.h"
#include <stddef.h>

/* A packed event is six bytes: the first long holds the continuation flag
   (bit 31) and the tick (bits 0-19), byte 1 the status, byte 4 the velocity
   and byte 5 the column/track number. */
enum {
    table_mode_limit = 16,      /* modes from 16 up step freely instead of through a value table */
    word_bits = 16,
    word_mask = word_bits - 1,
    long_mask = 31,
    continuation_flag = 0x80,
    status_mask = 0xf0,
    note_on_status = 0x90,
    velocity_mask = 0xfe,
    event_bytes = 6,
    tick_mask = 0xfffff,
    column_offset = 5,
    column_mask = 0xf,
    first_bar_tick = 0x1e00,    /* tick of bar 1; arrangement positions are relative to it */
    normal_tick_divisor = 8,
    double_tick_divisor = 16,
    minimum_interval = 6,
    arrange_column_mask = 3,
    extended_status_bit = 8,    /* status bit that holds bit 7 of an 8-bit event value */
    extended_value_bit = 0x80,
    status_without_extension = 0xf7,
    last_note_tick = 0xffffe,
    end_marker_tick = 0xffff0,  /* tick of the end-of-track record */
    screen_copy_count = 0x1fa4, /* longwords passed by copy_screen_memory (one fewer is copied) */
    screen_copy_limit = 0x2000
};

static const uint32_t continuation_mask = 0x80000000u;
static const uint32_t event_time_mask = 0x800fffffu;

/* 0x1007E8 copy_page_state */
void copy_page_state(void *source, void *destination)
{
    copy_bytes_forward(page_state_bytes, destination, source);
}

/* 0x10394A value_table_step
   Turn a +/- step into the distance to the next higher or lower entry of a
   word table (count word, then sorted values). */
long value_table_step(long step, long current, short mode, void *table)
{
    if (mode >= table_mode_limit || step == 0) {
        return step;
    }
    const unsigned char *entries = table;
    int count = be_read16(entries);
    for (int index = 0; index < count; ++index) {
        int position = step > 0 ? index + 1 : count - index;
        short value = (short)be_read16(entries + 2 * position);
        if (step > 0 ? value > current : value < current) {
            return (long)((uint32_t)value - (uint32_t)current);
        }
    }
    return step;
}

/* 0x10B178 shift_column_events
   Move every event of one column by delta ticks, up to the end marker. */
void shift_column_events(long delta, short column, void *first)
{
    unsigned char *event = first;
    for (;; event += event_bytes) {
        uint32_t header = be_read32(event);
        if (header & continuation_mask) {
            continue;
        }
        uint32_t tick = header & tick_mask;
        uint32_t shifted = tick + (uint32_t)delta;
        /* Both signed comparisons precede the column test on the ST.
           A negative result is ORed into the header without clipping. */
        if (tick == tick_mask || (int32_t)shifted >= tick_mask) {
            return;
        }
        if ((event[column_offset] & column_mask) == column) {
            be_write32(event, (header & ~(uint32_t)tick_mask) | shifted);
        }
    }
}

/* 0x113830 next_event_head */
void *next_event_head(void *event)
{
    return skip_continuations(event);
}

/* 0x113834 skip_continuations */
void *skip_continuations(void *event)
{
    unsigned char *cursor = event;
    while (cursor[0] & continuation_flag) {
        cursor += event_bytes;
    }
    return cursor;
}

/* 0x11ACBE index_in_table
   base plus the number of the highest table entry not above value, or base. */
short index_in_table(short value, short count, short base, void *table)
{
    const unsigned char *words = table;
    while (count > 0) {
        if (value >= (short)be_read16(words + 2 * (count - 1))) {
            return (short)(base + count);
        }
        --count;
    }
    return base;
}

/* 0x11FF92 mirror_bit_one_to_zero
   Copy bit 1 of a flag word into bit 0. */
void mirror_bit_one_to_zero(void *flags)
{
    uint16_t bits = be_read16(flags);
    be_write16(flags, (bits & ~1u) | ((bits >> 1) & 1u));
}

/* ASR.W rounds negative bit indices down to the preceding word. */
static unsigned char *bit_word(void *table, short bit)
{
    int index = bit >= 0 ? bit / word_bits : (bit - word_mask) / word_bits;
    return (unsigned char *)table + 2 * index;
}

/* 0x1241DE set_word_bit */
void set_word_bit(short bit, void *table)
{
    unsigned char *word = bit_word(table, bit);
    be_write16(word, be_read16(word) | (1u << (bit & word_mask)));
}

/* 0x1241F4 test_word_bit */
short test_word_bit(short bit, void *table)
{
    return (short)(be_read16(bit_word(table, bit)) & (1u << (bit & word_mask)));
}

/* 0x12420C set_long_bit */
void set_long_bit(char bit, void *word)
{
    be_write32(word, be_read32(word) | (1u << (bit & long_mask)));
}

/* 0x124218 test_long_bit */
short test_long_bit(char bit, void *word)
{
    return (short)((be_read32(word) & (1u << (bit & long_mask))) != 0);
}

static void *register_slot(short index, void *table)
{
    const unsigned char *addresses = table;
    return st_read_pointer(addresses + 4 * index);
}

/* 0x12422C store_register */
void store_register(short index, long value, void *table)
{
    be_write32(register_slot(index, table), value);
}

/* 0x12423A load_register */
long load_register(short index, void *table)
{
    return (long)be_read32(register_slot(index, table));
}

/* 0x125846 copy_screen_memory */
short copy_screen_memory(void *source, void *destination)
{
    return copy_screen_longwords(screen_copy_count, source, destination);
}

/* 0x125854 copy_screen_longwords */
short copy_screen_longwords(short count, void *source, void *destination)
{
    if (count < 1 || count > screen_copy_limit) {
        return count;
    }
    /* Both ST entry points decrement before MOVE.L. Read an entire
       longword before writing it, including for overlapping screens. */
    const unsigned char *from = source;
    unsigned char *output = destination;
    while (--count) {
        be_write32(output, be_read32(from));
        from += 4;
        output += 4;
    }
    return 0;
}

static long event_tick(const unsigned char *event)
{
    /* The continuation bit makes these records sort before tick zero. */
    return (long)(be_read32(event) & event_time_mask);
}

static int is_note_on(const unsigned char *event)
{
    return (event[0] & continuation_flag) == 0 && (event[1] & status_mask) == note_on_status
        && (event[4] & velocity_mask) != 0;
}

/* 0x129CD0 next_note_on */
void *next_note_on(long limit, void *event)
{
    unsigned char *cursor = event;
    if (limit > last_note_tick) {
        limit = last_note_tick;
    }
    while (event_tick(cursor) < limit) {
        if (is_note_on(cursor)) {
            return cursor;
        }
        cursor += event_bytes;
    }
    return NULL;
}

/* 0x129F8A find_next_note_in_window
   1 when the first note-on after start at or past target - radius lies
   within target + radius. */
short find_next_note_in_window(long target, short radius, void *start)
{
    const unsigned char *cursor = start;
    long first = (long)((uint32_t)target - radius);
    long last = (long)((uint32_t)target + radius);
    for (;;) {
        cursor += event_bytes;
        long tick = event_tick(cursor);
        if (tick >= first && (is_note_on(cursor) || tick >= end_marker_tick)) {
            return (short)(tick <= last);
        }
    }
}

/* 0x108644 reset_note_length_limits */
void reset_note_length_limits(void)
{
    be_write16(atari_mem + st_segment_copy_word, 0);
    be_write32(atari_mem + st_note_start_long, 0);
    be_write32(atari_mem + st_note_end_long, end_marker_tick);
}

/* 0x10D5B0 remember_events_end */
void remember_events_end(void)
{
    be_write32(atari_mem + st_step_target_long, be_read32(st_cell_pointer(st_events_end_ptr)));
    be_write16(atari_mem + st_saved_end_word, 0);
}

/* 0x10FF50 clamp_event_position */
void clamp_event_position(void)
{
    unsigned char *position = st_cell_pointer(st_tick_ptr);
    int32_t tick = (int32_t)be_read32(position);
    if (tick > end_marker_tick) {
        be_write32(position, end_marker_tick);
    } else if (tick < 0) {
        be_write32(position, 0);
    }
}

/* 0x11B996 arrange_next_relative_position */
long arrange_next_relative_position(void *entry)
{
    const unsigned char *event = entry;
    return (long)(be_read32(event + event_bytes) & tick_mask) - first_bar_tick;
}

/* 0x11B9A8 next_arrange_event_in_column
   Tick of the next arrangement entry in the same column (or the end marker);
   its position relative to bar 1 goes to st_column_state_long. */
long next_arrange_event_in_column(void *entry)
{
    unsigned char *event = entry;
    if ((be_read32(event) & tick_mask) >= end_marker_tick) {
        return 0;
    }
    unsigned column = event[column_offset] & arrange_column_mask;
    for (;;) {
        event = next_event_head(event + event_bytes);
        long tick = (long)(be_read32(event) & tick_mask);
        if (tick >= end_marker_tick) {
            be_write32(atari_mem + st_column_state_long, 0);
            return end_marker_tick;
        }
        if ((event[column_offset] & arrange_column_mask) == column) {
            be_write32(atari_mem + st_column_state_long, (uint32_t)arrange_next_relative_position(event));
            return tick;
        }
    }
}

/* 0x126D58 read_extended_event_value */
short read_extended_event_value(void)
{
    unsigned status = be_read16(st_cell_pointer(st_status_ptr));
    unsigned value = be_read16(st_cell_pointer(st_velocity_ptr));
    return (short)(value + ((status & extended_status_bit) ? extended_value_bit : 0));
}

/* 0x126D7C write_extended_event_value */
void write_extended_event_value(short value)
{
    unsigned char *status = st_cell_pointer(st_status_ptr);
    unsigned bits = be_read16(status) & status_without_extension;
    if (value >= extended_value_bit) {
        bits |= extended_status_bit;
    }
    be_write16(status, (uint16_t)bits);
    be_write16(st_cell_pointer(st_velocity_ptr), (uint16_t)(value & (extended_value_bit - 1)));
}

/* 0x127844 ruler_tick_spacing */
short ruler_tick_spacing(short spacing)
{
    int divisor = be_read16(st_cell_pointer(st_double_rate_ptr)) ? double_tick_divisor : normal_tick_divisor;
    int interval = spacing > 0 ? spacing / divisor : 0;
    if (interval < 1) {
        interval = 1;
    }
    while (interval < minimum_interval) {
        interval *= 2;
    }
    return (short)interval;
}

/* 0x129FDE find_previous_note_in_window */
short find_previous_note_in_window(long target, short radius, void *start)
{
    const unsigned char *first = st_cell_pointer(st_object_events_ptr);
    const unsigned char *cursor = start;
    long upper = (long)((uint32_t)target + (uint32_t)radius);
    /* ADD.W doubles the radius before sign extension and subtraction. */
    long lower = (long)((uint32_t)upper - (uint32_t)(short)(2 * radius));
    while (cursor > first) {
        cursor -= event_bytes;
        long tick = event_tick(cursor);
        if (tick <= upper && is_note_on(cursor)) {
            return (short)(tick >= lower);
        }
    }
    return 0;
}

/* 0x12A88A find_note_on_after */
long find_note_on_after(long after_tick, void *event)
{
    /* BRA.B to the test shared with the entry at 0x12A8BE. */
    return next_note_on_position(after_tick, event);
}

/* 0x12A8BE next_note_on_position */
long next_note_on_position(long after_tick, void *event)
{
    unsigned char *cursor = event;
    for (;; cursor += event_bytes) {
        long tick = event_tick(cursor);
        if (tick > last_note_tick) {
            return 0;
        }
        if (tick > after_tick && is_note_on(cursor)) {
            be_write16(atari_mem + st_found_head_word, cursor[0]);
            st_write_pointer(atari_mem + st_found_event_ptr, cursor);
            return tick;
        }
    }
}
