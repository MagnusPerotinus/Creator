/* Creator loads a list of two-character keys and their display strings.
   A source file beginning with '~' contains quoted strings and comments. */
#include "creator_c.h"
#include "editor_services.h"
#include "st_memory.h"
#include <stdbool.h>

/* 0x1001AE find_text */
void *find_text(void *text_data)
{
    const unsigned char *key = text_data;
    unsigned char *entry = st_cell_pointer(st_language_start_ptr);
    const unsigned char *end = st_cell_pointer(st_language_end_ptr);
    while (entry < end) {
        if (entry[0] == key[0] && entry[1] == key[1])
            return entry + 2;
        while (entry < end && *entry)
            ++entry;
        while (entry < end && !*entry)
            ++entry;
    }
    return atari_mem + st_missing_marker_text;
}

static unsigned char *unquote(unsigned char *start, const unsigned char *end)
{
    unsigned char *write = start;
    bool quoted = false;
    for (const unsigned char *read = start + 1; read <= end; ++read) {
        if (*read == '"') {
            quoted = !quoted;
            ++read;
        }
        if (quoted)
            *write++ = *read;
    }
    /* Leave four bytes of padding and align to a word. */
    return write + 4 + (st_address(write) & 1);
}

/* 0x1001EA parse_language_text */
void parse_language_text(void)
{
    unsigned char *start = st_cell_pointer(st_language_start_ptr);
    unsigned char *end = start;
    for (;;) {
        while (*end != '~')
            ++end;
        end += 2;
        if (end[-1] == '~' && *end++ == '~')
            break;
    }
    if (*start == '~')
        end = unquote(start, end);
    st_write_pointer(atari_mem + st_language_end_ptr, end);
    for (unsigned char *text = start + 1; text <= end; ++text) {
        if (*text == '~' || *text == '\r' || *text == '\n')
            *text = 0;
    }

    /* The original SY and ES keys fill the sync and status tables in this order. */
    static const struct { enum st_cell key, slot; } names[] = {
        {st_key_ky_byte, st_key_names_ptr}, {st_key_no_byte, st_note_names_ptr},
        {st_key_tr_byte, st_transform_names_ptr}, {st_key_b2_byte, st_binary_names_ptr},
        {st_key_b4_byte, st_four_names_ptr}, {st_key_sy_byte, st_sync_names_ptr},
        {st_key_es_byte, st_status_names_ptr}, {st_key_ct_byte, st_control_names_ptr},
        {st_key_us_byte, st_value_names_ptr}
    };
    for (unsigned index = 0; index < sizeof names / sizeof names[0]; ++index)
        st_write_pointer(atari_mem + names[index].slot, find_text(atari_mem + names[index].key));
}

/* 0x10030E alert_from_text */
short alert_from_text(short button, void *key)
{
    return form_alert(button, find_text(key));
}

/* 0x100322 test_all_messages */
void test_all_messages(void)
{
    const unsigned char *entry = st_cell_pointer(st_language_start_ptr);
    if (form_alert(2, (const char *)atari_mem + st_test_messages_text) == 1)
        return;
    const unsigned char *end = st_cell_pointer(st_language_end_ptr);
    while (entry < end) {
        while (entry < end && !*entry)
            ++entry;
        if (end - entry < 3)
            break;
        entry += 2;
        if (end - entry > 2 && entry[0] == '[' && entry[2] == ']')
            form_alert(1, (const char *)entry);
        while (entry < end && *entry)
            ++entry;
    }
}
