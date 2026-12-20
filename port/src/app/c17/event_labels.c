/* Event labels are read from the original language and device tables. */
#include "event_display.h"

enum {
    /* Pseudo event numbers (data 1 of status 0x70) */
    variant_event = 65,      /* its name depends on the low bits of its extension's last byte */
    first_unused = 27,       /* 27-48 have no name of their own; the name table resumes at 49 */
    next_named = 49,
    variant_mask = 7,
    default_key = 5,
    variant_keys = 0x1b0,    /* byte offset of the variant name keys (3 bytes each) in st_value_keys_words */
    /* SysEx manufacturer IDs: 1-0x30 in four tables of 12, 0x40-0x4C in the Japanese table */
    group_size = 12,
    last_grouped = 0x30,
    japanese_first = 0x40,
    japanese_last = 0x4c,
    fostex = 0x51,
    tempo_format = 0xa4,     /* tempo with two decimals (tempo_digits in field_edit.h) */
    tempo_x = 296,
    relative_zero = 128      /* pseudo event 2 stores its signed value offset by this */
};

/* 0x12EBEA enable_boxed_text */
void enable_boxed_text(void)
{
    st_put_word(st_boxed_text_word, 1);
}

/* 0x12EBF4 disable_boxed_text */
void disable_boxed_text(void)
{
    st_put_word(st_boxed_text_word, 0);
}

/* 0x1250FC draw_value_name_text */
void draw_value_name_text(short left, short baseline)
{
    int index = decoded(st_note_ptr);
    if (index == variant_event || (index >= first_unused && index < next_named)) {
        /* Five variants of event 65, followed by the shared fallback key. */
        int key = default_key;
        if (index == variant_event) {
            key = st_pointer(st_cursor_value())[2 * record_size - 1] & variant_mask;
            if (key > 4)
                key = 4;
        }
        void *name = find_text(atari_mem + st_value_keys_words + variant_keys + key * 3);
        draw_field_text(left, baseline, name);
        return;
    }
    if (index >= next_named)
        index -= next_named - first_unused;
    uint32_t table = be_read32(atari_mem + st_value_names_ptr);
    draw_field_text_at(label_width, left, baseline, st_pointer(table + (short)(index * label_width)));
}

/* 0x126E76 draw_manufacturer_table_entry */
void draw_manufacturer_table_entry(short index, short left, short baseline, void *table)
{
    draw_field_text_at(label_width, left, baseline, (unsigned char *)table + (short)(index * label_width));
}

/* 0x126E96 draw_manufacturer_name */
void draw_manufacturer_name(short maker, short left, short baseline)
{
    static const enum st_cell groups[] = {
        st_maker_sequential_text, st_maker_ada_text, st_maker_harmony_text, st_maker_twister_text
    };
    if (maker >= 1 && maker <= last_grouped) {
        int group = (maker - 1) / group_size;
        draw_manufacturer_table_entry((short)((maker - 1) % group_size), left, baseline, atari_mem + groups[group]);
    } else if (maker >= japanese_first && maker <= japanese_last) {
        draw_manufacturer_table_entry((short)(maker - japanese_first), left, baseline, atari_mem + st_maker_kawai_text);
    } else {
        text_at(left, baseline, atari_mem + (maker == fostex ? st_fostex_text : st_empty_label_text));
    }
}

/* Each controller string includes a terminating zero after its 13 columns.
   Creator treats any nonzero pedal value as on. Mode messages have their
   own rules, including controller 126 with zero data showing Omni off. */
static int controller_label(short control, short value)
{
    /* The two label indices are for zero and nonzero data respectively.
       A negative index selects the blank field. */
    static const struct {
        unsigned char number;
        signed char zero, nonzero;
    } labels[] = {
        {1, 0, 0}, {2, 1, 1}, {4, 2, 2}, {5, 3, 3}, {6, 4, 4},
        {7, 5, 5}, {8, 6, 6}, {10, 7, 7}, {11, 8, 8},
        {64, 10, 9}, {65, 12, 11}, {66, 14, 13}, {67, 16, 15}, {69, 17, 17},
        {92, 18, 18}, {93, 19, 19}, {94, 20, 20}, {95, 21, 21}, {96, 22, 22}, {97, 23, 23},
        {122, 24, 25}, {123, 26, -1}, {124, 27, -1}, {125, 28, -1}, {126, 27, 29}, {127, 30, 30}
    };
    for (size_t index = 0; index < sizeof labels / sizeof labels[0]; ++index) {
        if (labels[index].number == control)
            return value ? labels[index].nonzero : labels[index].zero;
    }
    return -1;
}

/* 0x126F5E draw_controller_name */
void draw_controller_name(short control, short value, short left, short baseline)
{
    int index = controller_label(control, value);
    int offset = index < 0 ? st_empty_label_text : st_controller_names_text + index * (label_width + 1);
    text_at(left, baseline, atari_mem + offset);
}

/* 0x126CBE draw_event_value_name */
short draw_event_value_name(short left, short baseline)
{
    short column = (short)(left + label_x);
    short note = decoded(st_note_ptr);
    short value = decoded(st_velocity_ptr);
    switch (decoded(st_status_ptr) & status_mask) {
    case controller_change:
        draw_controller_name(note, value, column, baseline);
        return 0;
    case system_status:
        draw_manufacturer_name(note, column, baseline);
        return 0;
    case special_status:
        draw_value_name_text(column, baseline);
        return 0;
    case note_on:
        if (value)
            return value;
        break;
    }
    return text_at(column, baseline, atari_mem + st_empty_label_text);
}

/* 0x126C24 draw_pseudo_event_value */
short draw_pseudo_event_value(short left, short baseline)
{
    short kind = decoded(st_note_ptr);
    if (kind == 1) {
        long hundredths = read_hundredths_extension();
        if (hundredths) {
            number_at(hundredths, tempo_format, left + value_x + char_width, baseline);
            text_at(left + tempo_x, baseline, atari_mem + st_tempo_event_text);
            return 1;
        }
    }
    short value = read_extended_event_value();
    if (kind == 2)
        value -= relative_zero;
    number_at(value, decimal_format, left + value_x, baseline);
    return 0;
}

static void box_column(short selected, int column)
{
    if (selected && st_word(st_event_column_word) == column)
        enable_boxed_text();
}

/* 0x12710E draw_cursor_event_value */
short draw_cursor_event_value(short selected)
{
    int status = decoded(st_status_ptr) & status_mask;
    short left = st_word(st_arrange_x_word);
    short baseline = row_baseline(st_word(st_cursor_row_word));
    box_column(selected, 3);
    number_at(decoded(st_note_ptr), note_format(status), left + pitch_x, baseline);
    disable_boxed_text();

    box_column(selected, 4);
    short value = decoded(st_velocity_ptr);
    if (status == note_on && !value)
        text_at(left + value_x, baseline, atari_mem + st_note_off_text);
    else if (status == program_change || status == channel_pressure)
        text_at(left + value_x, baseline, atari_mem + st_empty_value_text);
    else {
        if (status == special_status)
            value = read_extended_event_value();
        number_at(value, decimal_format, left + value_x, baseline);
    }
    disable_boxed_text();

    box_column(selected, duration_column);
    draw_event_value_name(left, baseline);
    disable_boxed_text();
    return 0;
}
