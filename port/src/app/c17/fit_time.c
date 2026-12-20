/* Fit Time shares the segment copy page. Positions are ticks, duration
   is measured in SMPTE subframes and tempo has four decimal places. */
#include "song_panel.h"

/* *_offset: longs in the page data (st_copy_source_word block); *_item: dialog objects; tempos are in
   1/10000 BPM (25-250 BPM); begin_insert/end_insert are object_edit_phase steps; a tempo event is pseudo
   event 1 (status 0x70) with a continuation record whose first word is tempo_extension. */
enum {
    start_offset = 12, end_offset = 16, duration_offset = 28, bpm_offset = 32,
    duration_item = 8, bpm_item = 10, insert_item = 11, apply_item = 12,
    minimum_bpm = 250000, maximum_bpm = 2500000, retry_limit = 500,
    maximum_end = tick_mask - first_bar - 2, subframes = 80,
    input_scale = 10, interval_scale = 50,
    fit_dialog = -17, fit_fields = 0x178, left_inset = 460,
    begin_insert = 0x101, end_insert = 2, tempo_status = 0x70, tempo_extension = 0xc000
};

static short frame_interval(void)
{
    return tick_interval(st_frame_rates_word, decoded(st_frame_format_ptr));
}

static long fit_value(const unsigned char *data, int offset)
{
    return (long)be_read32(data + offset);
}

/* When duration is fixed, first try changing the musical length.
   At the last representable position the duration must change instead. */
static void raise_tempo(unsigned char *data, bool fixed_time, long length, long duration)
{
    if (fixed_time) {
        uint32_t start = be_read32(data + start_offset);
        long end = (long)(start + 2u * (uint32_t)length);
        if (end <= maximum_end) {
            be_write32(data + end_offset, (uint32_t)end);
            return;
        }
    }
    be_write32(data + duration_offset, (uint32_t)(duration >> 1));
}

static void lower_tempo(unsigned char *data, bool fixed_time, long length, long duration)
{
    if (fixed_time) {
        long half = length >> 1;
        be_write32(data + end_offset, be_read32(data + start_offset) + (uint32_t)half);
        if (!half)
            be_write32(data + duration_offset, (uint32_t)duration + subframes);
    } else {
        be_write32(data + duration_offset, (uint32_t)duration * 2u);
    }
}

/* Compute the tempo that fits the range into the duration. Out of range, halve or double the length or
   duration (whichever the edited field leaves free) and try again. */
static void fit_tempo(unsigned char *data, const void *field)
{
    for (int attempt = 0; attempt < retry_limit; ++attempt) {
        if (attempt & 1)
            redraw_page_preserving_field(0);
        uint32_t start = be_read32(data + start_offset);
        long length = (long)(be_read32(data + end_offset) - start);
        if (length < 1) {
            length = st_long(st_bar_ticks_long);
            be_write32(data + end_offset, start + (uint32_t)length);
        }
        long duration = fit_value(data, duration_offset);
        if (duration < 1) {
            duration = 1;
            be_write32(data + duration_offset, 1);
        }

        long scaled = pc_lmul(length, frame_interval());
        long tempo = divide_four_decimals(scaled, (long)(2u * (uint32_t)duration), 0);
        be_write32(data + bpm_offset, (uint32_t)tempo);
        if (tempo >= minimum_bpm && tempo <= maximum_bpm)
            return;
        bool fixed_time = be_read16(field) == duration_item;
        if (tempo >= 0 && tempo < minimum_bpm)
            raise_tempo(data, fixed_time, length, duration);
        else
            lower_tempo(data, fixed_time, length, duration);
    }
}

/* 0x128898 recalculate_fittime_fields */
void recalculate_fittime_fields(long value, short index, void *field, void *page, long context)
{
    (void)value;
    (void)index;
    (void)page;
    (void)context;
    unsigned char *data = st_cell_pointer(st_page_data_long);
    if (be_read16(field) == bpm_item) {
        /* The two divisions truncate separately before the multiplication. */
        long tempo = pc_ldiv(fit_value(data, bpm_offset), input_scale);
        long duration = pc_ldiv(fit_value(data, duration_offset), input_scale);
        long length = scale_fraction(duration, tempo, frame_interval() * interval_scale);
        be_write32(data + end_offset, be_read32(data + start_offset) + (uint32_t)length);
    } else {
        fit_tempo(data, field);
    }
    redraw_page_preserving_field(0);
}

/* Insert a tempo event with the fitted tempo at the range start, then move the range on by its length
   so the next Insert continues after it. */
static bool insert_tempo(short object)
{
    new_track(object);
    if (object_edit_phase(begin_insert, 0, object))
        return false;

    /* The head carries the low two digits. The continuation carries
       the remaining digits as a big-endian word. */
    set_decoded(st_status_ptr, tempo_status);
    set_decoded(st_note_ptr, 1);
    set_decoded(st_flags_ptr, 0);
    set_position((long)((uint32_t)st_long(st_copy_start_long) + first_bar));
    write_extended_event_value((short)pc_lmod(st_long(st_fit_tempo_long), tempo_scale));
    unsigned char *event = st_pointer(st_cursor_value());
    svc_21(event, event + 2 * record_size);
    st_run_cursor(st_encode_callback);
    unsigned char *extension = event + record_size;
    be_write16(extension, tempo_extension);
    be_write16(extension + 2, 0);
    be_write16(extension + 4, (uint16_t)pc_ldiv(st_long(st_fit_tempo_long), tempo_scale));
    svc_1E(st_cell_pointer(st_object_events_ptr));
    object_edit_phase(end_insert, 0, object);
    if (st_word(st_editor_open_word) == 1)
        redraw_editor();

    uint32_t end = (uint32_t)st_long(st_copy_end_long);
    uint32_t length = end - (uint32_t)st_long(st_copy_start_long);
    st_put_long(st_copy_start_long, (long)end);
    st_put_long(st_copy_end_long, (long)(end + length));
    return true;
}

/* 0x1289FE run_fittime_calculator */
void run_fittime_calculator(void)
{
    short object = current_object_number();
    for (;;) {
        st_put_word(st_page_change_word, 1);
        st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)recalculate_fittime_fields);
        short item = run_dialog_at(fit_dialog, 0, 0, atari_mem + st_value_keys_words + fit_fields,
                                   atari_mem + st_copy_source_word, (short)(st_word(st_work_x_word) + left_inset),
                                   (short)(st_word(st_work_y_word) + 3), 4);
        if (item != insert_item) {
            if (item == apply_item) {
                song_header_set(tempo_offset, st_long(st_fit_tempo_long));
                set_tempo_from_header();
            }
            st_put_word(st_screen_flags_word, st_word(st_screen_flags_word) | 4);
            return;
        }
        if (!insert_tempo(object))
            return;
    }
}
