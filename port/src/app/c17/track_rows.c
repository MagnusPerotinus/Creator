/* Main track list. A newly empty row still needs one clearing pass. */
#include "pattern_panel.h"

enum {
    small_height = 8,
    small_width = 6,
    normal_height = 16,
    swap_pending = 10,
    number_indent = -19,
    track_number_format = 25,
    gap_indent = 62,
    name_offset = 22,
    output_label_indent = 69,
    star_flag = 0x100,          /* bits of track header word 0, shown as '*', 'c' and 'f' */
    c_flag = 0x200,
    f_mask = 0xff
};

/* 0x123A98 set_text_metrics
   Paired tracks (32 rows) use half-height rows; with the 16-pixel font the
   list also moves up and uses the medium font. */
void set_text_metrics(void)
{
    short height = st_word(st_font_height_word);
    bool paired = decoded(st_paired_tracks_ptr) != 0;
    bool compact = paired && height == normal_height;
    st_put_word(st_track_height_word, paired ? small_height : height);
    st_put_word(st_track_y_word, st_word(st_main_text_y_word) - (compact ? small_width : 0));
    st_put_word(st_text_cell_word, compact ? small_width : st_word(st_baseline_word));
    st_put_word(st_last_row_word, compact ? last_paired_row : tracks_per_pattern - 1);
}

/* 0x123A90 restore_parameter_font */
short restore_parameter_font(void)
{
    return set_font_normal();
}

/* 0x123A7E set_font_for_32_tracks */
void set_font_for_32_tracks(void)
{
    if (st_word(st_last_row_word) == last_paired_row)
        set_font_medium();
}

/* 0x123AEA redraw_track_list */
void redraw_track_list(void)
{
    set_text_metrics();
    short selected = st_word(st_selected_track_word);
    hide_mouse();
    draw_pattern_name_by_number(st_word(st_selected_pattern_word));
    short track = 0;
    for (; track <= st_word(st_last_row_word); ++track) {
        st_put_word(st_selected_track_word, track);
        if (track == selected)
            enable_boxed_text();
        draw_track_row();
        disable_boxed_text();
    }
    st_put_word(st_selected_track_word, track);
    if (st_word(st_redraw_depth_word) >= full_redraw)
        track = draw_channel_flags();
    st_put_word(st_redraw_depth_word, 0);
    st_put_word(st_selected_track_word, selected);
    restore_mouse_shape(track);
}

/* 0x123808 redraw_track_row */
void redraw_track_row(void)
{
    hide_mouse();
    restore_mouse_shape(draw_track_row());
}

static bool populated(short track)
{
    int slot = track + (st_word(st_selected_pattern_word) + 1) * tracks_per_pattern;
    long entry = song_header_get((short)(directory_offset + slot * object_slot_bytes));
    return song_header_get(directory_offset) != entry;
}

static unsigned char *track_field(short offset, short track)
{
    return st_pointer((uint32_t)object_field_address(offset, track, st_word(st_selected_pattern_word)));
}

/* 0x12381C draw_track_row
   Draw number, name, flags, parameter and output of the row in
   st_selected_track_word. Rows that are and were empty are skipped unless a
   redraw depth is set. */
short draw_track_row(void)
{
    short track = st_word(st_selected_track_word);
    bool present = populated(track);
    unsigned char *previous = atari_mem + st_row_populated_byte + track;
    if (!present && !*previous && !st_word(st_redraw_depth_word))
        return 0;

    *previous = present;
    short top = track_top(track);
    set_font_for_32_tracks();
    draw_parameter_field(track, track_number_format, parameter_left(number_indent), top, 0, 0);
    if (st_word(st_redraw_depth_word) >= full_redraw) {
        draw_field_text(parameter_left(-3), top, atari_mem + st_empty_track_text + name_width - 1);
        draw_field_text(parameter_left(gap_indent), top, atari_mem + st_track_gap_text);
    }
    draw_field_text(parameter_left(0), top, track_field(name_offset, track));
    draw_track_flags(st_word(st_selected_track_word));
    draw_selected_track_parameter();
    set_font_small();
    draw_track_output_name();
    return set_font_normal();
}

/* 0x12390E redraw_track_flags */
void redraw_track_flags(short track_index)
{
    set_font_for_32_tracks();
    hide_mouse();
    draw_track_flags(track_index);
    restore_mouse_shape(0);
    restore_parameter_font();
}

/* 0x123936 draw_track_flags */
void draw_track_flags(short track_index)
{
    short boxed = st_word(st_boxed_text_word);
    st_put_word(st_boxed_text_word, populated(track_index));
    uint16_t flags = be_read16(track_field(0, track_index));
    atari_mem[st_track_flag_byte] = ' ';
    atari_mem[st_track_flag_tail_byte] = ' ';
    if (flags & star_flag) {
        atari_mem[st_track_flag_tail_byte] = '*';
    } else {
        if (flags & f_mask)
            atari_mem[st_track_flag_tail_byte] = 'f';
        if (flags & c_flag)
            atari_mem[st_track_flag_byte] = 'c';
    }
    draw_field_text(st_word(st_track_flags_x_word), track_top(track_index), atari_mem + st_track_flag_byte);
    st_put_word(st_boxed_text_word, boxed);
    /* Kept from the original: drawing the flags also performs a pending swap of
       directory entries 1 and 0 (record buffer and empty object) during playback. */
    if (st_word(st_global_position_word) == swap_pending && decoded(st_run_ptr)) {
        st_put_word(st_global_position_word, 0);
        swap_pattern_entries(1, 0);
    }
}

/* 0x123A04 redraw_track_output_name */
void redraw_track_output_name(void)
{
    hide_mouse();
    set_font_small();
    draw_track_output_name();
    restore_mouse_shape(set_font_normal());
}

/* 0x123A24 draw_track_output_name */
void draw_track_output_name(void)
{
    void *name = output_name_address(selected_header(output_field));
    draw_field_text_at(name_width, parameter_left(output_label_indent), track_top(st_word(st_selected_track_word)),
                       name);
}
