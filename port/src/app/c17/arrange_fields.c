/* Arrange row fields use the same seven-word descriptors as the main page. */
#include "arrange_commands.h"

/* name_descriptor and time_descriptor are ST addresses of field descriptors in the program's data;
   the *_format values are field formats for draw_main_field_value, the *_object values the main
   tree objects that show the cursor entry's values. */
enum {
    input_mouse = 1,
    arrange_fields = 7,
    name_descriptor = 0x331aa,
    time_descriptor = 0x3227c,
    descriptor_bytes = 14,
    name_width = 8,
    name_capacity = 22,
    name_left = 40,
    sign_left = 32,
    start_format = 0x47,
    edited_format = 0x48,
    length_format = 0x4c,
    offset_format = 0x4d,
    time_format = 0x3c,
    text_format = 0xbe,
    transpose_object = 0x61,
    time_object = 0x67,
    length_object = 100,
    offset_object = 0x5e,
    result_byte = 0xff              /* svc_1E: low byte != 0 when the sort moved events */
};

static short boundary(int column)
{
    return (short)be_read16(atari_mem + st_arrange_edges_word + column * 2);
}

static long edit_main(long value, short step)
{
    unsigned char *descriptor = atari_mem + st_field_table_word + st_word(st_active_field_word) * descriptor_bytes;
    return change_field_value(value, step, (long)st_address(descriptor), 0, 0, 0, 0, 0, 0, 0);
}

static short baseline(void)
{
    return row_baseline(st_word(st_cursor_row_word));
}

/* 0x111C62 arrange_list_click: a click in the list picks the field column under the mouse; on the
   cursor row it edits that field, on another row it moves the cursor there. */
void arrange_list_click(short step)
{
    if (st_word(st_arrange_view_word)) {
        arrange_view_click();
        return;
    }
    if (st_word(st_field_input_word) != input_mouse) {
        st_put_word(st_event_column_word, 0);
        edit_list_event_value(step);
        return;
    }
    short row = mouse_row_from_baseline(st_word(st_arrange_y_word));
    set_decoded(st_step_mode_ptr, 1);
    short column = 0;
    short mouse_x = (short)(st_word(st_mouse_x_word) - st_word(st_arrange_x_word));
    for (short index = 0; index < arrange_fields; ++index) {
        if (boundary(index) < mouse_x) {
            column = index;
            st_put_word(st_event_column_word, index);
        }
    }
    if (row == st_word(st_cursor_row_word)) {
        edit_list_event_value(mouse_value_step());
    } else {
        if (select_event_row(column, row))
            show_cursor_arrange_entry();
        st_run_cursor(st_decode_callback);
    }
}

/* 0x111F14 edit_arrange_entry_name */
void edit_arrange_entry_name(void)
{
    if (check_arrange_event())
        return;
    uint32_t saved = st_cursor_value();
    char name[name_capacity] = {0};
    read_arrange_entry_name(name);
    if (!st_word(st_screen_flags_word))
        st_put_word(st_screen_flags_word, 2);
    if (compare_text(name_width, (char *)atari_mem + st_pattern_label_text, name))
        name[0] = 0;   /* the default label starts the edit empty; an empty result keeps the old name */
    short top = baseline();
    if (st_word(st_arrange_view_word) && top < st_word(st_arrange_drag_y_word))
        top = st_word(st_arrange_drag_y_word);
    short left = (short)(st_word(st_arrange_x_word) + name_left);
    change_field_value(0, 0, (long)st_address(atari_mem + name_descriptor), left, top, 0, 0, (long)st_address(name), 0, 0);
    if (name[0])
        write_arrange_name_records((unsigned char *)name);
    st_set_cursor(saved);
}

static void commit_time(void)
{
    write_arrange_entry();
    st_run_cursor(st_decode_callback);
    find_pattern_length();
}

/* 0x111FD2 edit_arrange_entry_time */
short edit_arrange_entry_time(short step)
{
    long value = st_long(st_entry_time_long);
    short amount = position_step_at_mouse(0, 0, value, 0, step);
    short left = (short)(boundary(st_word(st_event_column_word)) + st_word(st_arrange_x_word));
    value = change_field_value(value, amount, (long)st_address(atari_mem + time_descriptor), left, baseline(), 0, 0, 0, 0, 0);
    st_put_long(st_entry_time_long, value);
    commit_time();
    if (svc_1E(arrange_events()) & result_byte)
        return redraw_editor();
    draw_pattern_length();
    draw_main_field_value(value, edited_format, time_object, 0);
    st_put_long(st_arrange_edit_long, st_long(st_entry_time_long) + first_bar);
    return draw_main_field_value(st_long(st_entry_offset_long), offset_format, offset_object, 0);
}

/* 0x1120A8 edit_arrange_entry_length */
void edit_arrange_entry_length(short step)
{
    if (check_arrange_event())
        return;
    read_arrange_entry();
    st_put_long(st_entry_time_long, edit_main(st_long(st_entry_time_long), step));
    commit_time();
    if (sort_list_and_redraw()) {
        enable_boxed_text();
        draw_parameter_field(st_long(st_entry_time_long), start_format, st_word(st_arrange_x_word), baseline(), 0, 0);
        disable_boxed_text();
        draw_pattern_length();
    }
    st_put_word(st_refresh_pending_word, 1);
}

/* 0x112156 edit_arrange_transpose */
void edit_arrange_transpose(short step)
{
    if (check_arrange_event())
        return;
    long value = edit_main(decoded(st_velocity_ptr) - zero_transpose, step);
    set_decoded(st_velocity_ptr, (short)value + zero_transpose);
    st_run_cursor(st_encode_callback);
    st_put_word(st_refresh_pending_word, 1);
}

/* 0x1123AA edit_arrange_entry_offset */
void edit_arrange_entry_offset(short step)
{
    if (check_arrange_event())
        return;
    read_arrange_entry();
    st_put_long(st_arrange_edit_long, st_long(st_entry_time_long) + first_bar);
    st_put_long(st_entry_offset_long, edit_main(st_long(st_entry_offset_long), step));
    commit_time();
    if (sort_list_and_redraw()) {
        draw_pattern_length();
        draw_offset_sign();
    }
}

static void redraw_column_or_list(void)
{
    if (st_word(st_arrange_view_word))
        redraw_arrange_column((short)(st_pointer(st_cursor_value())[record_size - 1] & channel_mask));
    else
        redraw_editor();
}

/* 0x112250 move_arrange_entry */
void move_arrange_entry(short step)
{
    if (check_arrange_event())
        return;
    uint32_t saved = st_cursor_value();
    long start = position();
    short status = decoded(st_status_ptr);
    st_put_long(st_arrange_edit_long, start);
    bool found = seek_channel_event((short)(status & channel_mask)) != 0;
    st_set_cursor(saved);
    if (found) {
        long original = position() - start;
        long length = edit_main(original, step);
        st_put_long(st_pattern_length_long, length);
        if (length != original && length >= 0) {
            check_panic_key();
            shift_column_events(length - original, (short)(status & column_mask), st_pointer(st_cursor_value()));
            svc_1E(arrange_events());
            st_set_cursor(saved);
            redraw_column_or_list();
        }
    }
    hide_mouse();
    restore_mouse_shape(draw_pattern_length());
}

/* 0x112432 sort_list_and_redraw */
short sort_list_and_redraw(void)
{
    if (!(svc_1E(arrange_events()) & result_byte) && !st_word(st_arrange_view_word))
        return 1;
    redraw_column_or_list();
    return 0;
}

/* 0x1124CC show_cursor_arrange_entry */
short show_cursor_arrange_entry(void)
{
    short error = check_arrange_event();
    if (error)
        return error;
    disable_boxed_text();
    if (arrange_pattern_coupled_while_stopped())
        select_pattern(decoded(st_note_ptr), 1);
    hide_mouse();
    find_pattern_length();
    draw_pattern_length();
    read_arrange_entry();
    draw_main_field_value(decoded(st_velocity_ptr) - zero_transpose, 2, transpose_object, 0);
    st_put_word(st_arrange_column_word, decoded(st_status_ptr) & column_mask);
    st_put_long(st_arrange_edit_long, st_long(st_entry_time_long) + first_bar);
    st_put_long(st_tick_offset_long, st_long(st_entry_time_long));
    publish_arrange_tick_offset();
    draw_main_field_value(st_long(st_entry_time_long), time_format, time_object, 0);
    draw_main_field_value(st_long(st_entry_offset_long), offset_format, offset_object, 0);
    return draw_channel_flags();
}

/* 0x112626 draw_pattern_length */
short draw_pattern_length(void)
{
    long length = st_long(st_pattern_length_long);
    if (length == tick_mask || !length) {
        void *text = find_text(atari_mem + (length ? st_open_length_byte : st_zero_length_byte));
        return draw_main_field_value(0, text_format, length_object, (long)st_address(text));
    }
    return draw_main_field_value(length, length_format, length_object, 0);
}

/* 0x112484 draw_offset_sign */
void draw_offset_sign(void)
{
    long offset = st_long(st_entry_offset_long);
    char sign[] = {(char)(offset < 0 ? '-' : offset > 0 ? '+' : ' '), 0};
    draw_text_in_box((short)(st_word(st_arrange_x_word) + sign_left), baseline(), sign);
}
