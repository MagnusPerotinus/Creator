/* Short forms used by Pure C callers. A numeric field has neither a
   text buffer nor an object tree. The longer forms pass that context
   explicitly. See 0x1046FA, 0x104574, 0x1039A2 and 0x102E36. */
#pragma once

static inline short draw_numeric_field(long value, short format, short x, short y)
{
    return draw_parameter_field(value, format, x, y, 0, 0);
}

static inline short draw_field_with_data(long value, short format, short x, short y, long data)
{
    return draw_parameter_field(value, format, x, y, data, 0);
}

static inline short draw_main_number(long value, short format, short object)
{
    return draw_main_field_value(value, format, object, 0);
}

static inline long edit_numeric_field(long value, short step, long descriptor, short x, short y, short other_x, short other_y)
{
    return change_field_value(value, step, descriptor, x, y, other_x, other_y, 0, 0, 0);
}

static inline long edit_text_field(long value, short step, long descriptor, short x, short y, short other_x, short other_y,
                                   long buffer)
{
    return change_field_value(value, step, descriptor, x, y, other_x, other_y, buffer, 0, 0);
}

static inline void write_numeric_field(long descriptor, long data, short high, short low)
{
    write_field_value(descriptor, data, high, low, 0, 0);
}
