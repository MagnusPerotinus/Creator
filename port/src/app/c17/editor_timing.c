/* Tempo and SMPTE references occupy a header and one six-byte continuation. */
#include "song_panel.h"

/* sync_object: object 5 holds the tempo/sync references; its header byte 6 (sync_parameter) = 99
   means the list may be retimed without asking. Status 0x70 note 1 is a tempo event, note 55 a time
   signature. */
enum {
    sync_object = 5, sync_parameter = 6, sync_unlocked = 99, reference_class = 0x70,
    tempo_note = 1, signature_note = 55, signature_flag = 8, pair_bytes = 2 * record_size,
    extended_scale = 10000, no_tempo_limit = 0x40000000
};

static const uint32_t extension_bit = UINT32_C(0x80000000);

static bool is_tempo(void)
{
    return !decoded(st_flags_ptr) && (decoded(st_status_ptr) & status_mask) == reference_class
           && decoded(st_note_ptr) == tempo_note;
}

/* 0x109C00 insert_signature_event_pair: write a time signature event (and its continuation) at
   `address`, opening a gap unless check_position is set and the event there has that tick; more than 255
   beats sets signature_flag in the continuation. */
void insert_signature_event_pair(long address, long tick, short beats, short unit, short check_position)
{
    if (tick <= first_bar)
        tick = 0;
    uint32_t event = (uint32_t)address;
    decode_at(event);
    if (!check_position || (tick >= first_bar && tick != position())) {
        if (check_position) {
            event += pair_bytes;
            st_set_cursor(event);
        }
        svc_21(st_pointer(event), st_pointer(event + pair_bytes));
    }
    set_decoded(st_status_ptr, reference_class | (unit & channel_mask));
    set_decoded(st_note_ptr, signature_note);
    set_decoded(st_velocity_ptr, beats & maximum_velocity);
    set_position(tick);
    write_marked_event_pair((long)event);
    if (beats > UINT8_MAX)
        *st_pointer(event + record_size) |= signature_flag;
    st_set_cursor(event);
}

/* 0x1284BA offset_sync_extension_events */
void offset_sync_extension_events(long delta)
{
    for (;;) {
        st_run_cursor(st_decode_callback);
        if (position() >= tick_mask && !decoded(st_flags_ptr))
            return;
        if (is_tempo()) {
            if (next_event())
                return;
            if (decoded(st_flags_ptr)) {
                unsigned char *event = st_pointer(st_cursor_value());
                uint32_t tick = be_read32(event) & ~extension_bit;
                be_write32(event, extension_bit | (tick + (uint32_t)delta));
            }
        }
        st_set_cursor(st_cursor_value() + record_size);
    }
}

struct sync_reference_data {
    long start, tempo, offset;
    short step, rate, whole, fraction;
};

static struct sync_reference_data begin_reference(long start, long tempo, long offset)
{
    struct sync_reference_data ref = {
        start, tempo, offset, st_word(st_grid_ticks_word),
        tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr)),
        (short)pc_ldiv(tempo, tempo_scale), (short)pc_lmod(tempo, tempo_scale)
    };
    set_position(start);
    set_decoded(st_port_ptr, neutral_port);
    set_decoded(st_status_ptr, reference_class);
    set_decoded(st_note_ptr, tempo_note);
    set_decoded(st_flags_ptr, 0);
    return ref;
}

static void write_reference(const struct sync_reference_data *ref, unsigned char *event, bool append)
{
    long elapsed = position() - ref->start;
    long frames = 0;
    if (elapsed || !append)
        frames = divide_four_decimals(pc_lmul(elapsed, ref->rate), ref->tempo * 2, 0);
    be_write32(event, extension_bit | ((uint32_t)frames + (uint32_t)ref->offset));
    be_write16(event + 4, (uint16_t)ref->whole);
    set_position(position() + ref->step);
}

/* 0x128542 retime_sync_reference_events: rewrite the tempo event pairs from the cursor on: one per
   grid step from `start`, each with `tempo` and the frame time it gives (after an alert unless the
   list is unlocked). */
void retime_sync_reference_events(long start, long tempo, long offset)
{
    if (object_edit_phase(1, 0, sync_object))
        return;
    if (track_parameter_get(sync_parameter, sync_object) == sync_unlocked
        || alert_from_text(1, atari_mem + st_note_off_text + 2) == 2) {
        struct sync_reference_data ref = begin_reference(start, tempo, offset);
        do {
            set_decoded(st_velocity_ptr, ref.fraction);
            st_run_cursor(st_encode_callback);
            if (next_event())
                break;
            write_reference(&ref, st_pointer(st_cursor_value()), false);
        } while (!next_event());
    }
    object_edit_phase(2, 0, sync_object);
}

/* 0x12AD0C find_tempo_event: the tempo of the first tempo event from `start`; 0 if none. Its sync
   time goes to st_tempo_event_limit_long. */
long find_tempo_event(long start)
{
    st_put_long(st_tempo_event_limit_long, no_tempo_limit);
    while (!is_tempo() || position() < start) {
        if (next_event())
            return 0;
    }
    const unsigned char *extension = st_pointer(st_cursor_value() + record_size);
    uint32_t packed = be_read32(extension);
    if (!(packed & extension_bit))
        return read_extended_event_value() * extended_scale;
    st_put_long(st_tempo_event_limit_long, (long)(packed & ~extension_bit));
    return (short)be_read16(extension + 4) * tempo_scale + decoded(st_velocity_ptr);
}

/* 0x12AF54 write_tempo_events: append tempo events (two records each, svc_2B) every grid step from
   `start` to `end`. */
void write_tempo_events(long start, long end, long tempo, long offset)
{
    struct sync_reference_data ref = begin_reference(start, tempo, offset);
    set_decoded(st_velocity_ptr, ref.fraction);
    do {
        svc_2B();
        svc_2B();
        uint32_t tail = be_read32(st_cell_pointer(st_events_end_ptr));
        write_reference(&ref, st_pointer(tail - record_size), true);
    } while (position() <= end);
}
