/* GEM OBJECT trees and GRECTs are packed in Atari byte order. */
#include "creator_c.h"
#include "st_bytes.h"

enum {
    tracks_per_pattern = 16,
    object_size = 24,          /* GEM OBJECT: ob_flags at 8, ob_state at 10, ob_x/y/width/height from 16 */
    flags_offset = 8,
    state_offset = 10,
    position_offset = 16,
    rect_x = 0, rect_y = 2, rect_width = 4, rect_height = 6
};

static unsigned char *object_field(void *tree, short index, int offset)
{
    return (unsigned char *)tree + index * object_size + offset;
}

/* 0x106A18 object_set_position */
void object_set_position(short index, short left, short top, void *tree)
{
    unsigned char *bounds = object_field(tree, index, position_offset);
    be_write16(bounds + rect_x, left);
    be_write16(bounds + rect_y, top);
}

/* Song objects 0-15 are the special objects (record buffer, arrangement, settings ...); the 16 tracks
   of pattern p are objects (p + 1) * 16 onwards. */
/* 0x114430 object_to_track_and_pattern */
void object_to_track_and_pattern(short index, void *track, void *pattern)
{
    be_write16(pattern, index / tracks_per_pattern - 1);
    be_write16(track, index % tracks_per_pattern);
}

/* 0x11C9FE object_number */
short object_number(short track, short pattern)
{
    return (short)(track + (pattern + 1) * tracks_per_pattern);
}

/* 0x12FB00 object_set_state_bits */
void object_set_state_bits(short index, short mask, void *tree)
{
    unsigned char *state = object_field(tree, index, state_offset);
    be_write16(state, be_read16(state) | mask);
}

/* 0x12FB16 object_clear_state_bits */
void object_clear_state_bits(short index, short mask, void *tree)
{
    unsigned char *state = object_field(tree, index, state_offset);
    be_write16(state, be_read16(state) & ~mask);
}

/* 0x12FB2E object_state_test */
short object_state_test(short index, short mask, void *tree)
{
    return (short)(be_read16(object_field(tree, index, state_offset)) & mask);
}

/* 0x12FB4E object_set_flags */
short object_set_flags(short index, short mask, void *tree)
{
    unsigned char *flags = object_field(tree, index, flags_offset);
    be_write16(flags, be_read16(flags) | mask);
    return index;
}

/* 0x12FB64 object_clear_flags */
void object_clear_flags(short index, short mask, void *tree)
{
    unsigned char *flags = object_field(tree, index, flags_offset);
    be_write16(flags, be_read16(flags) & ~mask);
}

/* 0x12FB7C object_flags_test */
short object_flags_test(short index, short mask, void *tree)
{
    return (short)(be_read16(object_field(tree, index, flags_offset)) & mask);
}

/* 0x12FCE6 object_move_resize */
void object_move_resize(short index, short move_x, short move_y, void *tree, short grow_x, short grow_y)
{
    unsigned char *bounds = object_field(tree, index, position_offset);
    be_write16(bounds + rect_x, be_read16(bounds + rect_x) + move_x);
    be_write16(bounds + rect_y, be_read16(bounds + rect_y) + move_y);
    be_write16(bounds + rect_width, be_read16(bounds + rect_width) + grow_x);
    be_write16(bounds + rect_height, be_read16(bounds + rect_height) + grow_y);
}

static short far_edge(const unsigned char *rect, int axis)
{
    return (short)(be_read16(rect + axis) + be_read16(rect + axis + rect_width));
}

/* 0x12FD92 intersect_rectangles */
short intersect_rectangles(void *clip, void *area)
{
    const unsigned char *first = clip;
    unsigned char *result = area;
    short left = max_short((short)be_read16(first + rect_x), (short)be_read16(result + rect_x));
    short top = max_short((short)be_read16(first + rect_y), (short)be_read16(result + rect_y));
    short right = min_short(far_edge(first, rect_x), far_edge(result, rect_x));
    short bottom = min_short(far_edge(first, rect_y), far_edge(result, rect_y));
    short width = (short)(right - left);
    short height = (short)(bottom - top);

    /* GEM writes the result even for an empty intersection. */
    be_write16(result + rect_x, left);
    be_write16(result + rect_y, top);
    be_write16(result + rect_width, width);
    be_write16(result + rect_height, height);
    return (short)(width > 0 && height > 0);
}
