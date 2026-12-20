/* The loader exposes decoded words separately from the six-byte song record. */
#ifndef CREATOR_EVENT_FIELDS_H
#define CREATOR_EVENT_FIELDS_H

#include "st_memory.h"
#include <stdbool.h>

enum {
    record_size = 6,
    continuation = 0x80,
    tick_mask = 0xfffff,
    status_mask = 0xf0,
    packed_type_mask = 0x80f0,   /* first word of a record: continuation bit and status */
    note_on = 0x90,
    note_off = 0x80,
    neutral_port = 16,           /* decoded port value written back before an edited event is encoded */
    velocity_center = 64,
    maximum_velocity = 127,
    reserved_note = 127
};

/* A continuation has a negative signed position, even when its
   lower twenty bits happen to be the end marker. */
static inline long packed_tick(const void *event)
{
    return (int32_t)(be_read32(event) & (UINT32_C(0x80000000) | tick_mask));
}

static inline unsigned char *first_at_or_after(long tick, unsigned char *event)
{
    while (packed_tick(event) < (tick & tick_mask))
        event += record_size;
    return event;
}

static inline short decoded(enum st_cell field)
{
    return (short)be_read16(st_cell_pointer(field));
}

static inline void set_decoded(enum st_cell field, int value)
{
    be_write16(st_cell_pointer(field), (uint16_t)value);
}

static inline long position(void)
{
    return (long)be_read32(st_cell_pointer(st_tick_ptr));
}

static inline void set_position(long tick)
{
    be_write32(st_cell_pointer(st_tick_ptr), (uint32_t)tick);
}

static inline bool starts_note(void)
{
    return (decoded(st_status_ptr) & status_mask) == note_on && decoded(st_velocity_ptr) != 0;
}

static inline bool ends_note(void)
{
    int status = decoded(st_status_ptr) & status_mask;
    return status == note_off || (status == note_on && decoded(st_velocity_ptr) == 0);
}

static inline void decode_at(uint32_t address)
{
    st_set_cursor(address);
    st_run_cursor(st_decode_callback);
}

#endif
