/* Eight-character names in the song header and extended output table. */
#include "pattern_panel.h"
#include <string.h>

enum {
    output_number_mask = 31,
    port_bits = 0x60,
    song_names = 100,         /* song header offset (svc_14) of the 9-byte output names */
    extended_outputs = 129,   /* outputs from here on have names in the settings object */
    second_bank = 161,
    extended_names = 0x4e8    /* settings object offset of the 8-byte extended output names */
};

/* 0x11F852 output_name_address
   Output number 0 uses the first song name slot; outputs below 129 index the song header by
   port bits and number; higher outputs use the settings object, 161 and up its second bank. */
void *output_name_address(short output)
{
    int number = output & output_number_mask;
    if (!number)
        return st_pointer((uint32_t)svc_14(song_names));
    if (output < extended_outputs) {
        int index = ((output & port_bits) >> 1) + number;
        return st_pointer((uint32_t)svc_14((short)(song_names + index * (name_width + 1))));
    }
    int index = number - 1;
    if (output >= second_bank)
        index += tracks_per_pattern;
    unsigned char *settings = st_pointer((uint32_t)svc_15(object_header, settings_object));
    return settings + extended_names + index * name_width;
}

static void edit_name(char *name, short left, short top)
{
    input_name(name, left, top);
    pad_and_terminate_text(name_width, ' ', name);
}

/* 0x11F8DE edit_output_name */
void edit_output_name(void)
{
    short output = selected_header(output_field);
    if (!(output & output_number_mask))
        return;

    hide_mouse();
    char name[name_width + 2] = {0};
    memcpy(name, output_name_address(output), name_width);
    /* A default or '*' name starts the edit with an empty field. */
    if (compare_text(name_width, (char *)atari_mem + st_empty_track_text, name) || name[0] == '*')
        name[0] = '\0';
    edit_name(name, parameter_left(output_indent), track_top(st_word(st_selected_track_word)));
    memcpy(output_name_address(output), name, name_width);
    restore_mouse_shape(0);
}

static short pattern_top(void)
{
    return (short)(st_word(st_main_text_y_word) - st_word(st_font_height_word));
}

/* 0x11F9D8 edit_pattern_name */
void edit_pattern_name(void)
{
    char name[name_width + 2] = {0};
    memcpy(name, pattern_name_address(st_word(st_selected_pattern_word)), name_width);
    edit_name(name, parameter_left(pattern_indent), pattern_top());
    memcpy(pattern_name_address(st_word(st_selected_pattern_word)), name, name_width);
    st_put_word(st_record_finish_word, 1);
}

/* 0x123A5A draw_pattern_name_by_number */
short draw_pattern_name_by_number(short pattern_index)
{
    return draw_field_text_at(name_width, parameter_left(pattern_indent), (short)(pattern_top() - 1),
                              pattern_name_address(pattern_index));
}
