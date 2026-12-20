/* A groove page has eight candidate subdivisions. Score complete paths
   through one quarter note, then replay only the lowest-cost path. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "event_fields.h"

#include <string.h>

/* Groove page layout: one byte per candidate slot in each row of eight. Row 0 holds the
   input grid, then segment length index, preference, minimum notes, capture window and output
   grid; bytes 48 and 49 are the repeat bonus and the "quantize to input first" flag. */
enum {
    candidates = 8,
    segment_row = 8,
    preference_row = 16,
    minimum_row = 24,
    capture_row = 32,
    output_row = 40,
    repeat_bonus = 48,
    apply_input = 49,
    disabled = 10,          /* grid value of an unused slot (output: same as input) */
    max_segment = 4,
    max_preference = 12,
    max_depth = 15,
    path_end = 99,          /* terminator of a slot path */
    quarter = 192,          /* ticks per quarter note */
    too_few_notes = 10000,  /* cost penalty when a segment has fewer notes than its minimum */
    repeat_scale = 20,
    column_break = 580,     /* pixel column where the display wraps to a second line */
    display_delay = 1800,   /* mouse polls before scrolling on; a button press skips the wait */
    default_preference = 5,
    row_height = 40,
    bar_height = 38,
    /* draw_parameter_field formats: small_font (0x4000) with grid denominator (0x0e),
       format 3 and the groove label format 4. */
    grid_format = 0x400e,
    score_format = 0x4003,
    overflow_format = 0x4004,
    score_offset = 10,
    overflow_offset = 30,
    first_groove = 11,      /* track parameter 4 values from 11 select groove page value - 11 */
    work_bytes = 4000,
    slot_dialog = 27,       /* resource tree of the groove quantize dialog */
    /* Field descriptor offsets in st_slot_rows_words for the source and result list rows. */
    row_descriptor = 0x76 * 2,
    result_descriptor = 0x7e * 2
};

static unsigned char *page(void)
{
    return st_cell_pointer(st_groove_page_long);
}

static void warning(enum st_cell text)
{
    form_alert(1, (const char *)atari_mem + text);
}

static short capture(int slot)
{
    short ticks = (int8_t)page()[capture_row + slot];
    return decoded(st_double_rate_ptr) ? (short)(2 * ticks) : ticks;
}

static short span(int slot)
{
    unsigned char *segment = page() + segment_row + slot;
    if (*segment > max_segment) {
        warning(st_repair_segment_text);
        *segment = max_segment;
    }
    return (short)be_read16(atari_mem + st_grid_ticks_word + *segment * 2);
}

/* Cost of quantizing one segment with a slot: the note score weighted by preference, less a bonus
   for repeating the previous slot, plus a penalty when too few notes were found. */
static long segment_cost(int slot, short previous)
{
    long notes = st_long(st_note_count_long);
    if (!notes)
        return 0;
    unsigned char *preference = page() + preference_row + slot;
    if (*preference > max_preference)
        *preference = default_preference;
    short weight = (short)(max_preference + 1 - *preference);
    long cost = weight + pc_lmul(st_long(st_note_score_long), weight);
    if (slot == previous)
        cost -= (int8_t)page()[repeat_bonus] * repeat_scale;
    if (notes < (int8_t)page()[minimum_row + slot])
        cost += too_few_notes;
    return cost;
}

/* 0x12A200 quantize_segment
   Recursively tries every slot sequence that fills start..end and keeps the cheapest path. */
void quantize_segment(long cost, long start, long end, void *event, short previous)
{
    short depth = st_word(st_slot_depth_word);
    if (depth < 0 || depth > max_depth) {
        warning(st_deep_search_text);
        return;
    }
    if (end <= start) {
        /* The first entry is unused. Include it and the terminator in
           the copy. A tie keeps the first traversal in table order. */
        atari_mem[st_slot_next_byte + depth] = path_end;
        if (cost < st_long(st_best_cost_long)) {
            st_put_long(st_best_cost_long, cost);
            memcpy(atari_mem + st_slot_path_byte, atari_mem + st_slot_trial_byte, (size_t)depth + 2);
        }
        return;
    }

    st_put_word(st_slot_depth_word, depth + 1);
    if (depth == max_depth) {
        warning(st_deep_search_text);
    } else {
        for (short slot = 0; slot < candidates; ++slot) {
            short grid = (int8_t)page()[slot];
            short ticks = span(slot);
            if (grid == disabled || ticks <= 0 || pc_lmod(start - st_long(st_slot_origin_long), ticks)
                || ticks > end - start)
                continue;
            atari_mem[st_slot_next_byte + depth] = (unsigned char)slot;
            short saved = st_word(st_smoothed_word);
            void *next = quantize_range(0, start + ticks, grid, event, start, capture(slot));
            long total = cost + segment_cost(slot, previous);
            short last = st_long(st_note_count_long) > 1 ? slot : st_word(st_last_slot_word);
            quantize_segment(total, start + ticks, end, next, last);
            st_put_word(st_smoothed_word, saved);
        }
    }
    st_put_word(st_slot_depth_word, depth);
}

/* 0x1197A6 init_slot_quantize_layout */
void init_slot_quantize_layout(void)
{
    update_event_list_bounds();
    st_put_word(st_pixel_ticks_word, 4);
    st_put_word(st_list_row_word, row_height);
    st_put_word(st_bar_height_word, bar_height);
    st_put_word(st_bar_width_word, 4);
    st_put_word(st_row_20_word, 1);
    st_put_word(st_row_40_word, 0);
    st_put_word(st_list_enabled_word, 1);
}

/* 0x12A5A0 scroll_quantize_list_to_tick */
void scroll_quantize_list_to_tick(void *event)
{
    st_write_pointer(atari_mem + st_slot_row_ptr, event);
    set_list_start_position((long)(be_read32(event) & tick_mask));
    short width = (short)(st_word(st_pixel_ticks_word) * st_word(st_list_width_word));
    st_put_long(st_list_end_long, st_long(st_list_start_long) + width);
    draw_list_row_events(st_word(st_list_y_word), event, atari_mem + st_slot_rows_words + row_descriptor);
}

/* 0x12A5EA redraw_quantize_list_row */
void redraw_quantize_list_row(void)
{
    short top = (short)(st_word(st_list_row_word) + st_word(st_list_y_word));
    draw_list_row_events(top, st_cell_pointer(st_slot_row_ptr), atari_mem + st_slot_rows_words + result_descriptor);
}

static void display_grid(long start, short grid, void *event)
{
    if (st_long(st_list_end_long) < start) {
        redraw_quantize_list_row();
        for (int wait = 0; wait < display_delay; ++wait) {
            read_mouse();
            while (st_word(st_mouse_buttons_word)) {
                read_mouse();
                wait = display_delay;
            }
        }
        scroll_quantize_list_to_tick(event);
    }
    long pixel = pc_ldiv(start - st_long(st_list_start_long), st_word(st_pixel_ticks_word));
    short left = (short)(st_word(st_list_x_word) + pixel);
    short top = st_word(st_slot_y_word);
    st_put_word(st_slot_x_word, left);
    if (left < column_break) {
        draw_parameter_field(grid, grid_format, left, top, 0, 0);
        draw_parameter_field(st_long(st_best_cost_long), score_format, left, (short)(top + score_offset), 0, 0);
    } else {
        draw_parameter_field(grid, overflow_format, (short)(left - column_break), (short)(top + overflow_offset), 0, 0);
    }
}

/* 0x12A3D6 find_quantize_path
   Replays a chosen slot path, quantizing the notes for real; returns the next unprocessed event. */
void *find_quantize_path(long start, long end, void *event, void *path)
{
    const unsigned char *slots = path;
    for (int depth = 1; event; ++depth) {
        if (depth > max_depth) {
            warning(st_deep_path_text);
            break;
        }
        short slot = slots[depth];
        if (slot >= candidates)
            break;
        short input = (int8_t)page()[slot];
        short output = (int8_t)page()[output_row + slot];
        if (output == disabled)
            output = input;
        if (st_word(st_slot_display_word))
            display_grid(start, output, event);
        short window = capture(slot);
        long limit = start + span(slot);
        if (page()[apply_input] && output != input)
            quantize_range(1, limit, input, event, start, window);
        event = quantize_range(1, limit, output, event, start, window);
        if (st_long(st_note_count_long) > 1)
            st_put_word(st_last_slot_word, slot);
        start = limit;
        if (start > end)
            warning(st_bad_path_text);
    }
    return event;
}

/* Quantizes the whole list one quarter note at a time. When a quarter's path does not move past
   the first note, the next quarter is tried once before giving up. */
static void apply_slots(void *event)
{
    long end = quarter;
    void *first = NULL;
    while ((first = next_note_on(tick_mask - 1, event)) != NULL) {
        event = first;
        while (end <= (long)(be_read32(first) & tick_mask))
            end += quarter;
        for (int attempt = 0; ; ++attempt) {
            long start = end - quarter;
            st_put_long(st_slot_limit_long, INT32_MAX);
            st_put_long(st_best_cost_long, INT32_MAX);
            st_put_word(st_slot_depth_word, 0);
            st_put_long(st_slot_origin_long, start);
            quantize_segment(0, start, end, event, st_word(st_last_slot_word));
            /* An incomplete page has no path. Never reuse an earlier
               quarter's choices or loop indefinitely on the same note. */
            if (st_long(st_best_cost_long) != INT32_MAX)
                event = find_quantize_path(start, end, event, atari_mem + st_slot_path_byte);
            if (!event || end >= tick_mask)
                return;
            if (event != first)
                break;
            if (attempt) {
                warning(st_irregular_text);
                return;
            }
            end += quarter;
        }
    }
}

/* 0x12A60A quantize_in_slots */
void quantize_in_slots(short object, short display, short slot)
{
    st_run_cursor(st_decode_callback);
    if (object_edit_phase(1, 1, object))
        return;
    st_put_word(st_skip_extensions_word, 1);
    st_put_word(st_skip_attack_word, 0);
    st_write_pointer(atari_mem + st_groove_page_long, groove_table_address(slot));
    void *events = st_cell_pointer(st_object_events_ptr);
    st_put_word(st_operation_word, 1);
    st_put_word(st_event_mode_word, 2);
    shift_all_notes(events);
    short width = st_word(st_list_header_word);
    st_put_word(st_slot_display_word, display);
    if (display) {
        /* Object 4 of the dialog is the list area. */
        object_rectangle(4, st_cell_pointer(st_page_tree_ptr), atari_mem + st_list_x_word,
                         (long)st_address(atari_mem + st_list_y_word), (long)st_address(atari_mem + st_list_width_word),
                         (long)st_address(atari_mem + st_list_height_word));
        init_slot_quantize_layout();
        st_put_word(st_list_y_word, st_word(st_list_row_word) + st_word(st_list_y_word));
        st_put_word(st_list_header_word, 0);
        scroll_quantize_list_to_tick(events);
    }
    st_put_word(st_last_slot_word, -1);
    st_put_word(st_smoothed_word, 0);
    st_put_word(st_slot_y_word, 2 * st_word(st_list_row_word) + st_word(st_list_y_word) + 4);
    apply_slots(events);
    if (display)
        redraw_quantize_list_row();
    if (svc_30(st_cell_pointer(st_object_events_ptr)))
        set_decoded(st_end_notes_ptr, object);
    object_edit_phase(2, 0, object);
    if (display)
        st_put_word(st_list_header_word, width);
    st_put_word(st_slot_display_word, 0);
}

/* 0x12A7C8 apply_slot_quantize_settings */
short apply_slot_quantize_settings(void)
{
    if (st_word(st_slot_pending_word)) {
        st_put_word(st_slot_pending_word, 0);
        short object = st_word(st_slot_object_word);
        short setting = track_parameter_get(4, object);
        quantize_in_slots(object, 1, setting < first_groove ? 0 : (short)(setting - first_groove));
    }
    return 0;
}

/* 0x12A808 edit_slot_quantize */
void edit_slot_quantize(short object)
{
    unsigned char data[work_bytes] = {0};
    st_put_word(st_slot_pending_word, 1);
    st_write_pointer(atari_mem + st_page_update_hook, (const void *)(uintptr_t)apply_slot_quantize_settings);
    st_put_word(st_page_refresh_word, 1);
    st_put_word(st_slot_object_word, object);
    run_dialog_default(slot_dialog, 0, 0, atari_mem + st_slot_fields_words, data, 1);
}
