/* During a vertical drag the ST uses four fractional bits per pixel.
   Changing buttons rebases the drag at its last displayed value. */
#include "field_edit.h"

enum {
    poll_limit = 170,        /* mouse reads within which a short click of the second button counts */
    left_button_mask = 1,
    two_buttons = 3,         /* left and right button */
    scale_unit = 16,         /* drag scale is in 1/16 value per pixel */
    format_byte = 0xff,
    min_scale = 4,
    drag_range = 12,         /* without a slider, the full range takes about 12 * 16 pixels */
    coarse_multiplier = 10,  /* both buttons: ten times faster */
    tempo_reset = 1200000,   /* 120 BPM in 1/10000 BPM: what a tempo field resets to */
    drag_cursor = 5,         /* GEM THIN_CROSS */
    arrow_cursor = 0,
    mouse_visible = 2,       /* st_mouse_hide_word states */
    mouse_hidden = 3,
    refresh_period = 16      /* call the page's wait hook every 16th loop */
};

/* 0x1040BA wait_for_drag_button_change */
short wait_for_drag_button_change(void)
{
    short buttons = st_word(st_mouse_buttons_word);
    for (int count = 1; count < poll_limit; ++count) {
        read_mouse();
        if (st_word(st_mouse_buttons_word) != buttons)
            return 1;
    }
    return 0;
}

static long drag_scale(const void *descriptor, bool slider, long step)
{
    short maximum = descriptor_word(descriptor, field_maximum);
    long scale = min_scale;
    if (slider && !(st_word(st_event_keys_word) & control_key)) {
        short range = (short)(maximum - descriptor_word(descriptor, field_minimum));
        scale = pc_ldiv(range * scale_unit, st_word(st_field_height_word));
    } else {
        scale = maximum / drag_range + 1;
        if (scale > scale_unit)
            scale = scale_unit;
    }
    if (scale < min_scale)
        scale = min_scale;
    if (step < 0)
        step = (long)(0u - (uint32_t)step);
    if (!step || (descriptor_word(descriptor, field_format) & format_byte) == channel_format)
        step = 1;
    return pc_lmul(scale, step);
}

static void refresh_drag(int *countdown)
{
    if (!st_word(st_page_wait_hook_word))
        return;
    if (*countdown) {
        --*countdown;
        return;
    }
    *countdown = refresh_period - 1;
    typedef short refresh_fn(void);
    refresh_fn *refresh = (refresh_fn *)(uintptr_t)st_cell_pointer(st_page_wait_hook);
    refresh();
    if (st_word(st_mouse_hide_word) == mouse_hidden) {
        v_show_c(st_word(st_vdi_word), 1);
        st_put_word(st_mouse_hide_word, mouse_visible);
    }
}

/* 0x1040E8 drag_field_value */
long drag_field_value(long value, long step, short left, void *descriptor, void *page, short baseline,
                      short other_x, short other_y, long context, short index)
{
    short format = descriptor_word(descriptor, field_format);
    bool slider = (format & drag_top_flag) || format == slider_format;
    bool held = slider || (format & drag_value_flag) || st_word(st_page_wait_word);
    short origin = st_word(st_mouse_y_word);
    long normal = drag_scale(descriptor, slider, step);
    long scale = normal;
    short previous = left_button_mask;
    long shown = value;
    int countdown = refresh_period - 1;

    graf_mouse(drag_cursor, NULL);
    v_show_c(st_word(st_vdi_word), 1);
    short saved = st_word(st_mouse_hide_word);
    st_put_word(st_mouse_hide_word, mouse_visible);
    st_put_word(st_dragging_value_word, 1);
    do {
        read_mouse();
        short buttons = st_word(st_mouse_buttons_word);
        bool changed = previous != buttons;
        /* A short click of the second button while dragging resets the value (or Control held);
           holding both buttons drags ten times faster. */
        bool reset = changed && held && buttons == two_buttons && wait_for_drag_button_change();
        if (changed && !reset) {
            previous = buttons;
            origin = st_word(st_mouse_y_word);
            scale = buttons == two_buttons ? pc_lmul(normal, coarse_multiplier) : normal;
            value = shown;
        }
        if (reset || (buttons && (st_word(st_event_keys_word) & control_key))) {
            value = descriptor_word(descriptor, field_maximum) == tempo_limit ? tempo_reset : 0;
            origin = st_word(st_mouse_y_word);
        }
        short movement = (short)(origin - st_word(st_mouse_y_word));
        long delta = pc_lmul(movement, scale) >> 4;
        long next = limit_field_value((long)((uint32_t)value + (uint32_t)delta), descriptor);
        if (next == shown) {
            countdown = 0;
        } else {
            v_hide_c(st_word(st_vdi_word));
            if (st_word(st_modal_input_word))
                store_modal_value((long)st_address(descriptor), (long)st_address(page), next, context, index);
            draw_parameter_field(next, descriptor_word(descriptor, field_format), left, baseline, 0, 0);
            if (descriptor_word(descriptor, field_maximum) == tempo_limit && !(st_word(st_event_keys_word) & shift_keys))
                set_tempo_value(next);
            draw_other_field(next, descriptor_word(descriptor, field_format), other_x, other_y, 0);
            v_show_c(st_word(st_vdi_word), 1);
            shown = next;
        }
        refresh_drag(&countdown);
        read_shift_state();
    } while ((st_word(st_event_keys_word) & control_key) || (held && st_word(st_mouse_buttons_word)));

    st_put_word(st_dragging_value_word, 0);
    v_hide_c(st_word(st_vdi_word));
    st_put_word(st_mouse_hide_word, saved);
    graf_mouse(arrow_cursor, NULL);
    return shown;
}
