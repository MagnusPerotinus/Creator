/* The settings object has two note tables followed by four interleaved
   bytes per note. The page editor needs each byte in a separate row. */
#include "page_focus.h"
#include <string.h>

/* drums_offset: the drum map in the settings object (object 7); route_offset: the output byte, the
   last byte of the second note table; drum_dialog -10: entry 10 of the program's own tree table;
   drum_selector: the field whose change shows another page; accept_drums: the OK button. */
enum {
    drums_offset = 0xb58, note_count = 128, row_count = 4,
    route_offset = 2 * note_count - 1, drum_dialog = -10,
    drum_selector = 25, accept_drums = 27, drum_fields = 13
};

static unsigned char *drum_page(void)
{
    return atari_mem + st_transform_work_long + st_word(st_drum_map_index_word);
}

/* 0x1278F4 redraw_drum_map_page */
void redraw_drum_map_page(long value, short index, void *field, void *page, long context)
{
    (void)value;
    (void)index;
    (void)page;
    (void)context;
    if (be_read16(field) == drum_selector)
        redraw_field_page_with_data(drum_page());
}

/* 0x127910 edit_drum_map */
void edit_drum_map(void)
{
    unsigned char *drums = st_pointer((uint32_t)svc_15(object_header, settings_object)) + drums_offset;
    unsigned char *entries = drums + 2 * note_count;
    unsigned char *rows = atari_mem + st_drum_entries_byte;
    st_put_word(st_drum_output_word, (int8_t)drums[route_offset]);
    memcpy(atari_mem + st_transform_work_long, drums, note_count);
    memcpy(atari_mem + st_drum_map_copy_byte, drums + note_count, note_count);
    for (int note = 0; note < note_count; ++note) {
        for (int row = 0; row < row_count; ++row)
            rows[row * note_count + note] = entries[note * row_count + row];
    }

    st_write_pointer(atari_mem + st_selection_long, atari_mem + st_drum_map_index_word);
    st_put_word(st_page_change_word, 1);
    st_write_pointer(atari_mem + st_field_change_hook, (const void *)(uintptr_t)redraw_drum_map_page);
    short result = run_dialog_default(drum_dialog, 0, 0, atari_mem + st_map_fields_words, drum_page(), drum_fields);
    if (result != accept_drums && result != key_accept)
        return;

    memcpy(drums, atari_mem + st_transform_work_long, note_count);
    memcpy(drums + note_count, atari_mem + st_drum_map_copy_byte, note_count);
    for (int note = 0; note < note_count; ++note) {
        for (int row = 0; row < row_count; ++row)
            entries[note * row_count + row] = rows[row * note_count + note];
    }
    drums[route_offset] = (unsigned char)st_word(st_drum_output_word);
}
