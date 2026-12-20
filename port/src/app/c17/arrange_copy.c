/* Flatten a column into one destination pattern. Each occurrence
   contributes the intersection of its own interval and the selection. */
#include "arrange_commands.h"

enum {
    copy_dialog = -8,           /* negative: entry 8 of the program's own tree table, not the resource */
    dialog_left = 360,
    dialog_top = 30,
    dialog_fields = 6,
    accepted = -99,             /* field page result for the Return key */
    copy_button = 11,
    default_pattern = 11,
    word_bits = 16,
    default_end = 0xc00,        /* 4 bars of 768 ticks */
    first_track_row = 64,
    pattern_limit = 100,
    record_object = 1,          /* the record buffer, used here as work space */
    name_offset = 22,           /* object header offset of the track name */
    name_length = 8,
    channel_parameter = 3,      /* object header byte 3: port (bits 5-7) and channel */
    loop_parameter = 18,        /* object header word 0x12: loop */
    release_limit = 0xffff0,
    begin_edit = 1,
    end_edit = 2
};

/* 0x10C314 arrange_copy_command */
void arrange_copy_command(void)
{
    if (!st_word(st_arrange_destination_word)) {
        /* First use: destination pattern 11, last track 16, 0xC00 (4 bars) in the end's low word. */
        st_put_word(st_arrange_destination_word, default_pattern);
        uint32_t previous = (uint16_t)st_long(st_arrange_end_long);
        be_write32(atari_mem + st_arrange_end_long, previous << word_bits | default_end);
        st_put_word(st_arrange_last_word, tracks_per_pattern - 1);
    }
    if (check_edit_allowed())
        return;
    short result = run_dialog_at(copy_dialog, 0, 0, atari_mem + st_range_fields_words, atari_mem + st_arrange_start_long,
                                 (short)(st_word(st_work_x_word) + dialog_left), (short)(st_word(st_work_y_word) + dialog_top),
                                 dialog_fields);
    if (result != accepted && result != copy_button)
        return;
    copy_saved_screen_area();
    st_put_word(st_selected_pattern_word, 0);
    st_put_word(st_redraw_depth_word, 1);
    change_pattern(st_word(st_arrange_destination_word));
    for (short track = st_word(st_arrange_first_word); track <= st_word(st_arrange_last_word); ++track) {
        st_put_word(st_arrange_copy_mode_word, 0);
        arrange_copy(st_word(st_arrange_source_word), track, st_word(st_arrange_destination_word),
                     st_long(st_arrange_start_long) + first_bar, st_long(st_arrange_end_long) + first_bar);
        redraw_track_list_rows((short)(track + first_track_row));
    }
    save_page_screen();
}

static short prepare_header(short source, short target)
{
    bool replacing = object_has_data(target) != 0;
    copy_object_header(replacing ? target : source, record_object);
    copy_object_header(record_object, 0);
    /* Committing moves the previous destination to the undo slot. */
    return replacing ? undo_object : source;
}

/* Same channel as the destination: copy. Otherwise ask once per track (alert button 1 = skip). */
static bool include_channel(short source)
{
    short channel = track_parameter_get(channel_parameter, source);
    if (channel == track_parameter_get(channel_parameter, record_object))
        return true;
    if (!st_word(st_arrange_copy_mode_word))
        st_put_word(st_arrange_copy_mode_word, alert_from_text(2, atari_mem + st_mixed_channels_byte));
    return st_word(st_arrange_copy_mode_word) != 1;
}

/* Move the source events in [start, stop) by the column offset into the work copy. */
static void append_events(long start, long stop)
{
    st_put_word(st_segment_copy_word, 0);
    st_put_long(st_note_start_long, st_long(st_tick_offset_long));
    st_put_long(st_note_end_long, release_limit);
    do {
        if (decoded(st_flags_ptr))
            continue;
        long tick = position();
        if (tick >= stop)
            break;
        if (tick >= start) {
            long moved = tick + st_long(st_note_start_long);
            if (moved < 0 || moved > last_position)
                break;
            set_position(moved);
            set_note_length();
        }
    } while (!next_event());
}

static bool copy_occurrence(short track, short target, long begin, long end, short *name_source)
{
    short pattern = decoded(st_note_ptr);
    unsigned char offset[sizeof(uint32_t)];
    prepare_arrange_pattern_offset(offset);
    long start = (long)be_read32(offset) + first_bar;
    long stop = st_long(st_pattern_length_long) + start;
    long shift = st_long(st_tick_offset_long);
    if (start + shift < begin)
        start = begin - shift;
    if (stop + shift > end)
        stop = end - shift;

    short source = object_number(track, pattern);
    if (!object_has_data(source))
        return true;
    decode_at((uint32_t)svc_15(object_header, source));
    if (position() < tick_mask || decoded(st_flags_ptr)) {
        if (!*name_source)
            *name_source = prepare_header(source, target);
        if (include_channel(source))
            append_events(start, stop);
    }
    return !check_edit_allowed();
}

/* Keep the work buffer as the destination track (svc 0x0B), give it the source's name and the
   copy tag, sort it (svc 0x1E) and switch its loop off. */
static void finish_copy(short target, short name_source)
{
    if (!svc_0B(target)) {
        char *name = (char *)st_pointer((uint32_t)svc_15(name_offset, name_source));
        name[name_length] = 0;
        char *destination = (char *)st_pointer((uint32_t)svc_15(name_offset, target));
        pc_strcpy(destination, name);
        set_track_name_tag(target, atari_mem + st_arrcopy_text);
        svc_1E(st_pointer((uint32_t)svc_15(object_header, target)));
    }
    track_parameter_set(loop_parameter, target, 0);
}

/* 0x10C3EC arrange_copy */
void arrange_copy(short column, short track, short destination, long begin, long end)
{
    short target = object_number(track, destination);
    if (object_first_position(target) && alert_from_text(2, atari_mem + st_replace_track_byte) == 2)
        return;
    if (object_edit_phase(begin_edit, 0, arrange_object))
        return;
    set_decoded(st_move_depth_ptr, 1);
    renew_song_and_wait_for_header(0, 0);
    short name_source = 0;
    bool complete = true;
    do {
        uint32_t saved = st_cursor_value();
        if (!decoded(st_flags_ptr) && decoded(st_status_ptr) == (short)(column + pattern_status) &&
            decoded(st_note_ptr) < pattern_limit && !copy_occurrence(track, target, begin, end, &name_source)) {
            complete = false;
            break;
        }
        st_set_cursor(saved);
    } while (!next_event());
    if (complete)
        finish_copy(target, name_source);
    set_decoded(st_move_depth_ptr, 0);
    object_edit_phase(end_edit, 0, arrange_object);
}
