/* Read escaped text spanning multiple six-byte extension records. */
#include "event_display.h"

enum { text_limit = 80, escape_code = 10 };

/* 0x124CB4 decode_text_codes */
short decode_text_codes(short length, void *buffer)
{
    /* The final byte belongs to the conversion but not to the result count.
       An escape and its following byte become one high-bit character. */
    unsigned char *text = buffer;
    int out = 0;
    int index = 0;
    do {
        unsigned char code = text[index];
        if (code == escape_code)
            code = text[++index] | continuation;
        if (code < ' ') /* control codes map to Atari characters (umlauts ...) via st_decode_table_long */
            code = atari_mem[st_decode_table_long + code];
        text[out++] = code;
    } while (++index <= length);
    return (short)(out - 1);
}

/* 0x124D48 read_event_text */
short read_event_text(void)
{
    unsigned char *text = atari_mem + st_transform_work_long;
    uint32_t saved = st_cursor_value();
    st_put_word(st_event_text_word, 0);
    int length = 0;
    while (!read_event_chars(text + length) && length < text_limit) {
        length += decoded(st_flags_ptr);
        st_set_cursor(st_cursor_value() + record_size);
    }
    st_set_cursor(saved);
    st_put_word(st_event_text_word, 1);
    return decode_text_codes((short)length, text);
}
