/* Four packed records per Arrange entry. The first carries the pattern
   and column, the second the offset, and the final two hold the name. */
#ifndef CREATOR_ARRANGE_COMMANDS_H
#define CREATOR_ARRANGE_COMMANDS_H

#include "editor_session.h"
#include "arrange_name.h"

enum {
    entry_records = 4,
    entry_bytes = entry_records * record_size,
    pattern_status = 0x30,          /* status of an entry's first record: 0x30 + column */
    column_mask = 3,
    channel_mask = 15,
    columns = 4,
    tracks_per_pattern = 16,
    zero_transpose = 63,            /* the velocity byte holds the transpose + 63 */
    edit_lock = 0x100,              /* word to 0x4A038: byte 1 = song memory is being edited, play held */
    default_bars = 4,
    last_position = tick_mask - 1
};

static inline unsigned char *arrange_events(void)
{
    return st_cell_pointer(st_object_events_ptr);
}

static inline unsigned char *following_entry(unsigned char *head)
{
    return next_event_head(head + record_size);
}

/* The position field in the ST calling convention is a big-endian long. */
static inline long snap_tick(long tick, short nearest, short relative)
{
    unsigned char field[sizeof(uint32_t)];
    be_write32(field, (uint32_t)tick);
    snap_position_to_grid((long)st_address(field), nearest, relative, tick);
    return (long)be_read32(field);
}

#endif
