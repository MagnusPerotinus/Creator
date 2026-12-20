/* Creator uses full Atari scan words first, then the translated
   character if a key was not claimed by the editor. */
#include "creator_c.h"
#include "services.h"
#include "editor_input.h"

/* Scan words (scan code in the high byte). The 0x65-0x72 codes are numeric keypad keys: 0x65 '/',
   0x66 '*', 0x70 '0', 0x71 '.', 0x72 Enter; 0x4A and 0x4E are keypad '-' and '+'. 0x7B is the code the
   ST gives for Alternate+4. umlaut_a/umlaut_o are the Atari character codes of the German umlauts.
   segment_start/segment_end are offsets in the settings object; upper_prompt is the ST address of an
   alert text. The *_button values are main page objects for main_button_command. */
enum {
    escape = 0x0100,
    first_digit = 0x0200,
    key_four = 0x0500,
    last_digit = 0x0700,
    tab = 0x0f00,
    key_q = 0x1000,
    key_e = 0x1200,
    key_t = 0x1400,
    key_i = 0x1700,
    key_plus = 0x1b00,
    enter = 0x1c00,
    key_f = 0x2100,
    key_g = 0x2200,
    key_j = 0x2400,
    key_k = 0x2500,
    backtick = 0x2900,
    backslash = 0x2b00,
    slash = 0x3500,
    space = 0x3900,
    key_f1 = 0x3b00,
    key_f2 = 0x3c00,
    key_f10 = 0x4400,
    home = 0x4700,
    arrow_up = 0x4800,
    minus = 0x4a00,
    arrow_left = 0x4b00,
    arrow_right = 0x4d00,
    plus = 0x4e00,
    arrow_down = 0x5000,
    insert = 0x5200,
    delete_key = 0x5300,
    help = 0x6200,
    capture_position = 0x6500,
    transpose = 0x6600,
    transport_first = 0x7000,
    transport_middle = 0x7100,
    transport_last = 0x7200,
    keypad_four = 0x7b00,
    repeat_delay = 11,
    repeat_slow = 25,
    repeat_fast = 4,
    digit_timeout = 120,
    decimal_base = 10,
    segment_start = 0x5ec,
    segment_end = 0x5f0,
    upper_prompt = 0x322dd,
    last_position = 0xffff0,
    transpose_button = 0x2f,
    editor_button = 0x87,
    locate_button = 0x3d,
    controller = 0xb0,
    umlaut_a = 0x84,
    umlaut_o = 0x94
};

/* 0x102F8A typed_number_digit: digits typed within the timeout (120 passes) build one decimal number. */
long typed_number_digit(short digit)
{
    long value = digit;
    if (st_word(st_digit_timeout_word))
        value += st_long(st_number_long) * decimal_base;
    st_put_long(st_number_long, value);
    st_put_word(st_digit_timeout_word, digit_timeout);
    return value;
}

/* 0x110986 handle_editor_key_and_remember_end */
void handle_editor_key_and_remember_end(void)
{
    event_editor_key_command();
    remember_events_end();
}

static void move_without_preview(void)
{
    short preview = st_word(st_preview_enabled_word);
    st_put_word(st_preview_enabled_word, 0);
    editor_cursor_down();
    st_put_word(st_preview_enabled_word, preview);
}

/* Keypad '/': give the cursor event the current song position (or, under sync reference in sync
   mode 2, the sync position) and step to the next row. */
static void capture_song_tick(void)
{
    select_event_column(0);
    if (cursor_at_end())
        return;
    update_preview_request();
    long tick = song_position();
    if (song_header_get(sync_mode) == 2 && (decoded(st_sync_flags_ptr) & sync_reference)) {
        tick = sync_position();
        if (!tick)
            return;
    }
    edit_event_position(typed_value, tick);
    move_without_preview();
}

/* F1/F2: the cursor position becomes the start/end of the copy and process range. */
static void mark_segment(bool end)
{
    st_run_cursor(st_decode_callback);
    if (position() >= last_position)
        return;
    /* The selection includes the last tick. The stored end is exclusive. */
    long tick = position() - first_bar + end;
    unsigned char *settings = st_pointer((uint32_t)svc_15(object_header, settings_object));
    be_write32(settings + (end ? segment_end : segment_start), (uint32_t)tick);
    st_put_long(end ? st_copy_end_long : st_copy_start_long, tick);
    st_put_long(end ? st_process_end_long : st_process_start_long, tick);
}

/* Run a main page key command with the main screen selected, then return to the editor screen. */
static void main_page_key(short key)
{
    short pending = st_word(st_key_pending_word);
    short field = st_word(st_active_field_word);
    st_put_word(st_key_pending_word, 1);
    select_editor_screen(1);
    key_command();
    if (key == 'c') {
        st_put_word(st_key_value_word, (short)song_header_get(key_setting));
        edit_field_by_index(field, 0);
    }
    select_editor_screen(0);
    st_put_word(st_key_pending_word, pending);
}

static void character_command(short scan, short modifiers)
{
    short key = st_word(st_key_code_word);
    if (key >= '0' && key <= '9') {
        open_object_in_editor(-1);
        st_put_long(st_typed_long, typed_number_digit((short)(key - '0')));
        edit_event_field(typed_value);
        return;
    }
    switch (key) {
    case '[':
    case ']':
    case 'a':
    case 'y':
    case umlaut_a:
    case umlaut_o:
        key_command();
        break;
    case 'Y': {
        short choice = alert_from_text((short)(decoded(st_upper_ptr) + 1), atari_mem + upper_prompt);
        set_decoded(st_upper_ptr, choice - 1);
        redraw_editor();
        break;
    }
    case 'O':
        handle_editor_row_action(preview_option, 0);
        break;
    case 'c':
    case 'o':
        main_page_key(key);
        break;
    case 'C':
        set_editor_filter_button(text_filter, -1);
        draw_editor_view(0);
        break;
    case 'l':
        set_decoded(st_step_mode_ptr, 0);
        break;
    default:
        if (modifiers != alternate_key || !dispatch_menu_shortcut(scan)) {
            Kbrate(repeat_delay, repeat_slow);
            notify_editors(matrix_key);
            handle_softlink_command();
        }
        break;
    }
}

static void shifted_command(short scan, short modifiers)
{
    switch (scan) {
    case arrow_down:
    case arrow_up:
        Kbrate(repeat_delay, repeat_fast);
        page_editor_cursor((short)(scan == arrow_down));
        return;
    case key_plus:
    case plus:
    case slash:
    case minus:
        edit_event_field(scan == key_plus || scan == plus ? large_step : -large_step);
        update_preview_request();
        return;
    case insert:
        Kbrate(repeat_delay, repeat_slow);
        if (!decoded(st_flags_ptr)) {
            insert_event_after(note_on);
            set_decoded(st_velocity_ptr, velocity_center);
        }
        return;
    case key_four:
    case keypad_four:
        if (!(modifiers & alternate_key))
            break;
        st_put_word(st_alternate_mode_word, !st_word(st_alternate_mode_word));
        draw_editor_view(0);
        return;
    case key_q:
        Kbrate(repeat_delay, repeat_slow);
        quantize_selected_event(0);
        return;
    case key_t:
        transform_from_cursor(1);
        return;
    case home:
        if (!cursor_at_end()) {
            while (!check_panic_key()) {
                /* Walk to the last visible record. */
            }
            redraw_editor();
        }
        return;
    case key_i:
        handle_editor_row_action(position_option, 0);
        return;
    }
    character_command(scan, modifiers);
}

static void ordinary_command(short scan, short modifiers, short saved_mode)
{
    switch (scan) {
    case key_e:
    case enter:
        leave_editor();
        return;
    case plus:
    case minus:
        edit_event_field(scan == plus ? 1 : -1);
        update_preview_request();
        return;
    case key_g:
        Kbrate(repeat_delay, repeat_slow);
        toggle_graphic_display();
        set_decoded(st_step_mode_ptr, saved_mode);
        return;
    case key_f1:
    case key_f2:
        mark_segment(scan == key_f2);
        return;
    case arrow_down:
    case arrow_up:
        Kbrate(repeat_delay, repeat_fast);
        st_put_word(st_digit_timeout_word, 0);
        if (scan == arrow_down)
            editor_cursor_down();
        else
            editor_cursor_up();
        return;
    case insert:
        Kbrate(repeat_delay, repeat_slow);
        if (!decoded(st_flags_ptr))
            insert_event_after(controller);
        return;
    case key_q:
        Kbrate(repeat_delay, repeat_slow);
        if (!(modifiers & alternate_key)) {
            quantize_selected_event(1);
            return;
        }
        break;
    case key_t:
        if (modifiers != alternate_key) {
            transform_from_cursor(0);
            return;
        }
        break;
    case space:
        if (!decoded(st_external_sync_ptr))
            compact_edited_track();
        return;
    case home:
        if (!st_word(st_score_active_word)) {
            st_set_cursor((uint32_t)st_long(st_object_events_ptr));
            redraw_editor();
            return;
        }
        break;
    case backslash:
        locate_song_at_cursor();
        main_button_command(locate_button);
        return;
    default:
        if (scan >= first_digit && scan <= last_digit) {
            notify_editors(matrix_key);
            return;
        }
    }
    character_command(scan, modifiers);
}

/* Keypad 0 / '.' / Enter are passed to key_command. Under external sync (except '.') the editor is
   left first. Outside step mode the list follows the new play position. */
static void transport_command(short scan, short saved_mode, short preview)
{
    if (scan == transport_first && !st_word(st_key_mode_word))
        saved_mode = 0;
    if (scan != transport_middle && decoded(st_external_sync_ptr)) {
        leave_editor();
        key_command();
        main_button_command(editor_button);
        return;
    }
    st_put_word(st_preview_enabled_word, 0);
    key_command();
    if (!saved_mode) {
        for (int pass = 0; pass < 3; ++pass)
            follow_play_position(song_position() - st_long(st_tick_offset_long));
    }
    st_put_word(st_preview_enabled_word, preview);
    set_decoded(st_step_mode_ptr, saved_mode);
}

static void change_column(short direction)
{
    hide_mouse();
    invert_event_column();
    short column = st_word(st_event_column_word);
    if (direction < 0 ? column > 0 : column < column_count - 1)
        st_put_word(st_event_column_word, column + direction);
    st_put_word(st_digit_timeout_word, 0);
    restore_mouse_shape(preview_and_invert_event_column());
}

/* 0x110992 event_editor_key_command */
void event_editor_key_command(void)
{
    st_put_word(st_cached_word, 0);
    short mode = decoded(st_step_mode_ptr);
    set_decoded(st_step_mode_ptr, 1);
    set_decoded(st_preview_length_ptr, default_preview);
    short scan = st_word(st_scan_word);
    short modifiers = st_word(st_event_keys_word);
    switch (scan) {
    case arrow_left:
    case arrow_right:
        change_column(scan == arrow_left ? -1 : 1);
        return;
    case capture_position:
        capture_song_tick();
        return;
    case transpose:
        leave_editor();
        set_decoded(st_transpose_ptr, 3);
        main_button_command(transpose_button);
        main_button_command(editor_button);
        return;
    case transport_first:
    case transport_middle:
    case transport_last:
        if (scan == transport_first && (st_word(st_digit_timeout_word) || modifiers))
            break;   /* keypad 0 while typing a number, or with a modifier, is not a transport key */
        transport_command(scan, mode, st_word(st_preview_enabled_word));
        return;
    case tab: {
        long ticks = step_input_grid_ticks(st_long(st_step_length_long));
        st_put_word(st_step_count_word, st_word(st_step_count_word) + (short)ticks);
        return;
    }
    case escape:
        insert_text_event();
        return;
    case undo_scan:
        Kbrate(repeat_delay, repeat_slow);
        handle_editor_row_action(undo_button, modifiers & shift_keys ? both_buttons : 0);
        return;
    case key_f:
        Kbrate(repeat_delay, repeat_slow);
        open_object_in_editor(-1);
        if (handle_extended_event_column_key())
            redraw_editor();
        return;
    case delete_key:
        Kbrate(repeat_delay, large_step);
        if (modifiers)
            transform_matching_cursor_events((short)(modifiers & alternate_key));
        else
            remove_cursor_event(0);
        return;
    case key_j:
        if ((modifiers & shift_keys) && st_word(st_hyper_enabled_word)) {
            update_preview_request();
            assign_event_to_list_row(-1);
            move_without_preview();
        } else if (modifiers & alternate_key) {
            toggle_list_width();
        } else {
            set_hyper_display(0);
        }
        return;
    case key_k:
        if (modifiers)
            handle_editor_row_action(step_option, 0);
        else
            toggle_matrix_display();
        return;
    case backtick:
    case help:
        key_command();
        return;
    default:
        if (scan > (key_f2 | UINT8_MAX) && scan <= key_f10) {   /* F3-F10 */
            key_command();
            return;
        }
    }
    if (modifiers & shift_keys)
        shifted_command(scan, modifiers);
    else
        ordinary_command(scan, modifiers, mode);
}
