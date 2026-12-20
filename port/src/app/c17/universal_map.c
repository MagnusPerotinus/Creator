/* Four 128-byte curves live in the settings object. The dialog edits
   them in place and keeps a copy of all four for Cancel. */
#include "page_focus.h"
#include <string.h>

/* curves_offset: byte offset of the curves in object 7. curve_fields: byte offset
   of the field table in st_map_fields_words. curve_dialog: negative, so the tree
   comes from Creator's own dialog table. curve_selector, curve_graph: field ids.
   accept_curve .. smooth_curve: dialog buttons; right_click is added to the
   button number for a right click. redraw_curve: page click result that redraws
   the page. */
enum {
    curve_size = 128, curve_count = 4, curves_offset = 0x958, curve_fields = 0xd2,
    curve_dialog = -11, curve_selector = 4, curve_graph = 2, accept_curve = 2,
    invert_curve = 10, reverse_curve = 11, reset_curve = 12, smooth_curve = 13,
    right_click = 200, redraw_curve = -101, last_point = curve_size - 1
};

static unsigned char *curves(void)
{
    return st_pointer((uint32_t)svc_15(object_header, settings_object)) + curves_offset;
}

/* 1-2-1 smoothing of the inner points; a right click keeps local peaks and dips. */
static void smooth(unsigned char *values, const unsigned char *source, bool preserve_peaks)
{
    for (int point = 1; point < last_point; ++point) {
        int left = (int8_t)source[point - 1];
        int center = (int8_t)source[point];
        int right = (int8_t)source[point + 1];
        if (preserve_peaks && ((center > left && center > right) || (center < left && center < right)))
            continue;
        values[point] = (unsigned char)((left + 2 * center + right + 2) >> 2);
    }
}

/* 0x127A58 modify_universal_map_values */
short modify_universal_map_values(short item)
{
    unsigned char *values = st_cell_pointer(st_page_data_long);
    unsigned char *source = atari_mem + st_map_scratch_byte;
    memcpy(source, values, curve_size);
    if (st_word(st_mouse_buttons_word) == 2)
        item = (short)(item + right_click);
    switch (item) {
    case reset_curve:
    case invert_curve:
        /* Gaps keep the identity value. The last duplicate wins. */
        for (int point = 0; point < curve_size; ++point)
            values[point] = (unsigned char)point;
        if (item == invert_curve) {
            for (int point = 0; point < curve_size; ++point) {
                if (source[point] < curve_size)
                    values[source[point]] = (unsigned char)point;
            }
        }
        break;
    case reverse_curve:
        for (int point = 0; point < curve_size; ++point)
            values[point] = source[last_point - point];
        break;
    case smooth_curve:
    case smooth_curve + right_click:
        smooth(values, source, item != smooth_curve);
        break;
    default:
        break;
    }
    return redraw_curve;
}

/* 0x127B36 draw_universal_map_fields */
void draw_universal_map_fields(long value)
{
    if (st_word(st_selected_page_word) != curve_graph)
        return;
    enum { number_format = 3, pitch_format = 6, output_number = 7, output_note = 9,
           input_number = 6, input_note = 8 };
    void *tree = st_cell_pointer(st_page_tree_ptr);
    draw_object_parameter_field(value, number_format, output_number, tree);
    draw_object_parameter_field(value, pitch_format, output_note, tree);
    draw_object_parameter_field(st_word(st_page_index_word), number_format, input_number, tree);
    draw_object_parameter_field(st_word(st_page_index_word), pitch_format, input_note, tree);
}

/* 0x127B96 refresh_universal_map_page */
void refresh_universal_map_page(long value, short index, void *field, void *page, long context)
{
    (void)index;
    (void)page;
    (void)context;
    if (be_read16(field) == curve_selector) {
        short offset = (short)(st_word(st_map_index_word) * curve_size);
        redraw_field_page_with_data(curves() + offset);
    }
    draw_universal_map_fields(value);
}

/* 0x127BD8 edit_universal_map */
void edit_universal_map(void)
{
    unsigned char *maps = curves();
    unsigned char *backup = atari_mem + st_transform_work_long;
    memcpy(backup, maps, curve_count * curve_size);
    st_put_word(st_page_value_word, 1);
    st_put_word(st_page_change_word, 1);
    st_put_word(st_page_click_word, 1);
    st_write_pointer(atari_mem + st_field_value_hook, (const void *)(uintptr_t)draw_universal_map_fields);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)refresh_universal_map_page);
    st_write_pointer(atari_mem + st_page_click_hook, (const void *)(uintptr_t)modify_universal_map_values);
    st_put_word(st_dialog_layout_word, 0);
    st_write_pointer(atari_mem + st_selection_long, atari_mem + st_map_index_word);
    short offset = (short)(st_word(st_map_index_word) * curve_size);
    short result = run_dialog_at(curve_dialog, 0, 0, atari_mem + st_map_fields_words + curve_fields,
                                 maps + offset, 0, 0, 2);
    if (result != accept_curve && result != key_accept)
        memcpy(maps, backup, curve_count * curve_size);
}
