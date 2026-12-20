/* Creator tracks are addressed either by object number or by a pattern
   and track pair. The song stores offsets from its base, never host pointers. */
#include "creator_c.h"
#include "services.h"
#include "event_fields.h"
#include "track_settings.h"

enum {
    song_byte_start = 0x60,     /* song header: words below, bytes from here, longs from song_long_start */
    song_long_start = 0x379,
    object_directory = 0x400,   /* table of object offsets from the song base, four bytes each */
    header_size = 44,           /* bytes of an object (track) header before its events */
    first_word = 14,            /* track parameters below this offset are bytes, from it words */
    name_start = 22,
    name_end = 31,
    arrangement_object = 3,
    arrangement_status = 0x42,  /* loader status codes: arrangement header copied, protected swap */
    invalid_swap = 0x27,
    channel_field = 3,
    quantize_field = 4,
    transpose_field = 5,
    velocity_field = 6,
    compression_field = 7,
    scale_field = 8,
    low_key_field = 9,
    high_key_field = 10,
    delay_field = 16,
    loop_field = 18,
    ghost_field = 20,
    channel_mask = 31,
    max_grid_index = 10,
    poly_pressure = 0xa0
};

/* The first field of LOADER_VARS is the address of the current song.
   Resolve it afresh because loading a song can change the base. */
static unsigned char *song_base(void)
{
    return st_read_pointer(st_cell_pointer(st_loader_ptr));
}

static uint32_t object_offset(const unsigned char *song, short index)
{
    return be_read32(song + object_directory + (short)(index * 4));
}

static unsigned char *track_header(short index)
{
    unsigned char *song = song_base();
    return song + object_offset(song, index);
}

/* 0x115DCC song_header_get */
long song_header_get(short offset)
{
    const unsigned char *field = song_base() + offset;
    if (offset < song_byte_start)
        return (int16_t)be_read16(field);
    if (offset < song_long_start)
        return (int8_t)*field;
    return (int32_t)be_read32(field);
}

/* 0x115E12 song_header_set */
short song_header_set(short offset, long value)
{
    unsigned char *field = song_base() + offset;
    if (offset < song_byte_start)
        be_write16(field, (uint16_t)value);
    else if (offset < song_long_start)
        *field = (uint8_t)value;
    else
        be_write32(field, (uint32_t)value);
    return offset;
}

/* 0x115D9E object_has_data */
short object_has_data(short object_index)
{
    const unsigned char *song = song_base();
    return (short)(object_offset(song, object_index) != object_offset(song, 0));
}

/* 0x115E4E swap_pattern_entries */
void swap_pattern_entries(short first, short second)
{
    /* The original service protects these two argument positions. */
    if (first == 0 || second == 1) {
        be_write16(st_cell_pointer(st_loader_status_ptr), invalid_swap);
        return;
    }
    unsigned char *directory = song_base() + object_directory;
    unsigned char *left = directory + (short)(first * 4);
    unsigned char *right = directory + (short)(second * 4);
    uint32_t saved = be_read32(left);
    be_write32(left, be_read32(right));
    be_write32(right, saved);
}

/* 0x113212 object_field_address */
long object_field_address(short offset, short track_index, short pattern_index)
{
    short index = object_number(track_index, pattern_index);
    return (long)st_address(track_header(index) + offset);
}

/* 0x1160B2 track_parameter_get */
short track_parameter_get(short offset, short object_index)
{
    const unsigned char *field = track_header(object_index) + offset;
    if (offset >= first_word)
        return (int16_t)be_read16(field);
    /* Port and channel share an unsigned byte. Transposition and
       velocity offsets are signed. */
    return offset == channel_field ? *field : (int8_t)*field;
}

/* 0x116084 set_object_byte */
void set_object_byte(short offset, short object_index, char value)
{
    track_header(object_index)[offset] = (uint8_t)value;
}

/* 0x116002 track_parameter_set */
void track_parameter_set(short offset, short object_index, short value)
{
    if (offset < first_word)
        set_object_byte(offset, object_index, (char)value);
    else
        be_write16(track_header(object_index) + offset, (uint16_t)value);
}

/* 0x115EC2 object_header_get */
short object_header_get(short offset, short track_index, short pattern_index)
{
    return track_parameter_get(offset, object_number(track_index, pattern_index));
}

/* 0x115F64 object_header_set */
void object_header_set(short offset, short track_index, short pattern_index, short value)
{
    track_parameter_set(offset, object_number(track_index, pattern_index), value);
}

/* 0x10A62C object_first_position */
long object_first_position(short object_index)
{
    const unsigned char *first = st_pointer((uint32_t)svc_15(header_size, object_index));
    long tick = (long)(be_read32(first) & tick_mask);
    return tick == tick_mask ? 0 : tick;
}

/* 0x1099DA seek_first_event_and_test_empty */
short seek_first_event_and_test_empty(short object_index)
{
    decode_at((uint32_t)svc_15(header_size, object_index));
    return (short)(position() >= tick_mask && !decoded(st_flags_ptr));
}

/* 0x10B21A copy_object_header */
short copy_object_header(short source, short destination)
{
    if (source == arrangement_object || destination == arrangement_object)
        be_write16(st_cell_pointer(st_loader_status_ptr), arrangement_status);

    const unsigned char *from = st_pointer((uint32_t)svc_15(0, source));
    unsigned char *target = st_pointer((uint32_t)svc_15(0, destination));
    /* Leave the destination's nine name bytes alone. */
    for (unsigned index = 0; index < name_start; ++index)
        target[index] = from[index];
    for (unsigned index = name_end; index < header_size; ++index)
        target[index] = from[index];
    return header_size;
}

/* 0x120D18 init_object_header_bytes */
void init_object_header_bytes(short object_index)
{
    /* The original initializer skips byte 0x25. */
    static const unsigned char defaults[] = {0x9c, '"', ' ', '9', '8'};
    unsigned char *header = track_header(object_index);
    const unsigned first = 0x20;
    const unsigned last = 0x26;
    const unsigned char final_value = 0x80;
    for (unsigned index = 0; index < sizeof defaults; ++index)
        header[first + index] = defaults[index];
    header[last] = final_value;
}

/* 0x121A80 clear_temporary_track_parameters */
void clear_temporary_track_parameters(void)
{
    track_parameter_set(delay_field, arrangement_object, 0);
    track_parameter_set(loop_field, arrangement_object, 0);
    track_parameter_set(ghost_field, arrangement_object, 0);
}

/* 0x1155C8 read_track_parameters */
void read_track_parameters(short object_index, void *settings)
{
    unsigned char *block = settings;
    short channel = (short)(track_parameter_get(channel_field, object_index) & channel_mask);
    if (!channel) {
        channel = 1;
        be_write16(block + edit_channel_enabled, 0);
    }
    be_write16(block + edit_channel, (uint16_t)channel);
    short grid = track_parameter_get(quantize_field, object_index);
    be_write16(block + edit_grid, (uint16_t)(grid > max_grid_index ? max_grid_index : grid));
    be_write16(block + edit_transpose, (uint16_t)track_parameter_get(transpose_field, object_index));
    be_write16(block + edit_velocity, (uint16_t)track_parameter_get(velocity_field, object_index));
    be_write16(block + edit_compression, (uint16_t)track_parameter_get(compression_field, object_index));
    be_write16(block + edit_low, (uint16_t)track_parameter_get(low_key_field, object_index));
    be_write16(block + edit_high, (uint16_t)track_parameter_get(high_key_field, object_index));
    be_write32(block + edit_delay, (uint32_t)track_parameter_get(delay_field, object_index));
    if (!be_read16(block + edit_high))
        be_write16(block + edit_limits_enabled, 0);
    if ((int16_t)be_read16(block + edit_range_first) < 1 || (int16_t)be_read16(block + edit_range_last) < 1) {
        be_write16(block + edit_range_first, 1);
        be_write16(block + edit_range_last, maximum_velocity);
    }
    be_write16(block + edit_scale, (uint16_t)track_parameter_get(scale_field, object_index));
}

static bool outside_key_range(int status, const unsigned char *block)
{
    if (!st_word(st_enable_limits_word))
        return false;
    if (status != poly_pressure && !(status == note_on && decoded(st_velocity_ptr)))
        return false;
    short key = decoded(st_note_ptr);
    return key < (int16_t)be_read16(block + edit_low) || key > (int16_t)be_read16(block + edit_high);
}

/* 0x108F8E apply_track_parameters_to_event
   Apply the enabled delay, channel, key limits, velocity scale and offset and
   port reset to the decoded event and write it back. */
void apply_track_parameters_to_event(void *settings)
{
    const unsigned char *block = settings;
    int status = decoded(st_status_ptr) & status_mask;
    if (st_word(st_enable_delay_word)) {
        uint32_t delayed = (uint32_t)position() + be_read32(block + edit_delay);
        set_position((long)delayed);
        clamp_event_position();
    }
    if (st_word(st_change_channel_word))
        set_decoded(st_status_ptr, status + st_word(st_channel_word));

    if (outside_key_range(status, block)) {
        delete_note_and_off();
        return;
    }
    short scale = st_word(st_velocity_scale_word);
    if (scale)
        scale_velocity(scale);
    if (st_word(st_enable_velocity_word) && (status == note_on || status == note_off) &&
        decoded(st_velocity_ptr) && decoded(st_note_ptr) && decoded(st_note_ptr) < reserved_note) {
        short velocity = (short)(decoded(st_velocity_ptr) + (int16_t)be_read16(block + edit_velocity));
        if (velocity < 1)
            velocity = 1;
        if (velocity > maximum_velocity)
            velocity = maximum_velocity;
        set_decoded(st_velocity_ptr, velocity);
    }
    if (st_word(st_reset_port_word))
        set_decoded(st_port_ptr, neutral_port);
    st_run_cursor(st_encode_callback);
}
