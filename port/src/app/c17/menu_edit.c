/* Locator edits in the Functions menu. Both endpoints in the song
   header are inclusive. The range editor expects an exclusive end. */
#include "song_panel.h"

enum {
    cut_inside = 0, cut_outside = 1, insert_move = 3, reverse_inside = 4,
    range_origin = 16, process_dialog = 3, process_items = 23,
    apply_again = 0x2f, apply_and_close = -99, use_process_range = 0x1000
};

/* 0x1091FE insert_move_command */
void insert_move_command(short operation)
{
    bool insert = operation == insert_move;
    unsigned char *question = atari_mem + (insert ? st_insert_move_byte : st_cut_move_byte);
    if (alert_from_text(1, question) != 1)
        return;

    long start = song_header_get(locator_setting) + range_origin;
    long limit = song_header_get(header_setting) + range_origin + 1;
    short object = first_pattern_object(st_word(st_selected_pattern_word));
    short end = pattern_object_limit(st_word(st_selected_pattern_word));
    for (; object < end; ++object) {
        if (!cut_insert_time_range(object, start, limit, operation))
            set_track_name_tag(object, atari_mem + (insert ? st_insert_move_text : st_cut_move_text));
    }
    st_put_word(st_redraw_tracks_word, 1);
}

/* 0x1092BA cut_command */
void cut_command(short operation)
{
    short object = current_object_number();
    if (!object_has_data(object)) {
        alert_from_text(1, atari_mem + st_empty_cut_byte);
        return;
    }
    check_cartridge_hardware();
    int question = 0, tag = 0;
    switch (operation) {
    case cut_inside:
        question = st_cut_inside_byte;
        tag = st_cut_inside_text;
        break;
    case cut_outside:
        question = st_cut_outside_byte;
        tag = st_cut_outside_text;
        break;
    case reverse_inside:
        question = st_reverse_byte;
        tag = st_reverse_text;
        break;
    default:
        return;
    }
    if (alert_from_text(1, atari_mem + question) != 1)
        return;

    long start = song_header_get(locator_setting) + range_origin;
    start -= st_long(st_tick_offset_long);
    long limit = song_header_get(header_setting) + range_origin + 1;
    limit -= st_long(st_tick_offset_long);
    if (start < 1 || limit < 1) {
        alert_from_text(1, atari_mem + st_cut_range_byte);
        return;
    }
    open_object_in_editor(object);
    if (!cut_insert_time_range(object, start, limit, operation)) {
        set_track_name_tag(object, atari_mem + tag);
        if (operation == reverse_inside)
            reapply_track_loop_length(object);
    }
}

/* 0x115500 process_command */
void process_command(short object)
{
    unsigned char *settings = atari_mem + st_process_settings_byte;
    check_cartridge_hardware();
    short action = 0;
    do {
        read_track_parameters(object, settings);
        st_put_word(st_process_option_word, 0);
        action = run_dialog_at(process_dialog, 0, 0, atari_mem + st_process_fields_byte,
                               settings, 0, 0, process_items);
        if (action != apply_again && action != apply_and_close)
            return;
        redraw_work_and_parameter_column();
        open_object_in_editor(object);
        if (st_word(st_event_keys_word) & shift_keys)
            st_put_word(st_process_option_word, 1);
        process_track_data(object, settings);
        set_track_name_tag(object, atari_mem + st_process_tag_text);
        if (st_word(st_process_quantize_word)) {
            short target = object;
            if (st_word(st_process_enabled_word))
                target = (short)(target | use_process_range);
            apply_track_quantize(target, st_word(st_process_mode_word),
                                 st_long(st_process_start_long) + first_bar,
                                 st_long(st_process_end_long) + first_bar);
        }
    } while (action == apply_again);
}
