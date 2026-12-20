/* Normalize track parameters into events before merging two tracks.
   The parameter block is the same unaligned editor data used by track.c. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"
#include "track_settings.h"

enum {
    first_bar = 0x1e00,
    quarter = 192,              /* ticks per quarter note; longer grids are halved */
    swing_center = 0x300,       /* st_preview_value_word value for no swing */
    swing_bits = 0x70,
    channel_mask = 15,
    port_mask = 0xe0,           /* port bits of the channel byte (track parameter 3) */
    velocity_steps = 500,       /* resolution of the velocity ramp */
    smooth_mode = 1,            /* st_operation_word quantize modes */
    release_mode = 3,
    all_events = 5,
    sysex = 0xf0,
    yamaha = 0x43,              /* Yamaha manufacturer id; its device channel follows the track */
    sysex_flags = 0x70,
    relocate_once = 0x100,
    relocate_default = 0xb00,
    edit_in_place = -2          /* normalize_track other: normalize the open track on its own */
};

static short setting(const unsigned char *block, int offset)
{
    return (short)be_read16(block + offset);
}

/* 0x11866C transpose_track_selection */
void transpose_track_selection(short use_range, long first_tick, long last_tick, void *event, short transpose_amount)
{
    uint32_t saved = st_cursor_value();
    if (!use_range) {
        first_tick = 0;
        last_tick = tick_mask;
    }
    if (last_tick > tick_mask)
        last_tick = tick_mask;
    /* Shift up to the highest usable note first. Octave wrapping at
       the pitch limits makes the two passes significant. */
    short highest = transpose_notes_range(0, first_tick, last_tick, event, 0);
    short headroom = (short)(reserved_note - 1 - highest);
    transpose_notes_range(1, first_tick, last_tick, event, headroom);
    transpose_notes_range(1, first_tick, last_tick, event, (short)(transpose_amount - headroom));
    decode_at(saved);
}

/* Turn off settings whose value is neutral, then copy the enable flags and
   values into the loader words used by apply_track_parameters_to_event. */
static void configure_edit(unsigned char *block)
{
    if (!be_read32(block + edit_delay))
        be_write16(block + edit_delay_enabled, 0);
    if (!setting(block, edit_transpose))
        be_write16(block + edit_transpose_enabled, 0);
    if (!setting(block, edit_compression))
        be_write16(block + edit_compression_enabled, 0);
    if (!setting(block, edit_velocity))
        be_write16(block + edit_velocity_enabled, 0);
    if (!setting(block, edit_high))
        be_write16(block + edit_limits_enabled, 0);
    st_put_word(st_enable_delay_word, setting(block, edit_delay_enabled));
    short channel = setting(block, edit_channel);
    if (channel < 1 || !setting(block, edit_channel_enabled)) {
        st_put_word(st_change_channel_word, 0);
        be_write16(block + edit_channel_enabled, 0);
    } else {
        st_put_word(st_change_channel_word, 1);
        st_put_word(st_channel_word, (channel - 1) & channel_mask);
    }
    st_put_word(st_enable_transpose_word, setting(block, edit_transpose_enabled));
    st_put_word(st_enable_limits_word, setting(block, edit_limits_enabled));
    st_put_word(st_velocity_scale_word, setting(block, edit_compression_enabled) ? setting(block, edit_compression) : 0);
    st_put_word(st_enable_velocity_word, setting(block, edit_velocity_enabled));
    st_put_word(st_reset_port_word, setting(block, edit_reset_port));
}

struct selection {
    bool limited;
    long start;
    long end;
    short initial;
    short final;
    short next;
};

static long clamp(long value, long low, long high)
{
    if (value < low)
        return low;
    return value > high ? high : value;
}

static void velocity_ramp(struct selection *range)
{
    short first = range->initial;
    short last = range->final;
    if (!range->limited || range->end <= range->start) {
        /* Without a time range the editor steps once per attack. */
        int step = (first < last) - (first > last);
        set_decoded(st_velocity_ptr, range->next);
        if (range->next != last)
            range->next = (short)(range->next + step);
        return;
    }
    long fraction = pc_ldiv(pc_lmul(position() - range->start, velocity_steps), range->end - range->start);
    long change = pc_ldiv(pc_lmul(fraction, (short)(last - first)), velocity_steps);
    short velocity = (short)(first + (short)change);
    set_decoded(st_velocity_ptr, (short)clamp(velocity, 1, maximum_velocity));
}

struct timing {
    long grid;
    long carry;
    long swing;
};

/* Quantize the event at the cursor. Smooth mode carries half of each correction
   (at most a quarter grid) into the next note; swing alternates its sign per note. */
static void quantize_selected(struct timing *timing)
{
    int operation = st_word(st_operation_word);
    if (!(starts_note() || operation == all_events || (operation == release_mode && ends_note())))
        return;
    long grid = timing->grid;
    long delta = quantize_cursor_position(grid, timing->carry + grid / 2, 1);
    long limit = grid / 4;
    timing->carry = operation == smooth_mode ? clamp((delta + timing->carry) / 2, -limit, limit) : 0;
    timing->swing = -timing->swing;
    timing->carry += timing->swing * (position() & swing_bits);
    st_run_cursor(st_decode_callback);
}

static void process_event(unsigned char *block, struct selection *range, struct timing *timing)
{
    int status = decoded(st_status_ptr) & status_mask;
    if (setting(block, edit_grid_enabled))
        quantize_selected(timing);
    if (setting(block, edit_ramp) && status == note_on && decoded(st_velocity_ptr) &&
        decoded(st_note_ptr) != 0 && decoded(st_note_ptr) < reserved_note)
        velocity_ramp(range);

    if (status == sysex) {
        if (decoded(st_note_ptr) == yamaha) {
            set_decoded(st_velocity_ptr, st_word(st_channel_word) + (decoded(st_velocity_ptr) & sysex_flags));
            st_run_cursor(st_encode_callback);
        }
    } else if (status == note_on && decoded(st_velocity_ptr)) {
        /* Search by the original note and channel even after changing them.
           A release will be visited again in the list and skipped then. */
        uint32_t saved = st_cursor_value();
        short pitch = decoded(st_note_ptr);
        short original = decoded(st_status_ptr);
        apply_track_parameters_to_event(block);
        set_decoded(st_note_ptr, pitch);
        set_decoded(st_status_ptr, original);
        if (svc_1D())
            apply_track_parameters_to_event(block);
        st_set_cursor(saved);
    } else if (status > note_on) {
        apply_track_parameters_to_event(block);
    }
}

/* 0x108B44 process_track_data */
void process_track_data(short object, void *settings)
{
    if (object_edit_phase(1, 0, object))
        return;
    unsigned char *block = settings;
    st_put_word(st_skip_extensions_word, 1);
    configure_edit(block);
    struct selection range = {
        setting(block, edit_use_range) != 0,
        (long)(be_read32(block + edit_start) + first_bar),
        (long)(be_read32(block + edit_end) + first_bar),
        setting(block, edit_range_first), setting(block, edit_range_last), setting(block, edit_range_first)
    };
    long grid = (short)be_read16(atari_mem + st_grid_ticks_word + setting(block, edit_grid) * 2);
    if (grid > quarter)
        grid /= 2;
    struct timing timing = {grid, 0, clamp((short)(st_word(st_preview_value_word) - swing_center), -2, 2)};
    st_put_word(st_operation_word, st_word(st_selected_mode_word));
    st_put_word(st_event_mode_word, 1);
    if (st_word(st_enable_transpose_word))
        transpose_track_selection(setting(block, edit_use_range), range.start, range.end,
                                  st_pointer(st_cursor_value()), setting(block, edit_transpose));
    st_put_word(st_enable_transpose_word, 0);
    do {
        if (range.limited && position() < range.start)
            continue;
        if (range.limited && position() >= range.end)
            break;
        process_event(block, &range, &timing);
    } while (!check_panic_key());

    set_decoded(st_relocate_ptr, relocate_once);
    svc_22(object);
    svc_1E(st_cell_pointer(st_object_events_ptr));
    set_decoded(st_relocate_ptr, relocate_default);
    object_edit_phase(2, 0, object);
}

/* 0x11532A normalize_track */
void normalize_track(short object, short other)
{
    enum {
        channel = 3, transpose = 5, velocity = 6, compression = 7,
        low_key = 9, high_key = 10, delay = 16, frame_size = 82
    };
    static const struct {
        short parameter;
        int flag;
    } fields[] = {
        {channel, edit_channel_enabled}, {transpose, edit_transpose_enabled},
        {velocity, edit_velocity_enabled}, {compression, edit_compression_enabled},
        {delay, edit_delay_enabled}
    };
    short output = track_parameter_get(channel, object);
    if (other == edit_in_place)
        open_object_in_editor(object);

    unsigned char block[frame_size] = {0};
    for (unsigned index = 0; index < sizeof fields / sizeof fields[0]; ++index)
        be_write16(block + fields[index].flag, 1);
    be_write16(block + edit_limits_enabled, 1);
    read_track_parameters(object, block);
    /* Common settings can stay on the combined header. Fold only the
       differing settings into the events, then clear the applied fields. */
    if (other >= 0) {
        for (unsigned index = 0; index < sizeof fields / sizeof fields[0]; ++index) {
            short field = fields[index].parameter;
            if (track_parameter_get(field, other) == track_parameter_get(field, object))
                be_write16(block + fields[index].flag, 0);
        }
    }
    process_track_data(object, block);
    if (setting(block, edit_channel_enabled) && other != edit_in_place)
        track_parameter_set(channel, object, (short)(output & port_mask));
    if (setting(block, edit_transpose_enabled))
        track_parameter_set(transpose, object, 0);
    if (setting(block, edit_velocity_enabled))
        track_parameter_set(velocity, object, 0);
    if (setting(block, edit_compression_enabled))
        track_parameter_set(compression, object, 0);
    track_parameter_set(low_key, object, 0);
    track_parameter_set(high_key, object, 0);
    if (setting(block, edit_delay_enabled))
        track_parameter_set(delay, object, 0);
    if (other == edit_in_place && object_has_data(object))
        set_track_name_tag(object, atari_mem + st_normal_text);
}
