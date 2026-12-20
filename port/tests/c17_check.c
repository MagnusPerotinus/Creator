/* This test and the objects it exercises compile without any C++ headers. */
#include "creator_c.h"
#include "editor_fixture.h"
#include "editor_services.h"
#include "services.h"
#include "st_memory.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void check_result(int passed, int line)
{
    if (!passed) {
        fprintf(stderr, "C17 check failed at line %d\n", line);
        exit(EXIT_FAILURE);
    }
}

#define CHECK(expression) check_result((expression), __LINE__)

static void check_text(void)
{
    char buffer[16] = "abcdef";
    short_to_text(-23, 2, buffer);
    CHECK(strcmp(buffer, "ab- 23") == 0);
    short_to_text(0, 0, buffer);
    CHECK(strcmp(buffer, "      ") == 0);
    number_to_text(123, 0, 10, buffer);
    CHECK(strcmp(buffer, "000000123") == 0);
    number_to_text(-9, 0, 2, buffer);
    CHECK(strcmp(buffer, "-00001001") == 0);

    char name[16] = "ST";
    char suffix[] = "udio";
    append_text(name, suffix);
    CHECK(text_length_word(name) == 6);
    char prefix[] = "ST";
    CHECK(compare_text(8, prefix, name));
    CHECK(!compare_text_loop(8, name, prefix));
    CHECK(compare_text(1, name, prefix));
    CHECK(pad_text_to_width(7, '.', 'd', name) == 7);
    CHECK(memcmp(name, "STu....", 7) == 0);

    char glyphs[] = "0x99";
    remap_digit_glyphs(3, glyphs);
    CHECK(memcmp(glyphs, "\x10" "x\x19" "9", 4) == 0);
    unsigned char sysex[] = {0xf0, 0, 3, 0xf7};
    CHECK(message_length_to_f7(sysex) == 3);
    CHECK(message_length_to_f7(&sysex[3]) == 0);
    char overlap[] = "abcd";
    copy_bytes(3, &overlap[1], overlap);
    CHECK(strcmp(overlap, "aaaa") == 0);
}

static void check_arithmetic(void)
{
    CHECK(pc_abs(SHRT_MIN) == SHRT_MIN);
    CHECK(pc_ldiv(LONG_MIN, -1) == LONG_MIN);
    CHECK(pc_lmod(LONG_MIN, -1) == 0);
    CHECK(pc_lmul(LONG_MAX, 2) == -2);
    CHECK(pc_ulmul(ULONG_MAX, 2) == ULONG_MAX - 1);
    CHECK(pc_uldiv(42, 0) == 0);
    CHECK(pc_atoi("-65537") == -1);
    CHECK(scale_fraction(101, 3, 2) == 151);
    CHECK(scale_fraction(-101, 3, 2) == -151);
    CHECK(divide_four_decimals(1, 3, 0) == 3333);
    CHECK(divide_four_decimals(-10, 7, 42) == -14285);
    CHECK(min_short(SHRT_MIN, 0) == SHRT_MIN);
    CHECK(max_short(0, SHRT_MAX) == SHRT_MAX);

    CHECK(clear_bit_range(0xff, 2, 5) == 0xc3);
    CHECK(invert_bit_range(0xf0, 2, 5) == 0xcc);
    CHECK(invert_bit_range(7, 9, 2) == 7);
    /* Starting at bit 31, ASR changes 0x80000000 into 0xc0000000.
       The second iteration clears the whole mask. */
    CHECK(invert_bit_range(0, 30, 31) == 0);
    CHECK(clear_bit_range(-1, 32, 32) == -1);
    CHECK(invert_bit_range(1, 32, 32) == 1);
}

static void check_packed_data(void)
{
    /* Start at an odd address so a native word load would be unsafe. */
    unsigned char storage[8] = {0};
    unsigned char *bits = storage + 3;
    set_word_bit(-1, bits);
    CHECK(storage[1] == 0x80 && test_word_bit(-1, bits) == SHRT_MIN);
    set_word_bit(19, bits);
    CHECK(storage[6] == 8 && test_word_bit(19, bits) == 8);
    set_long_bit(31, bits);
    CHECK(storage[3] == 0x80 && test_long_bit(31, bits) == 1);

    unsigned char screen[] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(copy_screen_longwords(1, screen, screen + 2) == 0 && screen[2] == 3);
    CHECK(copy_screen_longwords(2, screen, screen + 2) == 0);
    CHECK(memcmp(screen, "\1\2\1\2\3\4\7\10", sizeof screen) == 0);
    CHECK(copy_screen_longwords(8193, screen, screen) == 8193);

    unsigned char events[][6] = {
        {0x80}, {0, 0x90, 0, 4, 1}, {0, 0x90, 0, 8, 2}, {0, 15, 255, 255}
    };
    CHECK(next_event_head(events) == events[1]);
    CHECK(next_note_on(8, events) == NULL);
    CHECK(next_note_on(9, events) == events[2]);
    CHECK(find_next_note_in_window(10, 2, events) == 1);
    CHECK(find_next_note_in_window(10, 1, events) == 0);
}

static void check_gem(void)
{
    unsigned char tree[48] = {0};
    object_set_position(1, -2, 6, tree);
    object_move_resize(1, 1, -1, tree, 12, 8);
    CHECK(memcmp(tree + 40, "\xff\xff\0\5\0\14\0\10", 8) == 0);
    CHECK(object_set_flags(1, 0x1234, tree) == 1);
    object_clear_flags(1, 0x1004, tree);
    object_set_state_bits(1, 0x5678, tree);
    object_clear_state_bits(1, 0x5008, tree);
    CHECK(object_flags_test(1, -1, tree) == 0x0230);
    CHECK(object_state_test(1, -1, tree) == 0x0670);
    CHECK(memcmp(tree + 32, "\2\60\6\160", 4) == 0);
    unsigned char clip[] = {0, 1, 0, 2, 0, 10, 0, 4};
    CHECK(intersect_rectangles(clip, tree + 40) == 1);
    CHECK(memcmp(tree + 40, "\0\1\0\5\0\12\0\1", 8) == 0);
    clip[1] = 12;
    CHECK(intersect_rectangles(clip, tree + 40) == 0);
    CHECK(tree[44] == 255 && tree[45] == 255);
}

/* Each cell occupies eight horizontal pixels. The two planes of a
   colour cell live two bytes apart. Check the entire screen so an
   extra store into the other half of a word is visible. */
static void check_matrix_pixels(void)
{
    enum {
        screen_bytes = 32000, mono = 2, colour = 1, start_y = 32, rows = 29,
        cell_pixels = 8, mono_bytes = 80, colour_bytes = 160,
        marker = 0x55, ordinary = 0x11, subdivision = 0x33, accent = 0x77,
        grid_period = 4, beat_period = 12, tile_width = 16, tile_rows = 16
    };
    static unsigned char expected[screen_bytes];
    unsigned char *screen = atari_mem + 0x10000;
    st_write_pointer(atari_mem + st_screen_ptr, screen);
    const struct {
        short mode, left, count;
    } cases[] = {
        {mono, 16, 1}, {mono, 24, 1}, {mono, 24, 2}, {mono, 24, 5},
        {mono, 16, 5}, {mono, 16, 6}, {colour, 16, 1}, {colour, 24, 1}, {colour, 16, 6}
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; ++index) {
        short left = cases[index].left;
        short count = cases[index].count;
        int planes = cases[index].mode == mono ? 1 : 2;
        int stride = planes == 1 ? mono_bytes : colour_bytes;
        st_put_word(st_resolution_word, cases[index].mode);
        for (int skip = 0; skip <= rows; ++skip) {
            memset(screen, marker, screen_bytes);
            memset(expected, marker, sizeof expected);
            for (int line = skip; line < rows; ++line) {
                unsigned char value = ordinary;
                if ((line + 1) % grid_period == 0)
                    value = subdivision;
                if ((line + 1) % beat_period == 0)
                    value = accent;
                for (int cell = left / cell_pixels; cell < left / cell_pixels + count; ++cell) {
                    int offset = (start_y + line) * stride + (cell / 2) * planes * 2 + cell % 2;
                    for (int plane = 0; plane < planes; ++plane)
                        expected[offset + plane * 2] = value;
                }
            }
            draw_matrix_note_bar((short)(start_y + skip), left, start_y, count, rows, 3, 2, 0x3333, 0x7777, 0x1111);
            CHECK(!memcmp(screen, expected, screen_bytes));
        }
    }

    /* Cache two distinct scanlines, overwrite both and repeat the
       captured rows eight times at a different word-aligned address. */
    st_put_word(st_resolution_word, mono);
    memset(screen, marker, screen_bytes);
    for (int line = 0; line < 2; ++line)
        for (int offset = 0; offset < tile_width; ++offset)
            screen[line * mono_bytes + offset] = (unsigned char)(line * tile_width + offset);
    save_matrix_ruler_pixels(0, 0);
    memset(screen, marker, screen_bytes);
    memset(expected, marker, sizeof expected);
    for (int line = 0; line < tile_rows; ++line)
        for (int offset = 0; offset < tile_width; ++offset)
            expected[(line + start_y) * mono_bytes + 2 + offset] = (unsigned char)((line % 2) * tile_width + offset);
    tile_saved_graphic_background(16, start_y);
    CHECK(!memcmp(screen, expected, screen_bytes));
}

static void check_raster(void)
{
    unsigned char *pixels = atari_mem + 256;
    memset(pixels, 0, 160);
    unsigned char pattern[14] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc};
    be_write16(pattern + 6, 1);
    be_write16(pattern + 8, 1);
    be_write16(pattern + 10, (uint16_t)-4);
    be_write16(pattern + 12, 1);
    draw_note_bar_word_scanlines(1, 1, 3, pixels + 16, pattern);
    CHECK(memcmp(pixels, "\x9a\xbc\x9a\xbc\x12\x34\x12\x34\x56\x78\x56\x78\x12\x34\x12\x34", 16) == 0);
    draw_note_bar_byte_scanlines(0, 0, 0, pixels + 16, pattern);
    CHECK(pixels[12] == 0x9a && pixels[13] == 0x34);
    copy_screen_block(1, 0, 2, pixels, pixels + 20, (long)st_address(pixels + 31));
    CHECK(pixels[20] == 0x9a && pixels[24] == 0x12 && pixels[28] == 0x56 && pixels[32] == 0x9a);
    copy_screen_block_back(0, 30, 0, pixels + 62, pixels + 64, (long)st_address(pixels));
    CHECK(pixels[2] == 0x9a && pixels[34] == 0x9a);

    unsigned char events[24] = {0};
    be_write32(events, 0x1230000a);
    be_write32(events + 6, 0x80000007);
    events[17] = 1;
    be_write32(events + 18, 0xfffff);
    shift_column_events(-4, 0, events);
    CHECK(be_read32(events) == 0x12300006 && be_read32(events + 6) == 0x80000007);
    CHECK(be_read32(events + 12) == 0 && be_read32(events + 18) == 0xfffff);
}

static void check_shared_events(void)
{
    /* Work inside the image. Exercise unaligned event and loader data. */
    unsigned char *events = atari_mem + 101;
    memset(events, 0, 40);
    st_write_pointer(atari_mem + st_object_events_ptr, events);
    be_write32(events, 0x01900004);
    events[4] = 100;
    be_write32(events + 6, 0x80900006);     /* continuation */
    be_write32(events + 12, 0x02900007);   /* velocity zero */
    events[17] = 1;
    be_write32(events + 18, 0x03900009);
    events[22] = 2;
    events[23] = 4;
    be_write32(events + 24, 0x80001e08);
    be_write32(events + 30, 0xfffff);
    CHECK(find_previous_note_in_window(5, 1, events + 18));
    CHECK(!find_previous_note_in_window(4, 0, events));
    CHECK(find_note_on_after(4, events) == 9);
    CHECK(st_cell_pointer(st_found_event_ptr) == events + 18);
    CHECK(be_read16(atari_mem + st_found_head_word) == 3);
    CHECK(next_note_on_position(9, events) == 0);
    CHECK(st_cell_pointer(st_found_event_ptr) == events + 18);
    CHECK(next_arrange_event_in_column(events) == 9);
    CHECK(be_read32(atari_mem + st_column_state_long) == 8);
    CHECK(next_arrange_event_in_column(events + 18) == 0xffff0);
    CHECK(be_read32(atari_mem + st_column_state_long) == 0);
    CHECK(next_arrange_event_in_column(events + 30) == 0);
}

static void check_shared_fields(void)
{
    unsigned char *data = atari_mem + 151;
    st_write_pointer(atari_mem + st_status_ptr, data);
    st_write_pointer(atari_mem + st_velocity_ptr, data + 2);
    st_write_pointer(atari_mem + st_tick_ptr, data + 4);
    st_write_pointer(atari_mem + st_events_end_ptr, data + 4);
    st_write_pointer(atari_mem + st_double_rate_ptr, data + 8);
    be_write16(data, 0xff91);
    for (short value = 0; value < 256; ++value) {
        write_extended_event_value(value);
        CHECK(read_extended_event_value() == value);
        CHECK(be_read16(data) == (value < 128 ? 0x91 : 0x99));
    }
    be_write32(data + 4, 0xfffff);
    clamp_event_position();
    remember_events_end();
    CHECK(be_read32(atari_mem + st_step_target_long) == 0xffff0);
    CHECK(be_read16(atari_mem + st_saved_end_word) == 0);
    be_write32(data + 4, UINT32_MAX);
    clamp_event_position();
    CHECK(be_read32(data + 4) == 0);
    reset_note_length_limits();
    CHECK(be_read32(atari_mem + st_note_start_long) == 0);
    CHECK(be_read32(atari_mem + st_note_end_long) == 0xffff0);
    be_write16(data + 8, 0);
    CHECK(ruler_tick_spacing(192) == 24);
    be_write16(data + 8, 1);
    CHECK(ruler_tick_spacing(192) == 12 && ruler_tick_spacing(-1) == 8);
}

#include "image_address.h"
#include "pointer_slots.h"
static void check_image_addresses(void)
{
    uint32_t encoded = 0;
    unsigned char *pointer = NULL;
    CHECK((uintptr_t)atari_mem > UINT32_MAX);
    CHECK(st_map_data(ATARI_BASE, atari_mem, ATARI_MEM_SIZE));
    CHECK(st_address(NULL) == 0 && st_pointer(0) == NULL);
    CHECK(!st_try_pointer(ATARI_BASE - 1, &pointer));
    CHECK(!st_try_pointer(ATARI_BASE + ATARI_MEM_SIZE, &pointer));
    CHECK(!st_try_address(&encoded, &encoded));
    CHECK(!st_try_address(atari_mem + ATARI_MEM_SIZE, &encoded));
    for (unsigned offset = 0; offset < ATARI_MEM_SIZE; ++offset) {
        CHECK(st_address(atari_mem + offset) == ATARI_BASE + offset);
        CHECK(st_pointer(ATARI_BASE + offset) == atari_mem + offset);
    }
    /* Check every linked address before other tests write to the image. */
    for (size_t i = 0; i < sizeof pointer_fixups / sizeof pointer_fixups[0]; ++i) {
        CHECK(pointer_fixups[i].slot <= ATARI_MEM_SIZE - 4);
        CHECK(pointer_fixups[i].target < ATARI_MEM_SIZE);
        CHECK(st_read_pointer(atari_mem + pointer_fixups[i].slot) == atari_mem + pointer_fixups[i].target);
    }
}

/* Test the actual two levels of indirection between program globals,
   loader variables and a separately mapped song buffer. */
enum {
    entry_offset = 1, cursor_offset = 31, tick_offset = 35, flags_offset = 39,
    status_offset = 41, upper_offset = 53
};

struct test_loader {
    unsigned char song[96];
    unsigned reads, writes, appended;
    uint32_t appended_ticks[2];
    unsigned char *last_read, *last_write;
};

/* The original callbacks take no arguments and share loader state. */
static struct test_loader *test_loader(void)
{
    static struct test_loader loader;
    return &loader;
}

static long read_record(void)
{
    struct test_loader *loader = test_loader();
    unsigned char *entry = loader->song + entry_offset;
    unsigned char *cursor = loader->song + cursor_offset;
    unsigned char *tick = loader->song + tick_offset;
    unsigned char *flags = loader->song + flags_offset;
    unsigned char *status = loader->song + status_offset;
    loader->last_read = st_read_pointer(cursor);
    ++loader->reads;
    if (loader->last_read == entry)
        be_write32(tick, be_read32(entry) & 0xfffff);
    if (loader->last_read == entry + 12 || loader->last_read == entry + 18) {
        for (int index = 0; index < 6; ++index)
            be_write16(status + 2 * index, loader->last_read[index] & 0x7f);
        be_write16(flags, loader->last_read == entry + 12 ? 6 : 7);
    }
    return 0;
}

static long write_record(void)
{
    struct test_loader *loader = test_loader();
    unsigned char *entry = loader->song + entry_offset;
    unsigned char *cursor = loader->song + cursor_offset;
    unsigned char *tick = loader->song + tick_offset;
    unsigned char *status = loader->song + status_offset;
    loader->last_write = st_read_pointer(cursor);
    ++loader->writes;
    if (loader->last_write == entry)
        be_write32(entry, be_read32(tick));
    if (loader->last_write == entry + 12 || loader->last_write == entry + 18) {
        for (int index = 0; index < 6; ++index)
            loader->last_write[index] = status[2 * index + 1];
        loader->last_write[0] |= 0x80;
    }
    return 0;
}

static void check_character_codes(void)
{
    struct test_loader *loader = test_loader();
    unsigned char *entry = loader->song + entry_offset;
    unsigned char *cursor = loader->song + cursor_offset;
    unsigned char *flags = loader->song + flags_offset;
    unsigned char *status = loader->song + status_offset;
    static const unsigned char inputs[] = {
        0x81, 0x84, 0x8e, 0x94, 0x99, 0x9a, 0x9e, 0x8f, 0xb2, 0x92, 0x86, 0xb3, 0x91, 0x80
    };
    static const unsigned char codes[] = {5, 6, 7, 26, 28, 29, 30, 14, 15, 31, 9, 12, 13, 27};
    unsigned char block[9];
    st_write_pointer(cursor, entry + 6);
    be_write16(atari_mem + st_event_text_word, 1);
    be_write16(atari_mem + st_arrange_text_word, 1);
    for (unsigned index = 0; index < sizeof inputs; ++index) {
        CHECK((uint16_t)encode_event_character((short)(0xab00 | inputs[index])) == (0xab00 | codes[index]));
        memset(block, inputs[index], sizeof block);
        CHECK(write_event_chars(block) == 6 && be_read16(flags) == 6);
        for (int column = 0; column < 6; ++column)
            CHECK(be_read16(status + 2 * column) == codes[index]);
        memset(block, '!', sizeof block);
        CHECK(read_event_chars(block) == 0 && block[7] == 0 && block[8] == '!');
        for (int column = 0; column < 6; ++column)
            CHECK(block[column] == inputs[index]);
    }
    be_write16(atari_mem + st_event_text_word, 0);
    CHECK(write_event_chars(block) == 6 && be_read16(status) == 0xff80);
    be_write16(flags, 0);
    CHECK(read_event_chars(block) == 1);
    be_write16(flags, 0xffff);
    CHECK(read_event_chars(block) == 1 && block[8] == '!');
    be_write16(atari_mem + st_event_text_word, 1);
}

static void check_arrangement(void)
{
    struct test_loader *loader = test_loader();
    unsigned char *entry = loader->song + entry_offset;
    unsigned char *cursor = loader->song + cursor_offset;
    unsigned char *tick = loader->song + tick_offset;
    unsigned char *flags = loader->song + flags_offset;
    unsigned char *status = loader->song + status_offset;
    unsigned char *upper = loader->song + upper_offset;
    check_address_map(loader->song, sizeof loader->song, read_record, write_record);
    st_write_pointer(atari_mem + st_cursor_ptr, cursor);
    st_write_pointer(atari_mem + st_tick_ptr, tick);
    st_write_pointer(atari_mem + st_flags_ptr, flags);
    st_write_pointer(atari_mem + st_status_ptr, status);
    st_write_pointer(atari_mem + st_upper_ptr, upper);
    be_write32(atari_mem + st_decode_callback, st_cursor_address(read_record));
    be_write32(atari_mem + st_encode_callback, st_cursor_address(write_record));
    st_write_pointer(cursor, entry);
    be_write32(atari_mem + st_entry_offset_long, (uint32_t)-5);
    be_write32(atari_mem + st_entry_time_long, 105);
    be_write16(atari_mem + st_channels_first_word, 0x81a3);
    be_write16(atari_mem + st_channels_second_word, 0xcafe);
    entry[18] = 0x80;
    write_arrange_entry();
    CHECK(loader->writes == 1 && loader->last_write == entry && st_read_pointer(cursor) == entry);
    CHECK(be_read32(entry) == 0x1e64 && be_read32(entry + 6) == 0x83001dfb);
    CHECK(be_read16(entry + 10) == 0x81a3 && be_read16(entry + 22) == 0xcafe);
    be_write16(entry + 10, 0x0123);
    be_write32(atari_mem + st_entry_offset_long, 0);
    be_write32(atari_mem + st_entry_time_long, 0);
    be_write16(atari_mem + st_channels_first_word, 0);
    be_write16(atari_mem + st_channels_second_word, 0);
    read_arrange_entry();
    CHECK(loader->reads == 2 && loader->last_read == entry && st_read_pointer(cursor) == entry);
    CHECK(be_read32(atari_mem + st_entry_offset_long) == (uint32_t)-5);
    CHECK(be_read32(atari_mem + st_entry_time_long) == 105);
    CHECK(be_read16(atari_mem + st_channels_first_word) == 0x81a3);
    CHECK(be_read16(atari_mem + st_channels_second_word) == 0xcafe);

    unsigned char name[10] = "TEST123";
    unsigned char output[13] = {0};
    output[12] = '!';
    write_arrange_entry_text(name);
    CHECK(loader->writes == 3 && loader->last_write == entry + 18 && st_read_pointer(cursor) == entry);
    CHECK(be_read16(entry + 22) == 0xcafe && (entry[19] & 0x80) && be_read16(flags) == 3);
    read_arrange_entry_name(output);
    CHECK(loader->reads == 4 && loader->last_read == entry + 18 && st_read_pointer(cursor) == entry);
    CHECK(!memcmp(output, "TEST123  ", 10) && output[12] == '!');
    CHECK(be_read16(atari_mem + st_arrange_text_word) == 1);
    check_character_codes();
}

/* A two-event loader for the standalone C test. The x64_song test exercises
   the C++ loader services separately. */
/* These service paths require the full song loader in the x64 probe. */
long svc_0B(short object) { (void)object; abort(); }
long svc_0C(short code) { (void)code; abort(); }
long svc_3A(short object) { (void)object; abort(); }
long svc_19(short object) { (void)object; abort(); }
long svc_1E(void *list) { (void)list; abort(); }
long svc_20(void *first, void *last) { (void)first; (void)last; abort(); }
long svc_26(long delta) { (void)delta; abort(); }
long svc_21(void *first, void *last) { (void)first; (void)last; abort(); }
long svc_22(short object) { (void)object; abort(); }
long svc_24(short object) { (void)object; abort(); }
long svc_28(short object) { (void)object; abort(); }
long svc_29(short column, short first, short second) { (void)column; (void)first; (void)second; abort(); }
long svc_2F(short column) { (void)column; abort(); }
short dongle_low_byte(short count, short challenge, short unused) { (void)count; (void)challenge; (void)unused; abort(); }
long svc_2C(void *first, void *second) { (void)first; (void)second; abort(); }
long svc_0D(void) { abort(); }
long svc_14(short offset) { (void)offset; abort(); }
long svc_17(short object) { (void)object; abort(); }
long svc_30(void *events) { (void)events; abort(); }

long svc_1D(void)
{
    unsigned char *attack = test_loader()->song + entry_offset;
    CHECK(st_pointer(st_cursor_value()) == attack);
    if (!be_read32(attack + 6))
        return 0;
    st_set_cursor(st_address(attack + 6));
    be_write32(st_cell_pointer(st_tick_ptr), be_read32(attack + 6));
    return (long)be_read32(attack + 6);
}

long svc_23(void)
{
    unsigned char *event = st_pointer(st_cursor_value());
    event[0] = 127;
    return 0;
}

/* A tiny object directory and a two-record output buffer exercise the
   C calling convention without requiring the Windows loader. */
long svc_05(long base, long offset)
{
    (void)base;
    (void)offset;
    abort();
}

long svc_15(short offset, short object_index)
{
    unsigned char *song = st_read_pointer(st_cell_pointer(st_loader_ptr));
    CHECK(object_index == 32);
    return (long)st_address(song + be_read32(song + 0x480) + offset);
}

long svc_2B(void)
{
    struct test_loader *loader = test_loader();
    CHECK(loader->appended < 2);
    loader->appended_ticks[loader->appended++] = be_read32(st_cell_pointer(st_tick_ptr));
    return 0;
}

static void check_track_header(void)
{
    static unsigned char song[0x600];
    static unsigned char variables[4];
    st_write_pointer(atari_mem + st_loader_ptr, variables);
    st_write_pointer(variables, song);
    be_write32(song + 0x480, 0x500);
    CHECK(object_has_data(32) && !object_has_data(33));
    CHECK(st_pointer((uint32_t)object_field_address(3, 0, 1)) == song + 0x503);
    object_header_set(3, 0, 1, 0xe7);
    track_parameter_set(5, 32, -25);
    object_header_set(16, 0, 1, -711);
    CHECK(track_parameter_get(3, 32) == 231 && object_header_get(5, 0, 1) == -25);
    CHECK(track_parameter_get(16, 32) == -711 && be_read16(song + 0x510) == 0xfd39);
    be_write32(song + 0x52c, 0x3c901234);
    CHECK(object_first_position(32) == 0x1234);
    be_write32(song + 0x52c, 0x7fffffff);
    CHECK(object_first_position(32) == 0);
}

static void check_note_edits(void)
{
    unsigned char *song = test_loader()->song;
    unsigned char *attack = song + entry_offset;
    unsigned char *status = song + status_offset;
    st_write_pointer(atari_mem + st_note_ptr, status + 2);
    st_write_pointer(atari_mem + st_velocity_ptr, status + 4);
    st_write_pointer(atari_mem + st_port_ptr, status + 6);
    st_set_cursor(st_address(attack));
    be_write32(attack, 192);
    be_write32(attack + 6, 288);
    be_write16(song + flags_offset, 0);
    be_write16(status, 0x92);
    be_write16(status + 2, 60);
    be_write16(status + 4, 97);
    st_run_cursor(st_decode_callback);
    be_write32(atari_mem + st_note_start_long, 30);
    be_write32(atari_mem + st_note_end_long, 100);
    set_note_length();
    CHECK(test_loader()->appended == 2 && test_loader()->appended_ticks[0] == 192);
    CHECK(test_loader()->appended_ticks[1] == 292 && st_pointer(st_cursor_value()) == attack);
    st_run_cursor(st_decode_callback);
    CHECK(cursor_note_length() == 96);
    CHECK(st_read_pointer(atari_mem + st_note_off_long) == attack + 6);
    CHECK(st_pointer(st_cursor_value()) == attack && be_read32(song + tick_offset) == 192);
    scale_velocity(-1);
    CHECK(be_read16(status + 4) == 127);
    scale_velocity(1);
    CHECK(be_read16(status + 4) == 95);
    be_write16(status + 4, 1);
    scale_velocity(-2);
    CHECK(be_read16(status + 4) == 1);

    be_write32(attack + 6, 0);
    CHECK(cursor_note_length() == 3000 && !be_read32(atari_mem + st_note_off_long));
    be_write32(attack + 6, 288);
    be_write16(status + 4, 0);
    CHECK(cursor_note_length() == -1);
    mark_event_and_paired_off_deleted();
    CHECK(attack[0] == 0 && attack[6] == 0);
    be_write16(status + 4, 64);
    mark_event_and_paired_off_deleted();
    CHECK(attack[0] == 127 && attack[6] == 127 && st_pointer(st_cursor_value()) == attack);

    be_write16(atari_mem + st_min_offset_word, (uint16_t)-12);
    be_write16(atari_mem + st_max_offset_word, 16);
    be_write16(atari_mem + st_smoothed_word, 0);
    smooth_quantize_offset(-90);
    CHECK((short)be_read16(atari_mem + st_smoothed_word) == -12);
    smooth_quantize_offset(63);
    CHECK(be_read16(atari_mem + st_smoothed_word) == 16);
}

/* Check the GEM calls made by the C17 renderer independently of the
   Windows loader, including a bar clipped at the right pane edge. */
static void check_hyper_bars(void)
{
    enum {
        baseline = 95, bar_height = 31, row_height = 33, max_velocity = 127,
        ticks_per_beat = 192, ticks_per_pixel = 4, nominal_width = 4,
        right = 540, toolbar_height = 31
    };
    static unsigned char beat[2], definition[8];
    be_write16(beat, ticks_per_beat);
    st_write_pointer(atari_mem + st_click_ticks_ptr, beat);
    st_put_word(st_list_right_word, right);
    st_put_word(st_bar_width_word, nominal_width);
    st_put_word(st_bar_height_word, bar_height);
    st_put_word(st_list_row_word, row_height);
    st_put_word(st_pixel_ticks_word, ticks_per_pixel);
    st_put_word(st_row_20_word, 0);
    st_put_word(st_row_40_word, 0);
    struct editor_fixture *trace = editor_fixture_state();
    for (int room = 1; room <= nominal_width + 1; ++room) {
        st_put_word(st_event_x_word, right - room);
        short width = (short)(room < nominal_width ? room : nominal_width);
        for (int value = 0; value <= max_velocity; ++value) {
            unsigned before = trace->bar_count;
            st_put_word(st_event_value_word, value);
            /* The next beat is outside the bar. No subdivision is active. */
            draw_list_row_bar(baseline, 1, right, NULL, right, 0);
            CHECK(trace->bar_count == before + 1);
            const short expected[] = {
                (short)(right - room), baseline, row_height - 1,
                (short)(value * bar_height / max_velocity), width, 0
            };
            CHECK(!memcmp(trace->last_bar, expected, sizeof expected));
        }
    }

    /* A collapsed pane and an invalid time scale cannot draw bars. */
    unsigned before = trace->bar_count;
    st_write_pointer(atari_mem + st_list_definition_ptr, definition);
    st_put_word(st_list_height_word, toolbar_height);
    st_put_word(st_toolbar_height_word, toolbar_height);
    draw_list_scrollbar();
    drag_list_scrollbar();
    st_put_word(st_pixel_ticks_word, 0);
    CHECK(!draw_list_row_bar(baseline, 1, right, NULL, right, 0));
    CHECK(trace->bar_count == before);
}

int main(void)
{
    check_image_addresses();
    unsigned char *table = atari_mem + 21;
    st_write_pointer(table + 4, atari_mem + 63);
    store_register(1, -1234, table);
    CHECK(load_register(1, table) == -1234 && be_read32(atari_mem + 63) == (uint32_t)-1234);
    check_text();
    check_arithmetic();
    check_packed_data();
    check_gem();
    check_raster();
    check_shared_events();
    check_shared_fields();
    check_arrangement();
    check_note_edits();
    check_track_header();
    check_hyper_bars();
    check_matrix_pixels();
    signed char setting = -1;
    CHECK(ensure_positive_list_setting(&setting) == 16 && setting == 16);
    for (int delta = SHRT_MIN; delta <= SHRT_MAX; ++delta) {
        const int expected = delta < -5 ? delta + 5 : delta > 5 ? delta - 5 : 0;
        CHECK(apply_mouse_dead_zone(5, (short)delta) == expected);
    }
    return EXIT_SUCCESS;
}
