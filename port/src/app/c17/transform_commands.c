/* Cursor commands and the shared Transform page. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "transform_rule.h"
#include <string.h>

/* *_column: event editor columns; also the transform mode that keeps that
   column's value from the cursor event (default_mode keeps none).
   key_delay, key_repeat: Kbrate values. reset_page, use_event, use_delete: dialog
   buttons handled by initialize_transform_dialog, which returns refresh_page to
   redraw the page. page_selector .. map_button: field numbers of the Transform page
   (set_objects_hidden takes field numbers). rule_offset: byte offset of the rule
   pages in object 7. rule_dialog, range_dialog: resource trees. enter: Return key
   result. apply_range .. all_tracks: dialog buttons. */
enum {
    channel_field = 3,
    channel_column = 2,
    note_column = 3,
    velocity_column = 4,
    length_column = 5,
    default_scale = 10000,
    key_delay = 11,
    key_repeat = 25,
    reset_page = 68,
    use_event = 69,
    use_delete = 72,
    refresh_page = -101,
    page_selector = 11,
    delete_field = 36,
    operation_field = 31,
    status_field = 2,
    first_action = 27,
    channel_condition = 3,
    note_condition = 4,
    velocity_condition = 5,
    tick_condition = 6,
    bar_condition = 7,
    length_condition = 8,
    add_enabled = 9,
    scale_enabled = 10,
    ramp_enabled = 11,
    random_enabled = 12,
    tick_low = 13,
    length_low = 15,
    bar_low = 17,
    channel_low = 20,
    note_low = 22,
    velocity_low = 24,
    add_amount = 32,
    scale_factor = 33,
    ramp_start = 34,
    status_input = 19,
    status_output = 26,
    map_selector = 38,
    map_button = 39,
    hidden_list = 0x100,
    visible_actions_offset = 8,
    rule_offset = 0x5e8,
    rule_fields_offset = 20,
    rule_dialog = 19,
    rule_field_count = 40,
    range_dialog = 2,
    range_fields_offset = 84,
    range_field_count = 4,
    enter = -99,
    apply_range = 8,
    input_options = 5,
    edit_map = 62,
    last_map = 5,
    apply_again = 70,
    all_tracks = 73,
    default_mode = 99,
    clip_size = 16,
    tracks_per_pattern = 16
};

/* Set a condition to the single value [value, value + 1) and its output to value. */
static void seed_field(unsigned char *rule, int low, int output, short value)
{
    rule[low] = (unsigned char)value;
    rule[low + 1] = (unsigned char)(value + 1);
    be_write16(rule + output, (uint16_t)value);
}

/* 0x10D35A init_transform_from_event
   Fill a transform rule that matches the event under the editor cursor (or any
   note-on). Outputs outside the chosen column keep each event's own value. */
void init_transform_from_event(short transform_mode, void *settings)
{
    unsigned char *rule = settings;
    bool use_cursor = st_word(st_editor_open_word) == 1 && !decoded(st_flags_ptr);
    int status = use_cursor ? decoded(st_status_ptr) & status_mask : note_on;
    rule[rule_action] = transform_mode == delete_mode;
    rule[rule_status] = rule[rule_output_status] = (unsigned char)status;
    rule[rule_match] = match_status;
    rule[rule_time] = 0;
    be_write16(rule + rule_operations, 0);
    be_write32(rule + rule_scale, default_scale);
    if (use_cursor) {
        st_run_cursor(st_decode_callback);
        seed_field(rule, rule_channel, rule_channel_source, (short)(decoded(st_status_ptr) & channel_mask));
        seed_field(rule, rule_note, rule_note_source, decoded(st_note_ptr));
        seed_field(rule, rule_velocity, rule_velocity_source, decoded(st_velocity_ptr));
        long length = cursor_note_length();
        if (length >= 0) {
            be_write32(rule + rule_min_length, (uint32_t)length);
            be_write32(rule + rule_max_length, (uint32_t)length + 1);
            be_write16(rule + rule_length, (uint16_t)length);
        }
    }
    if (transform_mode != channel_column)
        be_write16(rule + rule_channel_source, (uint16_t)-channel_column);
    if (transform_mode != note_column)
        be_write16(rule + rule_note_source, (uint16_t)-note_column);
    if (transform_mode != velocity_column)
        be_write16(rule + rule_velocity_source, (uint16_t)-velocity_column);
    if (transform_mode != length_column)
        be_write16(rule + rule_length, UINT16_MAX);
}

static bool has_note(int status)
{
    return status == note_on || status == controller_status || status == pseudo_status;
}

/* 0x1071E8 transform_events_in_tick_range */
void transform_events_in_tick_range(short event_status, short channel, short note, long first_tick, long last_tick)
{
    unsigned char *rule = atari_mem + st_transform_work_long;
    init_transform_from_event(delete_mode, rule);
    rule[rule_status] = (unsigned char)event_status;
    rule[rule_match] = match_status | match_channel | (has_note(event_status) ? match_note : 0);
    rule[rule_channel] = (unsigned char)channel;
    rule[rule_note] = (unsigned char)note;
    if (first_tick > 0)
        rule[rule_time] = 2;
    be_write32(rule + rule_begin, (uint32_t)(first_tick - first_bar));
    be_write32(rule + rule_end, (uint32_t)(last_tick - first_bar));
    transform_events(current_object_number(), 0, rule);
}

/* 0x107118 transform_from_cursor */
void transform_from_cursor(short all_matches)
{
    open_object_in_editor(-1);
    st_run_cursor(st_decode_callback);
    if (position() >= tick_mask && !decoded(st_flags_ptr))
        return;
    Kbrate(key_delay, key_repeat);
    if (decoded(st_flags_ptr)) {
        scan_matching_event_column(st_word(st_event_keys_word));
    } else {
        short column = st_word(st_event_column_word);
        if (column < channel_column)
            return;
        if (column == length_column && (decoded(st_status_ptr) & status_mask) == pseudo_status)
            st_put_word(st_event_column_word, channel_column);
        uint32_t saved = st_cursor_value();
        unsigned char *rule = atari_mem + st_transform_work_long;
        init_transform_from_event(st_word(st_event_column_word), rule);
        if (!next_event())
            transform_events(st_word(st_working_object_word), (short)(all_matches + 1), rule);
        if (all_matches)
            st_set_cursor(saved);
        st_put_word(st_event_column_word, column);
        st_run_cursor(st_decode_callback);
    }
    redraw_editor();
}

/* 0x10726C transform_matching_cursor_events */
void transform_matching_cursor_events(short exclude)
{
    open_object_in_editor(-1);
    st_run_cursor(st_decode_callback);
    if (decoded(st_flags_ptr) || position() >= tick_mask)
        return;
    uint32_t saved = st_cursor_value();
    unsigned char *rule = atari_mem + st_transform_work_long;
    init_transform_from_event(delete_mode, rule);
    if (has_note(rule[rule_status]))
        rule[rule_match] |= exclude ? exclude_note : match_note;
    st_set_cursor((uint32_t)st_long(st_object_events_ptr));
    transform_events(st_word(st_working_object_word), 2, rule);
    st_set_cursor(saved);
    hide_mouse();
    restore_mouse_shape(compact_edited_track());
}

/* 0x10C9DA transform_track */
void transform_track(short object, void *settings, short mode)
{
    transform_events(object, mode, settings);
    const unsigned char *rule = settings;
    int label = rule[rule_action] == remove_events ? st_delete_events_text : st_transform_events_text;
    set_track_name_tag(object, atari_mem + label);
}

/* 0x10C68E for_each_track_in_range */
void for_each_track_in_range(short reference, void *settings, short mode)
{
    unsigned char *range = atari_mem + st_first_pattern_byte;
    range[0] = range[1] = (unsigned char)st_word(st_selected_pattern_word);
    st_put_word(st_dialog_depth_word, st_word(st_dialog_depth_word) + 1);
    short result = run_dialog_default(range_dialog, 0, 0, atari_mem + st_range_fields_words + range_fields_offset,
                                      range, range_field_count);
    st_put_word(st_dialog_depth_word, st_word(st_dialog_depth_word) - 1);
    reset_dialog_options();
    short channel = track_parameter_get(channel_field, reference);
    if (result == enter || result == apply_range) {
        short first = first_pattern_object(range[0]);
        short last = object_number(tracks_per_pattern - 1, range[1]);
        for (short object = first; object <= last; ++object) {
            if (!object_has_data(object))
                continue;
            if (!atari_mem[st_any_channel_byte] && track_parameter_get(channel_field, object) != channel)
                continue;
            if (!atari_mem[st_include_muted_byte] && (track_parameter_get(0, object) & 1))
                continue;
            draw_object_parameter_field(object, tracks_per_pattern - 1, all_tracks, st_cell_pointer(st_page_tree_ptr));
            read_mouse();
            if (st_word(st_mouse_buttons_word) && alert_from_text(1, atari_mem + st_stop_range_byte) == 1)
                break;
            /* 0x10C780 forwards the saved rule and mode to the sole
               callback, 0x10C9DA. The nested dialog changed the page. */
            transform_track(object, settings, mode);
        }
    }
    redraw_open_windows();
}

/* 0x10C7AC initialize_transform_dialog */
short initialize_transform_dialog(short item_index)
{
    short mode = 0;
    switch (item_index) {
    case reset_page: mode = default_mode; break;
    case use_event: mode = st_word(st_event_column_word); break;
    case use_delete: mode = delete_mode; break;
    default: return 0;
    }
    init_transform_from_event(mode, st_cell_pointer(st_page_data_long));
    return refresh_page;
}

/* 0x10C83A update_field_pair_visibility */
void update_field_pair_visibility(short field_index, short first_item)
{
    short condition = read_page_field_word(field_index);
    if (condition == 1) {
        set_objects_hidden(0, first_item, 0);
        set_objects_hidden(1, first_item + 1, 0);
    } else {
        set_objects_hidden((short)(condition == 0), first_item, first_item + 1, 0);
    }
}

/* 0x10C896 show_objects_when_field_is_one */
void show_objects_when_field_is_one(short field_index, short first_item)
{
    set_objects_hidden((short)(read_page_field_word(field_index) != 1), first_item, 0);
}

/* 0x10C8B6 update_transform_field_visibility */
void update_transform_field_visibility(void)
{
    bool deleting = read_page_field_word(delete_field) == 1;
    set_objects_hidden(deleting, first_action, first_action + 1, first_action + 2, first_action + 3, operation_field, 0);
    if (!deleting && read_page_field_word(operation_field)) {
        set_objects_hidden(hidden_list, atari_mem + st_transform_fields_words + visible_actions_offset);
        bool hide = !read_page_field_word(ramp_enabled) && !read_page_field_word(random_enabled);
        set_objects_hidden(hide, ramp_start, ramp_start + 1, 0);
        show_objects_when_field_is_one(add_enabled, add_amount);
        show_objects_when_field_is_one(scale_enabled, scale_factor);
        show_objects_when_field_is_one(map_selector, map_button);
    } else {
        set_objects_hidden(hidden_list | 1, atari_mem + st_transform_ids_byte);
    }
    bool any_status = !read_page_field_word(status_field);
    set_objects_hidden(any_status, status_input, 0);
    set_objects_hidden((short)(deleting || any_status), status_output, 0);
    /* Each condition owns a lower bound and an optional upper bound. */
    update_field_pair_visibility(channel_condition, channel_low);
    update_field_pair_visibility(note_condition, note_low);
    update_field_pair_visibility(velocity_condition, velocity_low);
    update_field_pair_visibility(tick_condition, tick_low);
    update_field_pair_visibility(bar_condition, bar_low);
    update_field_pair_visibility(length_condition, length_low);
}

static unsigned char *selected_page(void)
{
    return st_cell_pointer(st_transform_data_long) + (short)(st_word(st_transform_page_word) * rule_size);
}

/* 0x10C7F8 refresh_transform_dialog */
void refresh_transform_dialog(long value, short field, void *descriptor, void *data, long context)
{
    (void)value;
    (void)field;
    (void)data;
    (void)context;
    const unsigned char *entry = descriptor;
    if (rule_word(entry, 0) == page_selector)
        redraw_field_page_with_data(selected_page());
    short offset = rule_word(entry, 2);
    if (offset < rule_begin || offset == rule_action || offset == rule_target)
        update_transform_field_visibility();
}

static unsigned char *open_page(bool deleting)
{
    unsigned char *settings = st_pointer((uint32_t)svc_15(header_size, settings_object));
    st_write_pointer(atari_mem + st_transform_data_long, settings + rule_offset);
    st_write_pointer(atari_mem + st_selection_long, atari_mem + st_transform_page_word);
    unsigned char *page = selected_page();
    if ((page[rule_action] == remove_events) != deleting) {
        st_put_word(st_transform_page_word, 0);
        page = selected_page();
        if ((page[rule_action] == remove_events) != deleting)
            page[rule_action] = deleting ? remove_events : 0;
    }
    return page;
}

static void install_hooks(void)
{
    st_put_word(st_page_click_word, 1);
    st_put_word(st_page_change_word, 1);
    st_put_word(st_page_layout_word, 1);
    st_write_pointer(atari_mem + st_page_click_hook, (const void *)(uintptr_t)initialize_transform_dialog);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)refresh_transform_dialog);
    st_write_pointer(atari_mem + st_page_layout_hook, (const void *)(uintptr_t)update_transform_field_visibility);
}

/* 0x10CA20 run_transform_dialog */
void run_transform_dialog(short object, short deleting)
{
    for (;;) {
        unsigned char *page = open_page(deleting != 0);
        st_write_pointer(atari_mem + st_page_data_long, page);
        check_cartridge_hardware();
        install_hooks();
        st_put_word(st_transform_active_word, 1);
        short button = run_dialog_default(rule_dialog, 0, 0, atari_mem + st_transform_fields_words + rule_fields_offset,
                                          page, rule_field_count);
        st_put_word(st_transform_active_word, 0);
        unsigned char saved[rule_size];
        memcpy(saved, st_cell_pointer(st_page_data_long), sizeof saved);
        switch (button) {
        case enter:
        case apply_again:
        case all_tracks:
            set_clip_rect(st_word(st_work_x_word), st_word(st_work_y_word), clip_size, clip_size);
            open_object_in_editor(object);
            redraw_work_area();
            if (button == all_tracks) {
                for_each_track_in_range(object, saved, 0);
                return;
            }
            transform_track(object, saved, 0);
            if (button == enter)
                return;
            break;
        case input_options:
            edit_input_handling();
            break;
        case edit_map: {
            short map = (signed char)selected_page()[rule_map];
            st_put_word(st_map_index_word, map > last_map ? 0 : map);
            edit_universal_map();
            break;
        }
        default:
            return;
        }
    }
}

/* 0x106F0C open_delete_keep_transform */
void open_delete_keep_transform(short object)
{
    run_transform_dialog(object, 1);
}
