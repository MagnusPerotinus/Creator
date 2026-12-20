/* The editor keeps the menu visible. Other pages can save the entire
   display, with nested dialogs borrowing space above the event data. */
#include "editor_session.h"
#include "page_storage.h"

enum {
    saved_screen = 1, reserve_margin = 4000, minimum_space = 1000, fallback_size = 511,
    address_size = 4, padding = 16, exact_request = 2, last_buffer = 3
};

/* 0x10DF6E restore_page_below_menu */
short restore_page_below_menu(void)
{
    short count = (short)(st_word(st_page_words_word) - menu_longs);
    return copy_screen_longwords(count, st_cell_pointer(st_saved_screen_ptr) + menu_bytes,
                                 st_cell_pointer(st_page_screen_ptr) + menu_bytes);
}

/* 0x1004BA save_page_screen */
short save_page_screen(void)
{
    if (st_word(st_editor_open_word) == 1) {
        hide_mouse();
        return restore_mouse_shape(restore_page_below_menu());
    }
    if (st_word(st_screen_flags_word) & saved_screen)
        return saved_screen;
    if (st_word(st_arrange_view_word))
        scroll_arrange_view(0, 0);
    st_write_pointer(atari_mem + st_page_screen_ptr, Logbase());
    st_put_word(st_screen_flags_word, st_word(st_screen_flags_word) | saved_screen);
    st_put_word(st_saved_page_word, 0);
    hide_mouse();
    short result = copy_screen_memory(st_cell_pointer(st_page_screen_ptr), st_cell_pointer(st_saved_screen_ptr));
    return restore_mouse_shape(result);
}

static unsigned char *limit_slot(short index)
{
    return atari_mem + st_memory_limits_byte + (short)(index * address_size);
}

static short release_buffer(short depth)
{
    /* The size word precedes the saved limits. For a nonempty stack the
       tested long is the same one that will become the new limit. */
    if (depth > 0) {
        uint32_t previous = be_read32(limit_slot((short)(depth - 1)));
        if (previous) {
            --depth;
            st_put_word(st_buffer_depth_word, depth);
            be_write32(st_cell_pointer(st_limit_ptr), previous);
        }
    }
    return (short)(depth * address_size);
}

/* 0x12E0BA reserve_screen_buffer: mode 0 releases the last buffer. Otherwise take `bytes` (fewer if
   short; mode 2 refuses with an alert) from the top of free song memory and lower the limit; returns
   0, 1 when under 1000 bytes are free (a small fixed scratch area is used) or 2 when refused. */
short reserve_screen_buffer(short unused, short mode, long bytes)
{
    (void)unused;
    short depth = st_word(st_buffer_depth_word);
    if (!mode)
        return release_buffer(depth);

    uint32_t limit = be_read32(st_cell_pointer(st_limit_ptr));
    be_write32(limit_slot(depth), limit);
    long available = (long)(limit - be_read32(st_cell_pointer(st_events_end_ptr)) - reserve_margin);
    if (available < minimum_space) {
        st_write_pointer(atari_mem + st_scratch_ptr, atari_mem + st_transform_work_long);
        st_put_long(st_scratch_size_long, fallback_size);
        return 1;
    }
    if (available < bytes) {
        if (mode == exact_request) {
            form_alert(1, (const char *)atari_mem + st_buffer_memory_text);
            return 2;
        }
        bytes = available;
    }

    st_put_word(st_buffer_depth_word, depth + 1);
    /* The original warns after the fourth slot but still reserves it. */
    if (depth > last_buffer)
        form_alert(1, (const char *)atari_mem + st_buffer_overflow_text);
    uint32_t start = be_read32(st_cell_pointer(st_limit_ptr)) - (uint32_t)bytes;
    be_write32(st_cell_pointer(st_limit_ptr), start - padding);
    be_write32(atari_mem + st_scratch_ptr, start);
    st_put_long(st_scratch_size_long, bytes);
    return 0;
}
