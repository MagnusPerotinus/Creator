/* Five columns of up to twenty patterns. The high bit of an event's
   position marks a continuation, which has no pattern number of its own. */
#include "pattern_panel.h"

enum {
    overview_dialog = 24,     /* resource tree of the pattern overview dialog */
    first_item = 3,           /* GEM object of the first of the five pattern columns */
    overview_columns = 5,
    patterns_per_column = 20,
    last_pattern = 99,
    has_tracks = 0x40,        /* flag bit: a track of the pattern holds data; bits 0-3 = arrange columns A-D */
    name_left = 24,
    column_left = 94,
    column_labels = st_slot_fields_words + 0x134,
    edit_pattern_base = 30000, /* edit_list_event_value is passed 30000 + pattern */
    /* st_screen_flags_word results: pattern selected, pattern selected and edited. */
    selected_page = 5,
    edited_page = 7
};

static unsigned char *column_label(unsigned char mask)
{
    /* The original strings are "", "A", "B", "C", "D" in sequence. */
    unsigned char *labels = atari_mem + column_labels;
    if (!mask)
        return labels;
    for (int column = 0; column < columns; ++column) {
        if (mask == (1 << column))
            return labels + 1 + 2 * column;
    }
    return atari_mem + st_overview_multi_byte;
}

/* 0x129640 draw_pattern_overview_item */
short draw_pattern_overview_item(short item_index, short pattern)
{
    locate_pattern_overview_item(item_index);
    short top = st_word(st_overview_y_word);
    for (int row = 0; row < patterns_per_column; ++row, ++pattern) {
        short left = st_word(st_overview_x_word);
        draw_parameter_field(pattern, 1, left, top, 0, 0);
        unsigned char *flags = atari_mem + st_transform_work_long + pattern;
        if (*flags & has_tracks)
            enable_boxed_text();
        draw_field_text_at(name_width, (short)(left + name_left), top, pattern_name_address(pattern));
        disable_boxed_text();
        short result = draw_text_fast((short)(left + column_left), top, column_label(*flags & channel_mask));
        if (pattern >= last_pattern)
            return result;
        top = (short)(top + st_word(st_font_height_word));
    }
    return 0;
}

/* 0x12972C refresh_pattern_overview */
short refresh_pattern_overview(void)
{
    if (st_word(st_overview_pending_word)) {
        hide_mouse();
        st_put_word(st_overview_pending_word, 0);
        short result = 0;
        for (int column = 0; column < overview_columns; ++column)
            result = draw_pattern_overview_item((short)(first_item + column),
                                                (short)(1 + column * patterns_per_column));
        restore_mouse_shape(result);
    }
    return 0;
}

/* Builds one flag byte per pattern: has_tracks, plus a bit for each arrange column that uses it. */
static void collect_patterns(unsigned char *flags)
{
    short object = first_track;
    for (int pattern = 1; pattern <= last_pattern; ++pattern) {
        flags[pattern] = 0;
        for (int track = 0; track < tracks_per_pattern; ++track) {
            if (object_has_data(object++))
                flags[pattern] = has_tracks;
        }
    }

    unsigned char *event = st_pointer((uint32_t)svc_15(object_header, arrange_object));
    for (; packed_tick(event) < tick_mask - 1; event += record_size) {
        if (!(event[0] & continuation))
            flags[event[0]] |= 1U << (event[record_size - 1] & channel_mask);
    }
}

/* 0x129772 show_pattern_overview */
void show_pattern_overview(void)
{
    unsigned char *flags = atari_mem + st_transform_work_long;
    for (;;) {
        collect_patterns(flags);
        st_put_word(st_page_refresh_word, last_pattern);
        st_put_word(st_overview_pending_word, last_pattern);
        st_write_pointer(atari_mem + st_page_update_hook, (const void *)(uintptr_t)refresh_pattern_overview);
        short item = run_dialog_default(overview_dialog, 0, 0, atari_mem + st_overview_fields_byte, flags, 1);
        if (item < first_item || item >= first_item + overview_columns)
            return;

        short distance = (short)(st_word(st_baseline_word) + st_word(st_mouse_y_word) - st_word(st_overview_y_word));
        int first = 1 + (item - first_item) * patterns_per_column;
        short pattern = (short)(first + distance / st_word(st_font_height_word));
        if (pattern > last_pattern)
            pattern = last_pattern;
        select_pattern(pattern, silent_selection);
        /* Button mask 2 is the right button. */
        if (st_word(st_initial_buttons_word) != 2 || st_word(st_editor_open_word)) {
            /* With a modifier key held, the pattern goes to edit_list_event_value. */
            if (st_word(st_event_keys_word) && !st_word(st_editor_open_word)) {
                edit_list_event_value((short)(edit_pattern_base + pattern));
                st_put_word(st_screen_flags_word, edited_page);
            } else {
                st_put_word(st_screen_flags_word, selected_page);
            }
            return;
        }

        /* Right-click outside the editor returns to the list after clearing. */
        copy_saved_screen_area();
        st_put_word(st_selected_pattern_word, 0);
        change_pattern(pattern);
        confirm_clear_pattern_bank();
        redraw_tracks_and_parameters();
    }
}

/* 0x1298E8 locate_pattern_overview_item */
void locate_pattern_overview_item(short item_index)
{
    objc_offset((struct OBJECT *)st_cell_pointer(st_page_tree_ptr), item_index,
                atari_mem + st_overview_x_word, atari_mem + st_overview_y_word);
    st_put_word(st_overview_y_word, st_word(st_baseline_word) + st_word(st_overview_y_word));
}
