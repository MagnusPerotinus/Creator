/* Boundary checks on the address map used by C17 and be<T>. */
#ifndef CREATOR_IMAGE_ADDRESS_H
#define CREATOR_IMAGE_ADDRESS_H

#include "st_address.h"
#include "application_memory.h"

_Static_assert(sizeof(uintptr_t) == 8, "Use a native x64 toolchain");

static void check_address_map(unsigned char *song, size_t length, st_cursor_fn decode, st_cursor_fn encode)
{
    enum { song_base = 0x200000, decode_address = 0x48e9a, encode_address = 0x48df2 };
    unsigned char *pointer;
    uint32_t address;
    st_cursor_fn callback;
    CHECK((uintptr_t)song > UINT32_MAX);
    CHECK(!st_map_data(0, song, length));
    CHECK(!st_map_data(song_base, NULL, length));
    CHECK(!st_map_data(song_base, song, 0));
    CHECK(!st_map_data(UINT32_MAX, song, 2));
    CHECK(!st_map_data(ATARI_BASE - 1, song, 2));
    CHECK(!st_map_data(ATARI_BASE + ATARI_MEM_SIZE - 1, song, length));
    CHECK(!st_map_data(song_base, atari_mem + 1, length));
    CHECK(st_map_data(song_base, song, length));
    CHECK(!st_map_data(song_base + 1, &address, sizeof address));
    CHECK(!st_map_data(song_base + 1024, song + 1, length - 1));
    CHECK(st_address(song + length - 1) == song_base + length - 1);
    CHECK(!st_try_pointer(song_base + (uint32_t)length, &pointer));
    CHECK(!st_try_address(song + length, &address));
    CHECK(!st_map_cursor(0, decode));
    CHECK(!st_map_cursor(decode_address, NULL));
    CHECK(!st_map_cursor(song_base, decode));
    CHECK(st_map_cursor(decode_address, decode));
    CHECK(!st_map_cursor(decode_address, encode));
    CHECK(!st_map_cursor(encode_address, decode));
    CHECK(st_map_cursor(encode_address, encode));
    CHECK(!st_map_data(encode_address - 1, &address, sizeof address));
    CHECK(!st_try_pointer(decode_address, &pointer));
    CHECK(!st_try_cursor(song_base, &callback));
    CHECK(st_cursor_routine(0) == NULL && st_cursor_address(NULL) == 0);
    CHECK(st_cursor_address(decode) == decode_address && st_cursor_routine(encode_address) == encode);
}
#endif
