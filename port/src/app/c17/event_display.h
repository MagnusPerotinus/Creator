/* Coordinates within an event row, measured from the time column. */
#ifndef CREATOR_EVENT_DISPLAY_H
#define CREATOR_EVENT_DISPLAY_H

#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

enum {
    type_x = 104,
    channel_x = 168,
    pitch_x = 192,
    value_x = 224,
    duration_x = 256,
    label_x = 257,
    label_width = 13,
    duration_column = 5,     /* event column index of the length field */
    special_status = 0x70,   /* Creator pseudo events (status 0x70-0x7F, not MIDI) */
    key_pressure = 0xa0,     /* MIDI status bytes, channel bits clear */
    controller_change = 0xb0,
    program_change = 0xc0,
    channel_pressure = 0xd0,
    system_status = 0xf0,
    /* Format codes for draw_parameter_field */
    decimal_format = 3,
    alternate_format = 0x1c,
    graphic_format = 0x28,
    pitch_format = 0x1e5     /* note name; drum map names in drum mode */
};

static inline short note_format(int status)
{
    return status >= note_off && status <= key_pressure ? pitch_format : decimal_format;
}

static inline void number_at(long value, short format, int left, short baseline)
{
    draw_parameter_field(value, format, (short)left, baseline, 0, 0);
}

static inline short text_at(int left, short baseline, void *text)
{
    return draw_text_fast((short)left, baseline, text);
}

#endif
