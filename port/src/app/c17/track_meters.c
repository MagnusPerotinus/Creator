/* Track peaks share the loader's meter bank with the panel and sync indicators. */
#include "song_panel.h"

/* bank_a, bank_b: byte offsets of the two panel level words in the loader's
   meter bank (st_default_data_ptr), which starts with one level word per track.
   *_bias and the shifts scale raw levels to meter pixels; *_high is the level
   above which a meter is filled in the alternate fill style. external_sync: first song sync mode
   whose sync meter glides towards its target. */
enum {
    last_full_slot = 33, bank_a = 0x84, bank_b = 0x86, track_height = 23,
    panel_height = 71, side_height = 55, frame_offset = 62, external_sync = 3,
    track_bias = 13, panel_bias = 33, track_high = 34, panel_high = 79,
    secondary_high = 17, frame_high = 15, channel_header = 0x100
};

static unsigned char *peak_at(int slot)
{
    return atari_mem + st_track_peaks_byte + (short)(slot * 2);
}

static void draw_rows(void)
{
    short slot = arrange_column_slot(st_word(st_selected_pattern_word));
    short last = st_word(st_last_row_word);
    if (slot > last_full_slot && last >= tracks_per_pattern)
        slot = last_full_slot;
    st_put_word(st_meter_slot_word, slot);
    short previous = st_word(st_previous_slot_word);
    if (slot && slot != previous) {
        /* The original copies overlapping banks in increasing row order. */
        for (int row = 0; row <= last; ++row)
            be_write16(peak_at(slot + row), be_read16(peak_at(previous + row)));
        st_put_word(st_previous_slot_word, slot);
    }
    slot = st_word(st_previous_slot_word);
    unsigned char *live = st_cell_pointer(st_default_data_ptr) + slot * 2;
    st_put_word(st_meter_depth_word, st_word(st_text_cell_word));
    for (short row = 0; row <= last; ++row) {
        unsigned char *peak = peak_at(slot + row);
        short level = (short)be_read16(live + row * 2);
        if (!level && !be_read16(peak))
            continue;
        if (level) {
            be_write16(live + row * 2, 0);
            level = (short)((short)(level + track_bias) >> 2);
        }
        short bottom = (short)(st_word(st_track_y_word) + row * st_word(st_track_height_word));
        draw_level_meter((short)((short)be_read16(peak) < level), (short)(level > track_high), level, peak,
                         st_word(st_track_flags_x_word), bottom, track_height);
        if (!be_read16(peak))
            redraw_track_flags(row);
    }
}

static void draw_peak(enum st_cell peak, short level, int threshold, short left, short height)
{
    uint16_t old = be_read16(atari_mem + peak);
    draw_level_meter((short)(old < level), (short)(level > threshold), level, atari_mem + peak, left, st_word(st_meter_y_word), height);
}

static void draw_panel_levels(void)
{
    unsigned char *bank = st_cell_pointer(st_default_data_ptr);
    uint16_t combined = be_read16(bank + bank_a) | be_read16(bank + bank_b);
    if (combined || st_word(st_combined_peak_word)) {
        short level = 0;
        if (combined) {
            be_write16(bank + bank_b, 0);
            be_write16(bank + bank_a, 0);
            level = (short)((short)(combined + panel_bias) >> 1);
        }
        draw_peak(st_combined_peak_word, level, panel_high, (short)(st_word(st_track_flags_x_word) + 3), panel_height);
    }
    short level = decoded(st_stop_slot_ptr);
    if (level || st_word(st_secondary_peak_word)) {
        if (level) {
            set_decoded(st_stop_slot_ptr, 0);
            if (decoded(st_double_rate_ptr))
                level >>= 1;
        }
        draw_peak(st_secondary_peak_word, level < 2 ? 0 : level, secondary_high, st_word(st_meter_x_word), side_height);
    }
}

static void draw_sync_level(void)
{
    long mode = song_header_get(sync_offset);
    short request = decoded(st_header_request_ptr);
    uint16_t frame = be_read16(atari_mem + st_frame_peak_word);
    short left = (short)(st_word(st_meter_x_word) + frame_offset);
    if (request)
        set_decoded(st_header_request_ptr, 0);
    if (mode < external_sync) {
        if (request || frame)
            draw_peak(st_frame_peak_word, request < 3 ? 0 : request, frame_high, left, side_height);
        return;
    }
    /* External sync approaches its last target one pixel per refresh. */
    if (request)
        st_put_word(st_frame_target_word, request / 2);
    short target = st_word(st_frame_target_word);
    if (frame == target)
        return;
    frame = (uint16_t)(frame + (frame < target ? 1 : -1));
    st_put_word(st_frame_peak_word, frame);
    short baseline = st_word(st_baseline_word);
    draw_level_bar(left, (short)(st_word(st_meter_y_word) - baseline + 1), side_height, baseline, (short)frame);
}

/* 0x116D1E draw_track_meters */
void draw_track_meters(short panel_only)
{
    if (st_word(st_editor_open_word) || st_word(st_midi_panel_word)) {
        /* The results are discarded, as in the original. */
        for (short row = tracks_per_pattern; row; --row)
            object_header_get((short)(channel_header + 2 * row), st_word(st_selected_track_word), st_word(st_selected_pattern_word));
        if (!(st_word(st_midi_panel_word) & 1))
            return;
    } else if (!panel_only) {
        draw_rows();
    }
    st_put_word(st_meter_depth_word, st_word(st_baseline_word));
    draw_panel_levels();
    draw_sync_level();
}
