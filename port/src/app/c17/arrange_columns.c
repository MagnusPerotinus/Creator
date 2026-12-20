/* Copy one field to the next visible entry, or repeat to the end.
   In the graphical view only the source column participates. */
#include "arrange_commands.h"
#include <string.h>

/* Option bits of copy_arrange_values_command, from the main page keys (main_keys.c):
   u/U channel masks, t/T transpose, b offset; the upper-case keys set `repeat`. */
enum {
    repeat = 1,
    field_mask = 6,
    copy_masks = 0,
    copy_transpose = 2,
    copy_offset = 4,
    last_copy_tick = 0xfff00,       /* past this the column search has hit the list's end marker */
    column_spacing = 40,
    column_origin = 25,
    column_label = 12,
    list_spacing = 18,
    list_origin = 117,
    clear_width = 183,
    clear_height = 6,
    end_column_notes = 0x4000       /* loader request 0x4A03A: end the notes of the column's 16 tracks */
};

/* 0x112B94 copy_arrange_values_command */
void copy_arrange_values_command(short options)
{
    if (check_arrange_event())
        return;
    uint32_t saved = st_cursor_value();
    copy_arrange_values(options);
    if ((options & repeat) || !st_word(st_arrange_view_word) || check_arrange_event())
        st_set_cursor(saved);
    read_arrange_entry();
    if (!(options & repeat) && !st_word(st_arrange_view_word))
        editor_cursor_down();
    else
        redraw_editor();
    if (!st_word(st_arrange_view_word))
        draw_offset_sign();
}

/* Graphical view: move the cursor forward to the next entry in `column`; false at the list's end. */
static bool select_column(short column)
{
    unsigned char *event = st_pointer(st_cursor_value());
    while ((event[record_size - 1] & channel_mask) != column) {
        event = following_entry(event);
        if ((be_read32(event) & tick_mask) > last_copy_tick)
            return false;
    }
    st_set_cursor(st_address(event));
    return true;
}

/* 0x112C02 copy_arrange_values: copy the channel masks, transpose or offset of the cursor entry
   to the entries the cursor reaches; with `repeat` until the list ends or the panic key is pressed. */
void copy_arrange_values(short options)
{
    read_arrange_entry();
    long offset = st_long(st_entry_offset_long);
    short first = st_word(st_channels_first_word);
    short second = st_word(st_channels_second_word);
    short column = (short)(decoded(st_status_ptr) & column_mask);
    short transpose = decoded(st_velocity_ptr);
    check_panic_key();
    do {
        if (st_word(st_arrange_view_word) && !select_column(column))
            return;
        if (check_arrange_event())
            return;
        read_arrange_entry();
        switch (options & field_mask) {
        case copy_masks:
            st_put_word(st_channels_first_word, first);
            st_put_word(st_channels_second_word, second);
            break;
        case copy_transpose:
            set_decoded(st_velocity_ptr, transpose);
            break;
        case copy_offset:
            st_put_long(st_entry_offset_long, offset);
            break;
        default:
            break;
        }
        write_arrange_entry();
    } while ((options & repeat) && !check_panic_key());
}

/* 0x112CCC set_arrange_channel_masks */
void set_arrange_channel_masks(short first, short second)
{
    if (check_arrange_event())
        return;
    read_arrange_entry();
    st_put_word(st_channels_first_word, first);
    st_put_word(st_channels_second_word, second);
    write_arrange_entry();
}

/* 0x112CFC clear_column_patterns */
void clear_column_patterns(void)
{
    memset(atari_mem + st_column_flags_byte, 0, columns);
}

/* 0x112D0C refresh_column_patterns */
void refresh_column_patterns(void)
{
    clear_column_patterns();
    for (int row = 0; row < st_word(st_visible_rows_word); ++row) {
        if (row_address(row)) {
            find_column_patterns((long)(be_read32(st_pointer(row_address(row))) & tick_mask));
            break;
        }
    }
    draw_column_patterns();
}

/* 0x112D50 find_column_patterns: note for each column the pattern number of the last entry that
   starts before `tick`, i.e. the pattern each column plays there. */
void find_column_patterns(long tick)
{
    tick &= tick_mask;
    if (tick == tick_mask)
        return;
    unsigned char *event = st_pointer((uint32_t)svc_15(object_header, arrange_object));
    for (; packed_tick(event) < tick; event += record_size) {
        if (!(event[0] & continuation))
            atari_mem[st_column_flags_byte + (event[record_size - 1] & column_mask)] = event[0];
    }
}

/* 0x112DA4 update_column_patterns */
void update_column_patterns(void)
{
    clear_column_patterns();
    long height = st_word(st_area_y_word) - st_long(st_arrange_origin_long);
    find_column_patterns(pc_lmul(height, st_word(st_arrange_scale_word)));
    draw_column_patterns();
}

/* 0x112DD0 clear_arrange_list_area */
void clear_arrange_list_area(void)
{
    short top = (short)(st_word(st_arrange_y_word) - st_word(st_font_height_word) - 4);
    clear_rectangle(st_word(st_arrange_x_word), top, clear_width, clear_height);
}

/* 0x112DF6 draw_column_patterns */
void draw_column_patterns(void)
{
    set_font_small();
    st_put_word(st_boxed_text_word, 0);
    for (short column = 0; column < columns; ++column) {
        int left = st_word(st_arrange_view_word) ? arrange_column_x(column) + column_label :
                   st_word(st_arrange_x_word) + column * list_spacing + list_origin;
        short top = (short)(st_word(st_arrange_y_word) - st_word(st_font_height_word));
        draw_parameter_field((signed char)atari_mem[st_column_flags_byte + column], 0, (short)left, top, 0, 0);
    }
    set_font_normal();
}

/* 0x11B6D4 arrange_column_x */
short arrange_column_x(short column)
{
    return (short)(st_word(st_area_x_word) + column * column_spacing + column_origin);
}

/* 0x11EB1C toggle_arrange_column_mute */
void toggle_arrange_column_mute(short column_index, short item_index)
{
    int column = column_index & column_mask;
    unsigned char *off = st_cell_pointer(st_column_off_ptr) + column * 2;   /* loader 0x49FAC: 4 words */
    bool mute = !be_read16(off);
    be_write16(off, mute);
    if (mute)
        main_object_select(item_index);
    else
        main_object_deselect(item_index);
    set_decoded(st_end_notes_ptr, column | end_column_notes);
    set_decoded(st_relocate_ptr, relocation_mask);   /* 0x0B in 0x4A038: the play routine relocates */
    wait_mouse_release();
}
