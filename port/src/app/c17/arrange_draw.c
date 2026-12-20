/* Bar ruler, pattern boxes and labels in the graphical Arrange window. */
#include "arrange_graphics.h"

/* first_baseline lies above any row, so the first bar line can always be labelled. */
enum {
    ruler_start = 64, tick_width = 17, first_baseline = -999, bar_format = 0x108,
    label_height = 6, number_height = 14, label_baseline = 5, error_baseline = 8,
    pattern_prefix = 7, pattern_name_width = 8, label_width = 9, first_line = 6,
    number_baseline = 9, single_number_x = 20, paired_number_x = 36, plus_x = 52, second_number_x = 60
};

/* 0x11B886 draw_arrange_bar_ruler: a tick and bar number at each bar line, skipping bars whose
   label would overlap the previous one; the first label goes on an even bar index only. */
void draw_arrange_bar_ruler(void)
{
    short top = st_word(st_area_y_word);
    short left = st_word(st_area_x_word);
    long tick = pc_lmul((short)(top - ruler_start) - st_long(st_arrange_origin_long), scale());
    tick = snap_tick(tick < 0 ? 0 : tick, 0, 0);
    short row = arrange_position_to_y(tick);
    short baseline = first_baseline;
    bool first = true;
    st_put_word(st_boxed_text_word, 0);
    set_font_small();
    clear_rectangle(left, top, ruler_width, st_word(st_area_height_word));
    while (row < (short)(area_bottom() + ruler_margin)) {
        position_to_bar(tick);
        short bar = st_word(st_current_bar_word);
        if (row >= (short)(top - ruler_margin) && baseline < row && (!first || !(bar & 1))) {
            first = false;
            fill_rectangle(left, row, tick_width, 1);
            baseline = (short)(row + label_height);
            short number = (short)(st_word(st_signature_offset_word) + bar + 1);
            draw_parameter_field(number, bar_format, (short)(left + 1), baseline, 0, 0);
        }
        long length = st_long(st_bar_ticks_long);
        if (length <= 0)
            break;
        tick += length;
        row = (short)(st_long(st_arrange_origin_long) + pc_ldiv(tick, scale()));
    }
    set_font_normal();
}

/* 0x11BAD6 draw_arrange_row: draw one pattern box in its column; the first box drawn in a column
   also clears the column above it. `offset` < 0 is a lead-in, `tail` the overlap with the next box. */
void draw_arrange_row(short left, short top, short width, void *entry, short bottom, short offset, short tail)
{
    short column = entry_column(entry);
    short first = st_word(st_area_y_word);
    if (!atari_mem[st_column_seen_byte + column]) {
        atari_mem[st_column_seen_byte + column] = 1;
        if ((short)(top - first) > 0)
            clear_rectangle(left, first, width, (short)(top - first));
    }
    if (bottom < first || top > area_bottom())
        return;
    if ((be_read16(entry) & packed_type_mask) != pattern_status) {
        draw_field_text((short)(left + 1), (short)(top + error_baseline), atari_mem + st_missing_pattern_text);
        form_alert(1, (char *)atari_mem + st_missing_pattern_alert_text);
        return;
    }

    clear_rectangle(left, (short)(bottom - 1), width, 1);
    short height = (short)(bottom - top - 3);
    ++left;
    ++top;
    width -= 2;
    draw_field_frame(left, top, width, height);
    /* Shade the lead-in and the overlap with the following pattern. */
    if (offset < 0) {
        fill_frame_pattern(left, top, width, (short)-offset);
        top = (short)(top - offset);
        height = (short)(height + offset);
    }
    if (tail > 2) {
        short overlap = (short)(tail - 2);
        height = (short)(height - overlap);
        fill_frame_pattern(left, (short)(top + height), width, overlap);
    }
    if (height <= 0)
        return;
    bool selected = entry == cursor_entry_address();
    st_put_word(st_boxed_text_word, selected);
    if (selected)
        fill_rectangle(left, top, width, height);
    else
        clear_rectangle(left, top, width, height);
    if (height > label_height && top >= (short)(first - ruler_margin))
        draw_arrange_entry_label(left, (short)(top + label_baseline), (short)(height > number_height), entry);
    st_put_word(st_boxed_text_word, 0);
}

/* 0x11BC4A draw_arrange_entry_label */
void draw_arrange_entry_label(short left, short baseline, short show_number, void *entry)
{
    uint32_t saved = st_cursor_value();
    st_set_cursor(st_address(entry));
    short pattern = *(signed char *)entry;
    char name[entry_bytes] = {0};
    read_arrange_entry_name(name);
    /* An entry still named with the default prefix shows the pattern's own name instead. */
    if (compare_text(pattern_prefix, (char *)atari_mem + st_arrange_pattern_text, name)) {
        copy_bytes(pattern_name_width, name, pattern_name_address(pattern));
        name[pattern_name_width] = ' ';
    }
    bool paired = paired_tracks();
    draw_field_text_at(paired ? label_width : first_line, left, baseline, name);
    if (show_number) {
        if (!paired)
            draw_field_text_at(3, left, (short)(baseline + label_height), name + first_line);
        set_font_medium();
        short number_row = (short)(baseline + number_baseline);
        if (paired) {
            draw_field_text((short)(left + plus_x), number_row, atari_mem + st_plus_label_byte);
            draw_parameter_field(pattern + 1, 1, (short)(left + second_number_x), number_row, 0, 0);
        }
        short number_x = (short)(left + (paired ? paired_number_x : single_number_x));
        draw_parameter_field(pattern, 1, number_x, number_row, 0, 0);
        set_font_small();
    }
    st_set_cursor(saved);
}
