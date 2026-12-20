/* Track header names, empty header defaults and the GEM title overlay. */
#include "pattern_panel.h"
#include <string.h>

enum {
    direct_object = -99,        /* init_object track value: pattern is already an object number */
    name_offset = 22,
    default_grid = 10,          /* quantize grid index of a new track (track parameter 4) */
    info_length = 19,           /* info line: two-digit track number, a space, then the name */
    info_prefix = 3,
    info_left = 32,             /* x offsets in the work area title line */
    output_left = 124,
    number_skip = 4             /* leading characters of short_to_text output to skip */
};

static char *selected_name(void)
{
    return (char *)st_pointer((uint32_t)object_field_address(name_offset, st_word(st_selected_track_word),
                                                           st_word(st_selected_pattern_word)));
}

/* 0x11FC44 edit_track_name */
long edit_track_name(void)
{
    long empty = song_header_get(directory_offset);
    if (!object_has_data(current_object_number()))
        return empty;

    char name[name_width + 1] = {0};
    char *source = selected_name();
    source[name_width] = '\0';
    pc_strcpy(name, source);
    hide_mouse();
    if (name[0] == '*')
        pc_strcpy(name, (const char *)atari_mem + st_track_terminator_byte);
    input_name(name, parameter_left(0), track_top(st_word(st_selected_track_word)));

    /* A blank edit leaves the previous name intact. Look the header up
       again because a dialog may have moved the song's objects. */
    char *destination = selected_name();
    if (name[0])
        pc_strcpy(destination, name);
    short length = pad_and_terminate_text(name_width, ' ', destination);
    return (uint16_t)restore_mouse_shape(length);
}

/* 0x120C88 init_object */
void init_object(short track, short pattern, short output)
{
    short object = track == direct_object ? pattern : object_number(track, pattern);
    /* The original countdown clears bytes 0 through 42 only. */
    memset(st_pointer((uint32_t)svc_15(0, object)), 0, object_header - 1);
    track_parameter_set(2, object, object_header);
    track_parameter_set(output_field, object, output);
    track_parameter_set(4, object, default_grid);
    pc_strcpy((char *)st_pointer((uint32_t)svc_15(name_offset, object)), (char *)atari_mem + st_empty_track_text);
    init_object_header_bytes(object);
}

/* 0x123C3A draw_track_info_line
   Write the track number, name and output above the work area; with a negative
   object only the given name is shown. */
void draw_track_info_line(short object, void *name)
{
    char line[info_length + 1];
    memset(line, ' ', info_length);
    line[info_length] = '\0';
    redraw_full_screen();
    if (object >= 0) {
        char number[name_width] = {0};
        short_to_text((short)((object & channel_mask) + 1), number_skip, number);
        memcpy(line, number + number_skip, info_prefix - 1);
        name = st_pointer((uint32_t)svc_15(name_offset, object));
    }
    const char *label = name;
    for (int index = info_prefix; index < info_length && *label; ++index)
        line[index] = *label++;
    short inset = st_word(st_resolution_word) == high_resolution ? 4 : 3;
    short top = (short)(st_word(st_work_y_word) - inset);
    draw_text_fast((short)(st_word(st_work_x_word) + info_left), top, line);
    if (object >= 0) {
        short output = track_parameter_get(output_field, object);
        set_font_small();
        draw_field_text_at(name_width, (short)(st_word(st_work_x_word) + output_left), top,
                           output_name_address(output));
        set_font_normal();
    }
    redraw_work_area();
}
