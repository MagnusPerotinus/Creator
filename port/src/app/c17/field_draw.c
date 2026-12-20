/* GEM maps the object to screen coordinates. The baseline and boxed
   selection belong to Creator, not to the underlying GEM object. */
#include "field_edit.h"
#include <string.h>

enum { max_padded_text = 200 };

/* 0x104574 draw_main_field_value */
short draw_main_field_value(long value, short format, short item, long context)
{
    unsigned char left[2], top[2];
    objc_offset((struct OBJECT *)main_tree(), item, left, top);
    if (item == active_item())
        enable_boxed_text();
    short baseline = (short)(st_word(st_baseline_word) + be_read16(top));
    draw_parameter_field(value, format, (short)be_read16(left), baseline, context, 0);
    disable_boxed_text();
    return 0;
}

/* 0x1046BC draw_object_parameter_field */
short draw_object_parameter_field(long value, short format, short item, void *tree)
{
    unsigned char left[2], top[2];
    objc_offset(tree, item, left, top);
    short baseline = (short)(st_word(st_baseline_word) + be_read16(top));
    return draw_parameter_field(value, format, (short)be_read16(left), baseline, 0, 0);
}

/* 0x1045EE draw_field_text */
short draw_field_text(short left, short baseline, void *text)
{
    if (st_word(st_boxed_text_word))
        return draw_text_in_box(left, baseline, text);
    return draw_text_fast(left, baseline, text);
}

/* 0x10461A draw_field_text_at */
short draw_field_text_at(short length, short left, short baseline, void *text)
{
    unsigned char *end = (unsigned char *)text + length;
    unsigned char saved = *end;
    *end = 0;
    short result = draw_field_text(left, baseline, text);
    *end = saved;
    return result;
}

/* 0x104638 draw_text_padded */
void draw_text_padded(short length, short left, short baseline, void *text)
{
    char padded[max_padded_text + 1];
    if (length < 0 || length > max_padded_text)
        return;
    const char *source = text;
    int count = 0;
    while (count < length && source[count])
        ++count;
    memcpy(padded, source, (size_t)count);
    memset(padded + count, ' ', (size_t)(length - count));
    padded[length] = 0;
    draw_field_text(left, baseline, padded);
}
