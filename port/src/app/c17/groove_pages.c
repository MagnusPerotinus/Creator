/* The settings object holds eight 60-byte groove pages. The last byte
   of page zero tells the editor whether the song has its own pages. */
#include "creator_c.h"
#include "services.h"
#include "editor_services.h"
#include "st_memory.h"
#include <string.h>

enum {
    settings_object = 7,
    header_size = 44,
    first_page = 0x283c,     /* offset of the groove pages behind the settings object's header */
    page_size = 60,
    page_count = 8,
    page_name = 50,          /* page bytes: name text at 50, page digit at 53 */
    page_number = 53,
    dialog_fields = 0x47 * 2,
    grid_marker = 32,        /* byte 32 past a grid entry: '#' when its division is not finer than the grid */
    full_page = 10,
    first_type = -5,         /* fields whose record item word is -5..-3 get the grid marker check */
    last_type = -3,
    division_field = 8,      /* the division byte follows its grid byte by 8 */
    first_grid = 5,
    last_grid = 9,
    last_division = 10,
    song_grooves = 0x330,    /* song header: the user groove tables (slot 1 of the bytes at 0x32F + slot) */
    dialog_count = 6
};

/* 0x129A10 groove_table_address */
void *groove_table_address(short slot)
{
    return st_pointer((uint32_t)svc_15(header_size, settings_object)) + first_page + (short)(slot * page_size);
}

/* 0x129A36 init_quantize_tables */
void init_quantize_tables(void)
{
    unsigned char *pages = groove_table_address(0);
    if (pages[page_size - 1])
        return;

    static const char *const names[] = {"1624", "16C+24", "1632", "All ", "Johannes", "1216", "1224"};
    for (unsigned index = 0; index < page_count; ++index) {
        unsigned char *page = pages + index * page_size;
        memcpy(page, atari_mem + st_initial_grid_byte, page_size);
        page[page_number] = (unsigned char)('1' + index);
        if (index < sizeof names / sizeof names[0])
            memcpy(page + page_name, names[index], strlen(names[index]));
    }

    /* Overrides relative to each page. The eighth uses the template. */
    static const struct {
        unsigned char page, offset, value;
    } settings[] = {
        {0, 4, 10}, {0, 1, 10},
        {1, 4, 10}, {1, 1, 10}, {1, 42, 0xfd},
        {2, 3, 10}, {2, 1, 10},
        {4, 42, 0xee}, {4, 14, 4}, {4, 13, 4}, {4, 12, 4}, {4, 5, 7}, {4, 6, 4},
        {4, 29, 3}, {4, 22, 0}, {4, 21, 0}, {4, 49, 0},
        {5, 4, 10}, {5, 3, 10},
        {6, 0, 2}, {6, 4, 10}, {6, 2, 10}, {6, 40, 3}, {6, 35, 0}, {6, 5, 3}, {6, 21, 0}
    };
    for (unsigned index = 0; index < sizeof settings / sizeof settings[0]; ++index)
        pages[settings[index].page * page_size + settings[index].offset] = settings[index].value;
}

/* 0x129B9A redraw_groove_grid_page */
void redraw_groove_grid_page(long slot, short step, void *descriptor, void *field, long value)
{
    (void)step;
    (void)value;
    if (be_read16(descriptor) == 3)
        redraw_field_page_with_data(groove_table_address((short)slot));
    short type = (short)be_read16(descriptor);
    if (st_word(st_page_count_word) >= full_page || type < first_type || type > last_type)
        return;

    uint32_t base = (uint32_t)st_long(st_page_data_long);
    short offset = (short)(st_address(field) - base - be_read16((unsigned char *)descriptor + 2));
    unsigned char *entry = st_pointer(base) + offset;
    int grid = (int8_t)entry[0];
    int division = (int8_t)entry[division_field];
    const unsigned char *ticks = atari_mem + st_grid_ticks_word;
    entry[grid_marker] = grid >= first_grid && grid <= last_grid &&
                         division >= 0 && division <= last_division &&
                         be_read16(ticks + division * 2) >= be_read16(ticks + grid * 2) ? '#' : 0;
}

/* 0x10C136 edit_groove_parameters */
void edit_groove_parameters(void)
{
    run_dialog_default(-4, 0, 1, atari_mem + st_groove_data_words + dialog_fields,
                       st_pointer((uint32_t)svc_14(song_grooves)), dialog_count);
}
