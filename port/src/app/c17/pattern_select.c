/* Pattern selection, two-digit entry and shortcuts in the Arrange list. */
#include "pattern_panel.h"

enum {
    last_paired_pattern = 98,   /* highest pattern allowed while st_last_row_word >= 16 */
    record_count = 20,          /* dongle_low_byte arguments for the record base check */
    record_challenge = 30,
    decimal_base = 10,
    pattern_number_item = 0x6c, /* main tree object showing the pattern number */
    digit_interval = 120,       /* st_digit_timeout_word count in which a second digit may follow */
    bookmark_count = 11,
    clear_prompt_offset = 6,    /* offset of the clear-bank alert in the st_original_text block */
    special_event = 0x70,       /* status nibble of Creator's own (non-MIDI) events */
    controller_event = 0xb0,
    /* Special events 58..67 except 64 are, like controllers, checked for a continuation record. */
    first_extended = 58,
    last_extended = 67,
    single_value = 64
};

/* 0x11F748 change_pattern */
void change_pattern(short pattern)
{
    select_pattern(pattern, 0);
}

static short show_pattern(short pattern, short source_field)
{
    draw_main_field_value(pattern, 1, pattern_number_item, 0);
    if (source_field && st_word(st_mouse_buttons_word)) {
        short result = draw_pattern_name_by_number(st_word(st_selected_pattern_word));
        st_put_word(st_redraw_tracks_word, 1);
        return result;
    }

    st_run_cursor(st_decode_callback);
    if (!st_word(st_arrange_view_word)) {
        short top = (short)(st_word(st_arrange_y_word) + st_word(st_cursor_row_word) * st_word(st_font_height_word));
        draw_pattern_name(1, decoded(st_note_ptr), st_word(st_arrange_x_word), top);
    }
    st_run_cursor(st_decode_callback);
    redraw_track_list();
    return redraw_parameter_column();
}

/* 0x11F752 select_pattern */
void select_pattern(short pattern, short source_field)
{
    if (st_word(st_last_row_word) >= tracks_per_pattern && pattern > last_paired_pattern)
        pattern = last_paired_pattern;
    if (pattern != st_word(st_selected_pattern_word)) {
        st_put_word(st_selected_pattern_word, pattern);
        if (source_field != silent_selection) {
            hide_mouse();
            restore_mouse_shape(show_pattern(pattern, source_field));
        }
    }

    /* Even a silent or repeated selection updates the loader and meter. */
    short current = st_word(st_selected_pattern_word);
    short track = st_word(st_selected_track_word);
    set_decoded(st_active_pattern_ptr, current);
    set_decoded(st_active_track_ptr, track);
    set_decoded(st_selected_object_ptr, object_number(track, current));
    st_put_word(st_meter_slot_word, arrange_column_slot(current));
    if (!decoded(st_run_ptr))
        st_put_word(st_record_base_word, dongle_low_byte(record_count, record_challenge, 0) - 3);
}

/* 0x121AA6 confirm_clear_pattern_bank */
void confirm_clear_pattern_bank(void)
{
    if (alert_from_text(1, atari_mem + st_original_text + clear_prompt_offset) != 2)
        return;

    show_busy_mouse();
    short first = first_object_in_track_bank(st_word(st_selected_pattern_word));
    for (int track = tracks_per_pattern - 1; track >= 0; --track)
        select_object_for_edit((short)(first + track));
    show_arrow_mouse();
    refresh_object_and_redraw();
    st_put_word(st_redraw_depth_word, 1);
    st_put_word(st_redraw_tracks_word, 1);
}

/* 0x121B00 require_selected_pattern */
short require_selected_pattern(void)
{
    if (st_word(st_selected_pattern_word))
        return 1;
    alert_from_text(1, atari_mem + st_select_pattern_byte);
    return 0;
}

/* 0x12213E enter_pattern_digit
   The first digit selects pattern 0..9; a second digit before the timeout makes a two-digit number. */
void enter_pattern_digit(short digit)
{
    if (decoded(st_recording_ptr))
        return;
    if (st_word(st_digit_timeout_word)) {
        st_put_word(st_digit_timeout_word, 0);
        change_pattern((short)(st_word(st_first_digit_word) * decimal_base + digit));
    } else {
        st_put_word(st_digit_timeout_word, digit_interval);
        st_put_word(st_first_digit_word, digit);
        change_pattern(digit);
    }
    if (!decoded(st_run_ptr))
        st_put_word(st_refresh_pending_word, 1);
}

/* 0x122C68 access_arrange_bookmark
   Stores the arrange cursor as an offset in bookmark index (0..10), or moves the cursor to it. */
void access_arrange_bookmark(short store, short index)
{
    if (index < 0 || index >= bookmark_count)
        return;
    unsigned char *bookmark = atari_mem + st_bookmark_byte + index * sizeof(uint32_t);
    uint32_t start = st_address(arrange_events());
    if (store) {
        be_write32(bookmark, st_cursor_value() - start);
    } else {
        int32_t offset = (int32_t)be_read32(bookmark);
        st_set_cursor(start);
        while ((int32_t)(st_cursor_value() - start) < offset) {
            if (check_panic_key())
                break;
        }
        st_run_cursor(st_decode_callback);
        locators_to_arrange_entry(1);
    }
    redraw_editor();
}

/* 0x106F16 handle_extended_event_column_key
   For an event followed by a continuation record, scans the matching event column (Shift kept)
   and returns 1; otherwise returns 0 with the cursor unchanged. */
short handle_extended_event_column_key(void)
{
    st_run_cursor(st_decode_callback);
    if (decoded(st_flags_ptr))
        return 0;
    int type = decoded(st_status_ptr) & status_mask;
    if (type == special_event) {
        short number = decoded(st_note_ptr);
        if (number < first_extended || number > last_extended || number == single_value)
            return 0;
    } else if (type != controller_event) {
        return 0;
    }

    uint32_t saved = st_cursor_value();
    next_event();
    if (!decoded(st_flags_ptr)) {
        decode_at(saved);
        return 0;
    }
    short column = st_word(st_event_column_word);
    st_put_word(st_event_column_word, 1);
    st_put_word(st_event_keys_word, st_word(st_event_keys_word) & shift_keys);
    scan_matching_event_column(st_word(st_event_keys_word));
    if (st_word(st_event_keys_word))
        st_set_cursor(saved);
    else
        cursor_to_event_head();
    st_put_word(st_event_column_word, column);
    return 1;
}
