/* Checks the song memory services (src/win/loader/song_memory.c) against the layout the loader builds. */
#include <cstdio>
#include "check.hpp"
#include "creator.h"
#include "stubs.h"
#include "loader_entries.hpp"
#include "loader_addresses.hpp"

LOADER_VARS *loader_variables();

static unsigned char *song() { return (unsigned char *)(void *)loader_variables()->song_base; }
static uint32_t table(unsigned count) { return be_read32(song() + 0x400 + 4 * count); }
static long end_offset() { return (unsigned char *)(void *)loader_variables()->events_end - song(); }

/* One 6-byte event: note, status (0x90 note on, 0x80 note off), position, velocity, channel 0. */
static void put_event(unsigned char *event, unsigned note, unsigned status, uint32_t position, unsigned velocity)
{
    be_write32(event, (note << 24) | (status << 16) | position);
    be_write16(event + 4, (unsigned short)(velocity << 9));
}
static uint32_t position_at(unsigned char *list, int index) { return be_read32(list + 6 * index) & 0xFFFFF; }
static void set_cursor(unsigned char *event) { be_write32(loader_address(0x4A174), st_address(event)); }
static unsigned char *cursor() { return loader_pointer(0x4A174); }

/* src/win/loader/event_cursor.c: svc 0x1D, 0x1E, 0x23, 0x2C on lists in free song memory */
static void check_event_cursor()
{
    unsigned char *list = song() + 0x8000;
    put_event(list, 60, 0x90, 30, 100);               /* svc_1E: sort, the cursor follows its event */
    put_event(list + 6, 62, 0x90, 10, 100);
    put_event(list + 12, 64, 0x90, 20, 100);
    be_write32(list + 18, 0xFFFFF);
    set_cursor(list + 6);
    check(svc_1E(list) == 1 && position_at(list, 0) == 10 && position_at(list, 1) == 20 && position_at(list, 2) == 30);
    check(cursor() == list && list[0] == 62);

    put_event(list, 60, 0x90, 10, 100);               /* svc_1D: the note off for the first note on */
    put_event(list + 6, 60, 0x90, 15, 90);
    put_event(list + 12, 60, 0x80, 20, 64);
    put_event(list + 18, 60, 0x90, 25, 0);            /* note on with velocity 0 ends a note too */
    be_write32(list + 24, 0xFFFFF);
    set_cursor(list);
    svc_1E(list);                                     /* (decodes the cursor event; nothing to sort) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the table is stored in Atari byte order
    const auto &table = *st_ptr<const LoaderEntries *>(svc_33());
    check((*table.note_off)() == 25 && (*table.note_off_internal)() == 25);
    check(cursor() == list && loader_long(loader_var::event_position) == 10);
    check(svc_1D() == 25 && cursor() == list + 18);
    check((*table.note_off)() == 0 && cursor() == list + 18);

    set_cursor(list);                                 /* svc_23: mark the cursor event deleted */
    svc_23();
    check(list[0] == 0x7F && (list[1] & 0xF0) == 0 && list[4] == 0);

    put_event(list, 60, 0x90, 10, 100);               /* svc_2C: runs 10 30 50 and 20 40 merged */
    put_event(list + 6, 61, 0x90, 30, 100);
    put_event(list + 12, 62, 0x90, 50, 100);
    put_event(list + 18, 63, 0x90, 20, 100);
    put_event(list + 24, 64, 0x90, 40, 100);
    be_write32(list + 30, 0xFFFFF);
    set_cursor(list + 18);
    check(svc_2C(list, list) == 1);
    for (int index = 0; index < 5; index++) {
        check(position_at(list, index) == (uint32_t)(10 + 10 * index));
    }
    check(be_read32(list + 30) == 0xFFFFF && cursor() == list + 6 && list[6] == 63);

    put_event(list, 60, 0x90, 30, 100);               /* svc_1E: an event moves with its continuation */
    be_write32(list + 6, 0x81020304);
    be_write16(list + 10, 0x0506);
    put_event(list + 12, 62, 0x90, 10, 100);
    be_write32(list + 18, 0xFFFFF);
    set_cursor(list + 12);
    check(svc_1E(list) == 1 && list[0] == 62 && list[6] == 60 && be_read32(list + 12) == 0x81020304);
    check(cursor() == list);
}

int main()
{
    svc_0E();
    svc_0D();                                         /* empty song: object 0 at 0x1D40, object 1 after it */
    check(be_read16(song()) == 0x103 && be_read16(song() + 4) == 0x650 && song()[0x329] == 1);
    check(table(0) == 0x1D40 && table(1) == 0x1D72 && table(2) == 0x1D40 && table(0x64F) == 0x1D40);
    check(be_read32(song() + 0x1D40 + 0x2C) == 0x7FFFFFFF && end_offset() == 0x1D72 + 0x2C);
    check(svc_3A(0) == 0x32 && svc_3A(1) == 0 && svc_3A(7) == 0x32);
    check(svc_15(0x2C, 0) == st_number<long>(song() + 0x1D40 + 0x2C) && svc_14(0x24) == st_number<long>(song() + 0x24));

    svc_17(5);                                        /* object 5: new and empty, object 1 moves behind it */
    check(table(5) == 0x1D72 && table(1) == 0x1DA4 && song()[0x1D72 + 2] == 0x2C);
    check(svc_3A(5) == 0x32 && end_offset() == 0x1DA4 + 0x2C);

    unsigned char *events = song() + 0x1D72 + 0x2C;   /* insert one event into object 5, then delete it */
    check(svc_21(events, events + 6) == 0);
    check(table(5) == 0x1D72 && table(1) == 0x1DAA && svc_3A(5) == 0x38 && end_offset() == 0x1DAA + 0x2C);
    be_write32(events, 0x7F000010);                   /* a marker event (0x7F, type 0): svc_22 drops it */
    be_write16(events + 4, 0);
    check(svc_22(5) == 6 && table(1) == 0x1DA4 && svc_3A(5) == 0x32);
    check(svc_21(events, events + 6) == 0 && svc_20(events, events + 6) == 0 && table(1) == 0x1DA4);
    check(svc_21(events, events + 7) == 1 && be_read16(loader_address(0x49F86)) == 0x0F);   /* odd size */

    svc_24(5);                                        /* copy object 5 (only its end) behind the last object */
    check(end_offset() == 0x1DA4 + 0x2C);

    /* svc_2B: the decoded event (note on, key 60, velocity 100 at position 0x123) appended at the end */
    unsigned char *decoded = (unsigned char *)loader_address(0x49F94), *end = song() + end_offset();
    decoded[1] = 0x90; decoded[3] = 60; decoded[5] = 100;
    be_write32(loader_address(0x4A170), 0x123);
    check(svc_2B() == 0 && be_read32(end) == 0x3C900123 && be_read16(end + 4) == 0xC800);
    check(be_read32(end + 6) == 0x7FFFFFFF && end_offset() == 0x1DA4 + 0x2C + 6);
    be_write32(loader_address(0x4A174), st_address(end));           /* svc_26: move from the cursor */
    be_write32(end + 6, 0x000FFFFF);
    check(svc_26(-0x200) == 0xFFFFF && be_read32(end) == 0x3C900000);   /* clipped at 0 */

    check_event_cursor();

    return check_result("song_check");
}
