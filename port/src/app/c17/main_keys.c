/* Main-page keyboard routing. Unshifted scan codes take precedence
   over characters, with a second scan table for unhandled keys. */
#include "main_buttons.h"

/* Atari scan codes in the high byte: 0x12 is E, 0x27-0x29 the ; ' and ` keys, 0x2b backslash, 0x63/0x64
   the keypad ( and ), 0x66 keypad *, 0x70 keypad 0, 0x72 keypad Enter, 0x78-0x81 Alt+1..Alt+0.
   Keypad digits have scan codes above keypad_origin. status_offset is a byte of the song header with
   option bits (2 active sense, 4 the Z key option, 8 active sense reset). undo_prompt and sense_prompt
   are atari_mem offsets of language keys ("at" for undo_prompt); copy_prompt is the Atari address
   (0x100000 + 0x3369A) of the text "Copy track to ..." because update_file_menu_texts takes a pointer.
   tape_command is Unitor command 23 (send the sync message). remote_device and local_device are the
   SysEx device numbers of key messages. The *_field values are song field indices for edit_song_field. */
enum {
    scan_escape = 0x0100, scan_backspace = 0x0e00, scan_tab = 0x0f00,
    scan_editor = 0x1200, scan_rewind = 0x2700, scan_forward = 0x2800,
    scan_position = 0x2900, scan_header = 0x2b00, scan_space = 0x3900,
    scan_f1 = 0x3b00, scan_f2 = 0x3c00, scan_f3 = 0x3d00, scan_f10 = 0x4400,
    scan_home = 0x4700, scan_up = 0x4800, scan_left = 0x4b00,
    scan_right = 0x4d00, scan_down = 0x5000, scan_insert = 0x5200,
    scan_delete = 0x5300, shifted_f1 = 0x5400, shifted_f3 = 0x5600,
    shifted_f10 = 0x5d00, scan_help = 0x6200, scan_previous = 0x6300,
    scan_next = 0x6400, keypad_origin = 0x6600, scan_play = 0x7000,
    scan_stop = 0x7200, bookmark_first = 0x7800, bookmark_last = 0x8100,
    keypad_offset = 0x27, low_byte = 0xff, scan_shift = 8, key_return = 13,
    key_delay = 11, repeat_default = 10, repeat_slow = 25, undo_delay = 20,
    undo_prompt = 0x3365a, status_offset = 0x375, sense_reset_mask = 0xfff5,
    sense_reset = 8, sense_prompt = 0x33720, copy_prompt = 0x13369a,
    status_line = 32000, tape_command = 0x17, serial_baud = 5, serial_format = 8,
    remote_device = 0x7e, local_device = 0x7f, network_delay = 100, reply_delay = 20,
    extension_call = 0x6c81, cycle_field = 0x1d, key_field = 0x12,
    first_time_field = 0x10, second_time_field = 0x1c, arrange_copy_mode = 5
};

static void change_active_field(int offset, short step)
{
    edit_field_by_index((short)(st_word(st_active_field_word) + offset), step);
}

static void edit_name(void)
{
    Kbrate(key_delay, 4);
    st_put_word(st_clicks_word, 2);
    if (song_field_word(st_field_table_word) == first_parameter_item)
        edit_output_name();
    else
        edit_track_name();
    st_put_word(st_clicks_word, 1);
}

/* Keys without Shift that are recognised by scan code. Returns false for other keys. */
static bool plain_scan(unsigned scan)
{
    switch (scan) {
    case scan_up: redraw_track_list_rows((short)(track_index() - 1)); break;
    case scan_down: redraw_track_list_rows((short)(track_index() + 1)); break;
    case scan_left: change_active_field(-1, 0); break;
    case scan_right: change_active_field(1, 0); break;
    case scan_play: main_button_command(play_button); break;
    case scan_tab: svc_1A(); break;
    case undo_scan:
        Kbrate(key_delay, repeat_default);
        main_button_command(undo_track);
        break;
    case scan_help: set_decoded(st_transpose_ptr, 4); break;
    case scan_position: goto_position_command(); break;
    case scan_header:
        prepare_track_header_copy();
        redraw_tracks_and_parameters();
        break;
    case scan_home: edit_field_by_index(0, 0); break;
    case scan_escape: edit_name(); break;
    case scan_backspace:
        /* Moves the track to Undo. Only the first press asks: a repeat within undo_delay does not. */
        if (!st_word(st_key_repeat_word) && alert_from_text(2, atari_mem + undo_prompt) == 1)
            break;
        save_track_for_undo();
        st_put_word(st_key_repeat_word, undo_delay);
        break;
    case scan_stop: main_button_command(stop_button); break;
    case scan_rewind: main_button_command(rewind_button); break;
    case scan_forward: main_button_command(forward_button); break;
    default: return false;
    }
    return true;
}

static short key_index(unsigned scan, unsigned first)
{
    return (short)((scan - first) >> scan_shift);
}

/* Alternate + key: Alt+digit accesses an arrange bookmark (with the Shift state passed on), F1-F10 and
   Shift+F1-F10 insert arrange channel masks, anything else is looked up as a menu shortcut. */
static void alternate_scan(unsigned scan)
{
    if (scan >= bookmark_first && scan <= bookmark_last)
        access_arrange_bookmark((short)(modifiers() & shift_keys), key_index(scan, bookmark_first));
    else if (scan >= scan_f1 && scan <= scan_f10)
        insert_arrange_channel_mask(0, key_index(scan, scan_f1));
    else if (scan >= shifted_f1 && scan <= shifted_f10)
        insert_arrange_channel_mask(1, key_index(scan, shifted_f1));
    else
        dispatch_menu_shortcut((short)scan);
}

/* Asks with a two-button alert and stores the answer in one option bit of the song header:
   button 2 sets the bit. */
static void update_status(int bit, int prompt)
{
    short flags = (short)song_header_get(status_offset);
    flags = (short)(flags & ~bit);
    if (alert_from_text(1, atari_mem + prompt) == 2)
        flags = (short)(flags | bit);
    song_header_set(status_offset, flags);
}

/* Help with Shift: the active sense option. With exactly the right Shift key (modifier bit 0) it asks
   instead whether an active sense break sends a reset message ("NoBreak" sets bit 3, clearing bit 1). */
static void active_sense(void)
{
    if (modifiers() != 1) {
        update_status(2, sense_prompt);
        return;
    }
    short flags = (short)(song_header_get(status_offset) & sense_reset_mask);
    if (form_alert(2, (const char *)atari_mem + st_active_sense_text) == 2)
        flags = (short)(flags | sense_reset);
    song_header_set(status_offset, flags);
}

/* Scan codes left over by the character commands, including all shifted keys: arrange entry editing,
   step cursor, and F3-F10 (Shift+F3-F10) to store and recall locators. */
static void secondary_scan(unsigned scan, short object)
{
    Kbrate(key_delay, repeat_default);
    if (modifiers() & alternate_key) {
        alternate_scan(scan);
        return;
    }
    switch (scan) {
    case scan_left: simulate_arrange_view_click(-1); break;
    case scan_right: simulate_arrange_view_click(1); break;
    case scan_f1:
    case scan_f2:
        set_decoded(st_step_mode_ptr, 1);
        if (scan == scan_f1)
            editor_cursor_up_callback();
        else
            editor_cursor_down_callback();
        break;
    case scan_editor: main_button_command(editor_button); break;
    case scan_previous: main_button_command(previous_entry); break;
    case scan_next: main_button_command(next_entry); break;
    case scan_space: main_button_command(punch_button); break;
    case scan_insert: Kbrate(key_delay, repeat_slow); insert_arrange_entry(); break;
    case scan_delete: Kbrate(key_delay, repeat_slow); delete_arrange_entry_command(); break;
    case scan_escape:
        st_put_word(st_clicks_word, 2);
        edit_arrange_entry_name();
        st_put_word(st_clicks_word, 1);
        break;
    case scan_backspace:
        new_track(object);
        st_put_word(st_clicks_word, 2);
        edit_track_name();
        break;
    case scan_help: active_sense(); break;
    default:
        if (scan >= scan_f3 && scan <= scan_f10)
            store_recall_locators(0, key_index(scan, scan_f3));
        if (scan >= shifted_f3 && scan <= shifted_f10)
            store_recall_locators(1, key_index(scan, shifted_f3));
        break;
    }
}

/* 'F': the tape control (TCM) mode alert; the current choice is the default button. */
static void tape_control(void)
{
    short choice = form_alert(st_word(st_command_option_word) ? 1 : 3, (const char *)atari_mem + st_tape_control_text);
    st_put_word(st_command_option_word, choice > 1);
    set_song_sync_mode((short)song_header_get(sync_offset));
    if (choice == 2)
        send_unitor_command(tape_command);
}

static void cycle_to_entry(void)
{
    if (!song_header_get(cycle_offset))
        edit_song_field(cycle_field, 1);
    locators_to_arrange_entry(0);
    if (st_word(st_unitor_word))
        set_song_position(header_position_get(locator_setting) + first_bar);
}

/* 'y': switches between internal sync and the song's sync mode, keeping the other one for next time. */
static void toggle_sync(void)
{
    if (song_header_get(sync_offset)) {
        st_put_word(st_saved_key_mode_word, st_word(st_saved_sync_word));
        select_internal_sync();
        st_put_word(st_saved_sync_word, 0);
    } else {
        st_put_word(st_saved_sync_word, st_word(st_saved_key_mode_word));
        restore_sync_mode();
    }
}

/* 'z': NETWORK mode (Normal, or Remote of NotatorALPHA). Sets the SysEx device number of the key
   messages and sends the setup messages. */
static void forwarding(void)
{
    start_wait_timer();
    short choice = form_alert((short)(2 - st_word(st_forward_keys_word)), (const char *)atari_mem + st_network_text);
    st_put_word(st_forward_keys_word, choice - 1);
    wait_timer_passed(network_delay);
    unsigned char device = st_word(st_forward_keys_word) ? remote_device : local_device;
    atari_mem[st_message_device_byte] = device;
    atari_mem[st_reply_device_byte] = device;
    send_key_message_and_wait('x', atari_mem + st_key_sysex_byte);
    send_key_message_and_wait('w', atari_mem + st_key_sysex_byte);
    send_key_message_and_wait('{', atari_mem + st_key_sysex_byte);
    start_wait_timer();
    post_key_message_to_loader(atari_mem + st_reply_sysex_byte);
    wait_timer_passed(reply_delay);
    post_key_message_to_loader(atari_mem + st_key_manufacturer_byte);
}

/* '*' records as a left click, 'r' and 'W' as a right click; 'W' also fakes the right Shift key,
   which makes Record record the sync track. */
static void record_key(short key)
{
    if (key == 'W')
        st_put_word(st_event_keys_word, 1);
    st_put_word(st_mouse_buttons_word, key == '*' ? 1 : 2);
    main_button_command(record_button);
}

static void character_command(short key, unsigned scan, short object)
{
    switch (key) {
    case key_return:
        if (st_word(st_file_mode_word))
            main_button_command(stop_button);
        break;
    case '*':
    case 'W':
    case 'r': record_key(key); break;
    case '+': change_active_field(0, 1); break;
    case '-': change_active_field(0, -1); break;
    case '.': Kbrate(key_delay, repeat_default); main_button_command(pause_button); break;
    case '/': main_button_command(record_ready); break;
    case 'A':
        read_mouse();
        if (buttons() == 2)
            enter_arrange_editor();
        break;
    case 'B': copy_arrange_values_command(arrange_copy_mode); break;
    case 'C':
        update_file_menu_texts(status_line, copy_prompt);
        st_put_word(st_file_mode_word, current_object_number());
        break;
    case 'F': tape_control(); break;
    case 'I': set_quantize_command(); break;
    case 'J':
        st_put_word(st_command_mode_word, 3);
        Rsconf(serial_baud, 0, serial_format, -1, -1, -1);
        break;
    case 'L':
        st_put_word(st_button_option_word, 1);
        if (st_word(st_arrange_view_word))
            scroll_arrange_view(0, 0);
        break;
    case 'M': xbios(extension_call, 1, 0, (modifiers() & alternate_key) != 0); break;
    case 'N':
        st_put_word(st_clicks_word, 2);
        edit_pattern_name();
        st_put_word(st_clicks_word, 1);
        break;
    case 'T': copy_arrange_values_command(3); break;
    case 'U': copy_arrange_values_command(1); break;
    case 'Y': edit_song_field(key_field, 1); break;
    case 'Z': update_status(4, st_key_option_byte); break;
    case '[': main_button_command(rewind_button); break;
    case ']': main_button_command(forward_button); break;
    case 'a': edit_song_field(first_time_field, 1); break;
    case 'b': copy_arrange_values_command(4); break;
    case 'c': edit_song_field(cycle_field, 1); break;
    case 'd':
        if (buttons() == 3)
            form_alert(1, (const char *)atari_mem + st_memorial_text);
        edit_song_field(second_time_field, 1);
        break;
    case 'f':
        fix_quantize_track(object);
        redraw_tracks_and_parameters();
        break;
    case 'g': apply_current_track_parameter(); break;
    case 'h': main_button_command(mute_button); break;
    case 'i': Kbrate(key_delay, repeat_default); quantize_current_track(1); break;
    case 'k':
        st_put_word(st_arrange_view_word, !st_word(st_arrange_view_word));
        update_bar_zoom_label();
        st_put_word(st_visible_rows_word, arrange_rows);
        draw_main_object(arrange_item);
        center_list_on_cursor(0);
        break;
    case 'l': main_button_command(version_button); break;
    case 'm': open_midi_control_panel(); break;
    case 'n':
        normalize_track(object, -2);
        redraw_tracks_and_parameters();
        break;
    case 'o': Kbrate(key_delay, repeat_default); main_button_command(solo_button); break;
    case 'q': Kbrate(key_delay, repeat_default); main_button_command(quantize_button); break;
    case 's': sync_reference_command(); break;
    case 't': copy_arrange_values_command(2); break;
    case 'u': copy_arrange_values_command(0); break;
    case 'v': dynamic_command(); break;
    case 'x': cycle_to_entry(); break;
    case 'y': toggle_sync(); break;
    case 'z': forwarding(); break;
    default: secondary_scan(scan, object); break;
    }
}

/* 0x1221C6 key_command */
void key_command(void)
{
    unsigned scan = (uint16_t)st_word(st_scan_word);
    short key = st_word(st_key_code_word);
    if (!st_word(st_menus_enabled_word))
        return;
    short object = current_object_number();
    short event = st_word(st_event_key_code_word);
    if (!(modifiers() & shift_keys)) {
        /* Main keyboard digits enter a pattern number (not while recording); keypad digits 1-9
           select tracks 1-9. */
        if (key >= '0' && key <= '9') {
            if (event <= keypad_origin) {
                if (!decoded(st_external_sync_ptr) && !decoded(st_recording_ptr))
                    enter_pattern_digit((short)(key - '0'));
                return;
            }
            if (key > '0') {
                redraw_track_list_rows((short)(key - '1'));
                return;
            }
        }
        if (plain_scan(scan))
            return;
    } else {
        /* Shift + keypad 0-6 select tracks 10-16 (ASCII '0' - 0x27 = row 9). Shift + Return stops with
           bit 0 of the external sync state set. */
        if (key >= '0' && key <= '6' && event > keypad_origin) {
            redraw_track_list_rows((short)((event & low_byte) - keypad_offset));
            return;
        }
        if (key == key_return) {
            set_decoded(st_external_sync_ptr, decoded(st_external_sync_ptr) | 1);
            main_button_command(stop_button);
            return;
        }
        if (key == '+' || key == '-') {
            change_active_field(0, key == '+' ? large_step : -large_step);
            return;
        }
    }
    character_command(key, scan, object);
}
