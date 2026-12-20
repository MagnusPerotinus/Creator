/* Layout of the parameter block used by read_track_parameters, process_track_data
   and normalize_track to fold track header settings into the events. */
#ifndef CREATOR_TRACK_SETTINGS_H
#define CREATOR_TRACK_SETTINGS_H

/* Byte offsets in the editor's parameter block. The delay is a long,
   the other values are words. Several flags follow the values. */
enum {
    edit_channel = 0,
    edit_grid = 2,
    edit_transpose = 4,
    edit_velocity = 6,
    edit_compression = 8,
    edit_low = 10,
    edit_high = 12,
    edit_delay = 14,
    edit_start = 18,
    edit_end = 22,
    edit_range_first = 26,
    edit_range_last = 28,
    edit_channel_enabled = 30,
    edit_grid_enabled = 32,
    edit_transpose_enabled = 34,
    edit_velocity_enabled = 36,
    edit_compression_enabled = 38,
    edit_limits_enabled = 40,
    edit_delay_enabled = 42,
    edit_use_range = 44,
    edit_ramp = 46,
    edit_reset_port = 48,
    edit_scale = 52
};

#endif
