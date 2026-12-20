/* Track quantization. Creator carries a fraction of the last correction
   into the next grid decision and alternates the preview swing per event. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

enum {
    quarter = 192,              /* ticks per quarter note */
    adaptive_limit = 127,       /* adaptive quantize falls back to plain above this grid */
    /* Quantize operations (st_operation_word); above humanize they are note length operations. */
    adaptive = 1,
    partial = 2,
    include_releases = 3,
    keep_filter = 5,
    humanize = 9,
    preview_center = 0x300,     /* st_preview_value_word without swing */
    swing_mask = 0x70,
    random_max = 0x7fff,        /* XBIOS Random() is reduced to 15 bits */
    percent = 100,
    first_bar = 7680,           /* song position of bar 1 (0x1E00) */
    snap_distance = 36,         /* events this close before bar 1 are moved onto it */
    /* Track parameter 4 (quantize): 10 is straight, values above 10 are groove page + 11. */
    straight = 10,
    reset_grid = 99,            /* quantize_current_track argument: reset to straight, no groove */
    first_unscaled = 8,
    groove_field = 8,           /* track parameter holding the groove setting */
    menu_delay = 1000,
    groove_dialog = 26,         /* resource tree of the groove dialog */
    apply_button = 15,          /* its exit button that applies the groove */
    normal_fields = 8,
    extended_fields = 10,
    extended_keys = 10,         /* Alternate + left Shift opens the dialog with two extra fields */
    refresh_tracks = 5
};

static long clamp_offset(long value, long limit)
{
    if (value > limit)
        return limit;
    return value < -limit ? -limit : value;
}

/* Moves one event to the grid (with partial capture/residual); returns the carry for the next
   event, which adaptive and partial modes accumulate from the moves. */
static long quantize_attack(short mode, short operation, long ticks, long half, long carry)
{
    if (mode)
        shift_note_by_offset();
    long target = pc_lmul(pc_ldiv(position() + carry + half, ticks), ticks);
    if (operation == partial) {
        /* Both the distance test and the product use signed ST words. */
        int difference = (short)target - (short)position();
        short distance = (short)difference;
        if (distance < 0)
            distance = (short)-distance;
        if (distance > st_word(st_capture_word)) {
            st_run_cursor(st_encode_callback);
            return carry;
        }
        target -= (short)(difference * st_word(st_residual_word)) / percent;
    }
    long delta = move_event_keep_length(target);
    return operation == adaptive || operation == partial ? carry + delta : 0;
}

static void quantize_list(short object, short mode, short ticks, short operation)
{
    if (seek_first_event_and_test_empty(object))
        return;
    uint32_t first = st_cursor_value();
    if (operation <= 4 && (decoded(st_status_ptr) & status_mask) != note_on && check_panic_key())
        return;
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return;

    show_busy_mouse();
    short swing = (short)clamp_offset((short)(st_word(st_preview_value_word) - preview_center), 2);
    long half = pc_ldiv(ticks, 2);
    long limit = pc_ldiv(ticks, 4);
    long carry = 0;
    if (operation == adaptive && ticks > adaptive_limit)
        operation = 0;
    st_put_word(st_operation_word, operation == humanize ? 0 : operation);
    do {
        if (operation < humanize) {
            if (!decoded(st_flags_ptr)) {
                carry = quantize_attack(mode, operation, ticks, half, carry);
                carry = clamp_offset(pc_ldiv(carry, 2), limit);
            }
        } else if (operation == humanize) {
            st_run_cursor(st_decode_callback);
            long offset = pc_ldiv(pc_lmul(ticks, Random() & random_max), random_max);
            carry = position() + offset - half;
            move_event_keep_length(carry);
        } else {
            quantize_cursor_note_length(ticks, half);
        }
        swing = (short)-swing;
        carry += swing * (position() & swing_mask);
    } while (!check_panic_key());
    if ((short)svc_30(st_pointer(first)))
        set_decoded(st_end_notes_ptr, object);
    hide_mouse();
    graf_mouse(0, NULL);
}

/* 0x10AA40 quantize_events
   Grids above a quarter are halved for operations below 8. An empty object during recording
   or external sync quantizes object 1 instead. */
void quantize_events(short object, short mode, short ticks, short operation)
{
    if (ticks > quarter && operation < first_unscaled)
        ticks /= 2;
    st_put_word(st_event_mode_word, mode);
    if (!object_has_data(object) && (decoded(st_external_sync_ptr) || decoded(st_recording_ptr)))
        object = 1;

    uint32_t saved = st_cursor_value();
    save_restore_filter_flags(1, (short)(operation != keep_filter));
    st_put_word(st_skip_extensions_word, 1);
    st_put_word(st_skip_attack_word, 0);
    if (operation == include_releases)
        st_put_word(st_editor_filters_word, 0);
    quantize_list(object, mode, ticks, operation);
    save_restore_filter_flags(0, 0);
    st_set_cursor(saved);
}

/* 0x10A81A fix_quantize_track */
void fix_quantize_track(short object)
{
    redraw_work_and_parameter_column();
    open_object_in_editor(object);
    if (object_edit_phase(1, 0, object))
        return;
    do {
        if (!decoded(st_flags_ptr)) {
            set_decoded(st_port_ptr, neutral_port);
            st_run_cursor(st_encode_callback);
        }
    } while (!check_panic_key());
    object_edit_phase(2, 0, object);
    set_track_name_tag(object, atari_mem + st_fixed_text);
}

/* 0x10A88A snap_early_events_to_bar_one */
void snap_early_events_to_bar_one(short object)
{
    if (object_edit_phase(1, 0, object))
        return;
    while (position() < first_bar) {
        if (position() > first_bar - snap_distance) {
            set_position(first_bar);
            st_run_cursor(st_encode_callback);
        }
        if (check_panic_key())
            break;
    }
    object_edit_phase(2, 0, object);
}

/* 0x11B014 apply_list_track_quantize */
void apply_list_track_quantize(short quantize_setting, void *row)
{
    if (!quantize_setting)
        return;
    st_put_word(st_list_active_word, 1);
    st_write_pointer(atari_mem + st_list_row_ptr, row);
    apply_track_quantize(decoded(st_preview_object_ptr), quantize_setting, 0, 0);
    st_put_word(st_list_active_word, 0);
}

/* 0x115B16 update_playback_quantize
   When the external song position jumps back, object 1 (the record buffer) is reset to straight
   quantize and its groove re-applied. */
void update_playback_quantize(void)
{
    st_put_word(st_playback_units_word, st_word(st_preview_value_word) / quarter);
    unsigned char *clock = st_cell_pointer(st_song_position_ptr);
    if (decoded(st_external_sync_ptr) && (long)be_read32(clock) < st_long(st_last_quantize_long)) {
        st_put_long(st_last_quantize_long, (long)be_read32(clock));
        short setting = track_parameter_get(4, 1);
        if (setting != straight) {
            set_track_quantize(1, straight, setting);
            restore_mouse_shape(0);
        }
        short groove = track_parameter_get(groove_field, 1);
        if (groove)
            apply_track_quantize(1, groove, 0, 0);
    }
    st_put_long(st_last_quantize_long, (long)be_read32(clock));
}

/* 0x11E9DC quantize_current_track */
void quantize_current_track(short use_groove)
{
    short object = current_object_number();
    short previous = track_parameter_get(4, object);
    short setting = st_word(st_capture_grid_word);
    if (use_groove == reset_grid) {
        previous = straight;
        track_parameter_set(4, object, straight);
        track_parameter_set(groove_field, object, 0);
        setting = straight;
    } else if (use_groove && setting <= straight) {
        setting = (short)(st_word(st_groove_index_word) + straight + 1);
    }
    set_track_quantize(object, previous, setting);
    if (!object_has_data(object))
        copy_object_header(object, 1);
    if (!st_word(st_editor_open_word)) {
        redraw_parameter_column();
        redraw_track_rows();
    } else {
        redraw_main_page_callback();
    }
}

/* 0x121B30 select_quantize_mode */
void select_quantize_mode(short mode, short menu_index)
{
    unsigned char *tree = st_cell_pointer(st_menu_tree_ptr);
    int index = st_word(st_selected_mode_word);
    object_clear_crossed((short)be_read16(atari_mem + st_quantize_menu_word + (short)(2 * index)), tree);
    menu_check_item(menu_index, tree);
    st_put_word(st_selected_mode_word, mode);
    wait_mouse_press(menu_delay);
}

/* 0x129C30 set_quantize_command */
void set_quantize_command(void)
{
    short object = current_object_number();
    short setting = track_parameter_get(4, object);
    if (setting > straight)
        st_put_word(st_groove_index_word, setting - straight - 1);
    st_write_pointer(atari_mem + st_selection_long, atari_mem + st_groove_index_word);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)redraw_groove_grid_page);
    st_put_word(st_page_change_word, 1);
    short count = st_word(st_event_keys_word) == extended_keys ? extended_fields : normal_fields;
    void *page = groove_table_address(st_word(st_groove_index_word));
    if (run_dialog_default(groove_dialog, 0, 0, atari_mem + st_groove_fields_byte, page, count) == apply_button) {
        setting = (short)(st_word(st_groove_index_word) + straight + 1);
        set_track_quantize(object, track_parameter_get(4, object), setting);
        st_put_word(st_screen_flags_word, refresh_tracks);
    }
}
