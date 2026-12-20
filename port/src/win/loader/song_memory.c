/* Song memory of the C-Lab loader, translated from the loader's 68000 code (CREATOR.PRG; addresses
   in the comments; disassembly in Git 97c9a05:creator-work/logs/step15-svc-asm.txt and loader-svc-dump.txt). All of it is
   Atari memory: big-endian, reached through the views of song_format.hpp.

   Layout, from song_base:
     0x0000  header, 0x400 bytes of settings (words; defaults from FUN_00043ECC, header_defaults)
     0x0400  object table: 0x650 offsets (from song_base) of the objects, one long each
     0x1D40  objects, one after another in the order of their offsets: a 0x2C-byte header, then 6-byte
             events (long head + word); head bit 31 = continuation of the previous event, head & 0xFFFFF =
             0xFFFFF ends an object, 0x7FFFFFFF ends a list.
   Object 0 is the one being edited, object 1 the last one: its event area runs to events_end (LOADER_VARS
   0x8C), where the free space up to mem_limit starts. Objects that are empty share their offset with the
   object after them; the size of an object is the distance to the next higher offset (svc 0x3A). Deleting
   or inserting bytes moves everything behind and corrects every table entry behind the place.

   This file moves blocks of song memory, so it works with byte addresses; the address arithmetic is kept in
   the few helpers at the top. */
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>

#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

long transport_key(unsigned char key);            /* play_routine.c: '0', '(', ')', 's', '*' */

namespace {

namespace var = loader_var;
using song::Event;

constexpr std::size_t header_size = 0x400;
constexpr unsigned object_count = 0x650;          /* table entries 0..0x64F; 0x650 passes the range check */
constexpr std::uint32_t objects_start = header_size + object_count * 4U;   /* 0x1D40 */
constexpr std::uint32_t list_end = 0x7FFFFFFFU;
constexpr std::uint32_t continuation = 0x80000000U;
constexpr std::ptrdiff_t event_bytes = song::event_size;
constexpr std::ptrdiff_t move_block = 12;         /* FUN_00044E6E (in delete_range) moves 12-byte blocks */
constexpr unsigned record_object = 1;
constexpr unsigned undo_object = 2;
constexpr unsigned word_mask = 0xFFFF;
constexpr unsigned byte_mask = 0xFF;
constexpr unsigned byte_shift = 8;
constexpr int logged_notes = 5;

/* song header offsets */
constexpr std::size_t current_object_offset = 0x24;   /* word: the object selected for editing */
constexpr std::size_t default_pointer_offset = 0x3D8;

/* relocate_flags while song memory is edited */
constexpr unsigned char editing = 1;              /* the play routine is held */
constexpr unsigned char edit_finished = 0x0B;     /* it relocates */
constexpr unsigned request_bit = 0x01;            /* request_flags: object 1 was rebuilt */
constexpr unsigned busy_bit = 0x01;               /* keep_busy */

/* error codes of status_word */
constexpr std::int16_t status_bad_object = 0x0A;
constexpr std::int16_t status_empty_range = 0x0C;
constexpr std::int16_t status_outside = 0x0D;
constexpr std::int16_t status_no_next_object = 0x0E;
constexpr std::int16_t status_odd_size = 0x0F;
constexpr std::int16_t status_busy = 0x10;
constexpr std::int16_t status_memory_full = 0x100;

void set_status(std::int16_t code) { loader_word(var::status_word) = code; }

/* ---- addresses in song memory ---- */

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): an address in song memory
unsigned char *offset(unsigned char *address, std::ptrdiff_t bytes) { return address + bytes; }

/* a pointer field of LOADER_VARS as a byte address */
template <typename Field>
unsigned char *host_pointer(const Field &field) { return static_cast<unsigned char *>(static_cast<void *>(field)); }

unsigned char *mem_limit() { return host_pointer(loader_variables()->mem_limit); }
unsigned char *events_end() { return loader_pointer(var::write_pointer); }
void set_events_end(unsigned char *end) { set_loader_pointer(var::write_pointer, end); }

/* an address as the 32-bit value the program gets */
long as_long(const unsigned char *address)
{
    return static_cast<long>(st_address(address));
}

be<std::uint32_t> &table(unsigned object)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): a big-endian long of the object table
    return *reinterpret_cast<be<std::uint32_t> *>(song::at(song::object_table_offset + std::size_t{4} * object));
}

std::uint16_t header_word(std::size_t offset) { return be_read16(song::at(offset)); }
void set_header_word(std::size_t offset, unsigned value) { be_write16(song::at(offset), static_cast<std::uint16_t>(value)); }

/* FUN_00043E66 / 00043E80 (object_address, object_events): address of object n, and of its first event;
   status 0x0A when n is too big. */
unsigned char *object_address(unsigned object)
{
    if (object > object_count) {
        set_status(status_bad_object);
        return song::base();
    }
    return song::at(table(object));
}
Event object_events(unsigned object) { return song::ObjectHeader(object_address(object)).events(); }

bool ends_object(std::uint32_t head) { return (head & song::position_mask) >= song::position_mask; }
void copy_event(Event target, Event from) { std::memmove(target.address(), from.address(), song::event_size); }
void copy_header(unsigned target, unsigned from)
{
    std::memcpy(object_address(target), object_address(from), song::object_header_size);
}

/* FUN_00043ECC: default settings in the header (words; FUN_00043DE2 refuses offsets above 0x400). */
void header_defaults()
{
    struct Word {
        std::size_t offset;
        unsigned value;
    };
    /* among them: 0x04 = 0x650 objects, 0x08 = 0 (the MIDI clock counter at a locate, play_routine.c),
       0x22 = 0x300 (the record pre-roll: a bar of 4/4) */
    constexpr std::array<Word, 15> words{{
        {0x00, 0x103}, {0x02, 0x1267}, {0x04, 0x650}, {0x06, 0x78}, {0x0C, 0}, {0x0E, 0},
        {0x10, 5}, {0x12, 5}, {0x14, 5}, {0x16, 5}, {0x18, 0}, {0x1A, 0xFF}, {0x22, 0x300}, {0x08, 0}, {0x0A, 0},
    }};
    constexpr std::size_t flag_329 = 0x329;
    constexpr std::size_t arrange_mode = 0x324;

    std::memset(song::base(), 0, header_size);
    for (const Word &word : words) {
        set_header_word(word.offset, word.value);
    }
    be_write32(song::at(default_pointer_offset), static_cast<std::uint32_t>(as_long(loader_address(var::default_header_ptr))));
    *song::at(flag_329) = 1;
    *song::at(arrange_mode) = 0;
}

/* events_end = object 1's event list, empty */
void empty_record_object()
{
    const Event end = object_events(record_object);
    set_events_end(end.address());
    end.set_raw(list_end);
}

/* FUN_0004658E: object 1 takes object 0's header and an empty event list; the play routine is told */
void renew_record_object()
{
    copy_header(record_object, 0);
    empty_record_object();
    loader_set_bits(var::request_flags, request_bit);   /* then the loader jumps to 0x409D2 (the play routine's request) */
}

/* FUN_000465BC + FUN_00046542/4658E (empty_record_object, renew_record_object): object 1 starts after
   object 0's end marker, with a copy of object 0's header; events_end is its (empty) event list. */
void rebuild_last_object()
{
    table(record_object) = table(record_object) + static_cast<std::uint32_t>(song::object_header_size + song::event_size);
    renew_record_object();
}

/* an object's bytes: [start, end), end = the next higher offset */
struct ObjectRange {
    unsigned char *start = nullptr;
    unsigned char *end = nullptr;
    bool found = false;                           /* false when no offset is higher */
};

ObjectRange object_range(unsigned object)         /* FUN_00044F6E */
{
    constexpr std::uint32_t no_offset = 0xFFFFFFFEU;
    const std::uint32_t from = table(object);
    std::uint32_t target = no_offset;
    bool found = false;
    for (unsigned index = 0; index < object_count; index++) {
        const std::uint32_t entry = table(index);
        if (from < entry && entry < target) {
            target = entry;
            found = true;
        }
    }
    return ObjectRange{song::at(from), song::at(target), found};
}

/* FUN_00044F2A / 00044E9C: entries behind `place` move by `delta` bytes. */
void move_entries_behind(const unsigned char *place, std::int32_t delta)
{
    const auto place_offset = static_cast<std::uint32_t>(place - song::base());
    for (unsigned index = 0; index < object_count; index++) {
        if (place_offset < table(index)) {
            table(index) = table(index) + static_cast<std::uint32_t>(delta);
        }
    }
}

/* FUN_00044E30: checks for a range [from, to); status 0x0C, 0x0D or 0x0F and false when it is not usable. */
bool range_ok(const unsigned char *from, const unsigned char *output)
{
    if (!(from < output)) {
        set_status(status_empty_range);
        return false;
    }
    /* mem_end: the program also stores plain numbers here (0xFFFFFFFF, 0x7FFFF from copy_memory_ceiling = an ST
       address); a value below the song memory is such an ST number and limits nothing in the port */
    const auto mem_end = static_cast<std::uint32_t>(loader_variables()->mem_end);
    if (mem_end >= st_address(song::base()) && st_address(from) > mem_end) {
        set_status(status_outside);
        return false;
    }
    if (((output - from) & 1) != 0) {
        set_status(status_odd_size);
        return false;
    }
    return true;
}

void hold_recording(int delta)                    /* not_recording: nesting count of edits */
{
    loader_word(var::not_recording) = static_cast<std::int16_t>(loader_word(var::not_recording) + delta);
}

/* FUN_00044FDC: deletes [from, to): everything up to events_end moves down. Returns the bytes removed, or -1. */
long delete_range(unsigned char *from, unsigned char *output)
{
    hold_recording(1);
    if (!range_ok(from, output)) {
        hold_recording(-1);
        return -1;
    }
    const std::ptrdiff_t removed = output - from;
    const unsigned char *limit = offset(events_end(), move_block);   /* FUN_00044E6E copies 12-byte blocks up to here */
    if (output <= limit) {
        const std::ptrdiff_t blocks = (limit - output) / move_block + 1;
        std::memmove(from, output, static_cast<std::size_t>(blocks * move_block));
    }
    move_entries_behind(from, -static_cast<std::int32_t>(removed));
    set_events_end(offset(events_end(), -removed));
    hold_recording(-1);
    return static_cast<long>(removed);
}

/* FUN_00044FCC: empties an object (deletes its bytes up to the next object); status 0x0E without one. */
void empty_object(unsigned object)
{
    const ObjectRange range = object_range(object);
    if (range.found) {
        delete_range(range.start, range.end);
    } else {
        set_status(status_no_next_object);
    }
}

/* FUN_00045032: object n becomes the edited object 0 (its old contents go to object 2, which is emptied
   first); the header remembers n at 0x24. */
void select_object()
{
    const unsigned count = loader_uword(var::selected_object);
    if (table(count) == table(0)) {
        return;
    }
    if (table(undo_object) != table(0)) {
        empty_object(undo_object);
    }
    table(undo_object) = table(count).get();
    set_header_word(current_object_offset, count);
    table(count) = table(0).get();                    /* LAB_0004506E */
}

void edit_done()                                  /* FUN_00045020 */
{
    if (loader_byte(var::relocate_flags) == 0) {
        loader_byte(var::relocate_flags) = edit_finished;
    }
}

/* ---- the decoded event (loader words 0x49F94..) ---- */

/* the low byte of decoded word `word` (0x49F95, 97, ...) */
std::uint32_t decoded_low(unsigned word) { return loader_byte(var::decoded + word * 2 + 1); }

/* FUN_00048E04: the decoded event as a 6-byte event at `event`. */
void encode_event(Event event)
{
    constexpr unsigned status_nibble = 0xF0;
    constexpr unsigned channel_nibble = 0x0F;
    constexpr unsigned flag_bits = 0x1F;          /* of the byte at decoded + 0x0F */
    constexpr std::uint32_t flags_offset = 0x0F;
    constexpr unsigned flag_shift = 4;
    constexpr unsigned data_mask = 0x7F;
    constexpr unsigned data_2_shift = 9;
    constexpr std::uint32_t data_1_field = 0x7F00;
    constexpr unsigned word_shift = 16;
    constexpr unsigned top_shift = 24;
    constexpr std::uint32_t byte_1_top = 0x00800000U;
    constexpr std::uint32_t tail_tops = 0x8080U;
    constexpr std::uint32_t byte_4_top = 0x8000U;
    constexpr std::uint32_t byte_5_top = 0x80U;
    constexpr unsigned mark_byte_5 = 1;           /* decoded_flags: the top bits of the extension's bytes */
    constexpr unsigned mark_byte_4 = 2;
    constexpr unsigned mark_byte_1 = 4;
    constexpr unsigned word_0 = 0;                /* the decoded words */
    constexpr unsigned word_1 = 1;
    constexpr unsigned word_2 = 2;
    constexpr unsigned word_3 = 3;
    constexpr unsigned word_4 = 4;
    constexpr unsigned word_5 = 5;

    const unsigned flags = loader_uword(var::decoded_flags);
    if (flags == 0) {
        const std::uint32_t data = (decoded_low(word_0) & channel_nibble) |
                                   ((loader_byte(var::decoded + flags_offset) & flag_bits) << flag_shift) |
                                   ((decoded_low(word_2) & data_mask) << data_2_shift);
        event.set_tail(static_cast<std::uint16_t>(data));
        const std::uint32_t position = loader_long(var::event_position) & song::position_mask;
        const std::uint32_t status = (decoded_low(word_0) & status_nibble) | ((decoded_low(word_1) << byte_shift) & data_1_field);
        event.set_raw((status << word_shift) | position);
        return;
    }
    /* FUN_00048BB4: an extension (continuation) event */
    std::uint32_t first = (decoded_low(word_0) << top_shift) | (decoded_low(word_1) << word_shift) | (decoded_low(word_2) << byte_shift);
    first = (first | continuation) & ~byte_1_top;
    if ((flags & mark_byte_1) != 0) {
        first |= byte_1_top;
    }
    event.set_raw(first);
    std::uint32_t second = (decoded_low(word_3) << word_shift) | (decoded_low(word_4) << byte_shift) | decoded_low(word_5);
    second &= ~tail_tops;
    if ((flags & mark_byte_5) != 0) {
        second |= byte_5_top;
    }
    if ((flags & mark_byte_4) != 0) {
        second |= byte_4_top;
    }
    event.set_tail(static_cast<std::uint16_t>(second));
    event.byte(3) = static_cast<unsigned char>(second >> word_shift);
}

}  // namespace

/* FUN_000465BC: events_end = object 1's event list (empty), for the play routine's request bit 1 */
void song_memory_refresh_end()
{
    empty_record_object();
}

/* svc 0x0C (0x4700C): command by key code through the table at 0x4A320 (code low byte = table byte 3, or
   code high byte = table byte 0). The program uses 0x72 after loading a song (refresh_record_header): without it
   events_end stayed where the old song ended, every object behind it counted as outside the song
   (check_track_data: "Data ERROR ... leave IMMEDIATELY editor!") and gaps were opened behind the
   end. The other commands are transport keys of the real-time system (play_routine.c). */
long svc_0C(short code)
{
    constexpr unsigned undo_scan = 0x61;
    constexpr unsigned key_renew = 0x72;
    constexpr unsigned key_toggle_run = 0x2E;
    const unsigned key = static_cast<unsigned>(code) & word_mask;

    if ((key >> byte_shift) == undo_scan) {       /* the Undo key (scan 0x61): 0x47040 */
        /* swap the table entries of the current object (header word 0x24) and object 2, the undo copy */
        const unsigned current = header_word(current_object_offset);
        const std::uint32_t entry = table(current);
        table(current) = table(undo_object).get();
        table(undo_object) = entry;
        static int notes;
        if (notes++ < logged_notes) {
            log_note("svc_0C Undo: object {} <-> object 2", current);
        }
        return static_cast<long>(current);
    }
    switch (key & byte_mask) {
    case key_renew:                               /* 0x4658E: object 1 takes object 0's header, events_end */
        renew_record_object();
        return 0;
    case key_toggle_run:                          /* 0x47078: toggle bit 0 of 0x4A032, return that byte */
        loader_byte(var::run_flags) = static_cast<unsigned char>(loader_byte(var::run_flags) ^ 1U);
        return loader_byte(var::run_flags);
    default: {
        const long result = transport_key(static_cast<unsigned char>(key & byte_mask));
        if (result == -1) {
            log_note("svc_0C 0x{:04X}: no command for this key", key);
            return 0;
        }
        return result;
    }
    }
}

/* ---- services ---- */

long svc_0D()                                     /* 0x46530: new, empty song */
{
    log_note("svc_0D: new song at 0x{}, limit 0x{}", static_cast<void *>(song::base()), static_cast<void *>(mem_limit()));
    header_defaults();
    for (unsigned index = 0; index < object_count; index++) {
        table(index) = objects_start;
    }
    std::memset(object_address(0), 0, song::object_header_size);
    object_events(0).set_raw(list_end);
    rebuild_last_object();
    loader_word(var::pending_ticks) = 0;
    set_loader_pointer(var::object_0_address, object_address(0));
    return 0;
}

long svc_14(short offset_in_song)                 /* 0x43E1A: song base + offset */
{
    return as_long(song::at(static_cast<std::uint16_t>(offset_in_song)));
}

long svc_15(short offset_in_object, short object) /* 0x43E2A: address of object n + offset */
{
    const unsigned count = static_cast<std::uint16_t>(object);
    const unsigned char *address = offset(object_address(count), static_cast<std::uint16_t>(offset_in_object));
    if (address >= mem_limit()) {
        log_note("svc_15: object {} + 0x{:X} lies behind mem_limit (table entry 0x{:X}, song 0x{}, limit 0x{})", object,
                 static_cast<std::uint16_t>(offset_in_object), table(count).get(), static_cast<void *>(song::base()),
                 static_cast<void *>(mem_limit()));
    }
    return as_long(address);
}

long svc_16(short offset_in_object, short low, short high)   /* 0x43E42: object number from two values (FUN_00043FB4) */
{
    constexpr unsigned pattern_shift = 4;
    constexpr unsigned track_mask = 0x1F;
    const unsigned object = (((static_cast<std::uint16_t>(high) + 1U) << pattern_shift) +
                             (static_cast<std::uint16_t>(low) & track_mask)) & word_mask;
    return as_long(offset(object_address(object), static_cast<std::uint16_t>(offset_in_object)));
}

long svc_17(short object)                         /* 0x46556: object n becomes a new empty object at the end */
{
    const unsigned count = static_cast<std::uint16_t>(object);
    table(count) = table(record_object).get();
    const song::ObjectHeader header(object_address(count));
    header.byte(2) = static_cast<unsigned char>(song::object_header_size);
    header.events().set_raw(list_end);
    rebuild_last_object();
    return 0;
}

/* svc 0x0B (0x450B2): the recording is kept - the record buffer (object 1, filled by the receive routines,
   recorder.c) becomes object n, whose old events go to object 2 for Undo; a new empty object 1 follows. */
long svc_0B(short object)
{
    loader_word(var::selected_object) = object;
    loader_word(var::loader_request) = 1;         /* (the loader request 1) */
    /* (FUN_000452EA: a checksum of the protection - left out) */
    if (loader_has_bits(var::keep_busy, busy_bit)) {
        set_status(status_busy);
        return 0;
    }
    loader_set_bits(var::keep_busy, busy_bit);
    const unsigned char *recorded = object_events(record_object).address();
    if (recorded == events_end()) {               /* nothing was recorded */
        loader_clear_bits(var::keep_busy, busy_bit);
        return 1;
    }
    static int notes;
    if (notes++ < logged_notes) {
        log_note("svc_0B: {} bytes recorded into object {}", static_cast<unsigned>(events_end() - recorded), object);
    }
    select_object();                              /* FUN_00045032 (it also reads the cartridge port) */
    table(static_cast<std::uint16_t>(object)) = table(record_object).get();
    /* behind the recording's end marker */
    table(record_object) = static_cast<std::uint32_t>(events_end() - song::base()) + static_cast<std::uint32_t>(song::event_size);
    renew_record_object();                        /* FUN_0004658E */
    loader_clear_bits(var::keep_busy, busy_bit);
    return 0;
}

/* svc 0x05 (0x43376): the word at base + offset. The program reads the cartridge port with it - the dongle:
   run_main_key_checks on every key ($FA00EA, $FB00EA, $FB0000 + table bytes, through trap #8) and
   check_dongle_in_editor (0x11FE5C) when an object is opened for editing (song header long 900 = 0xA0000 + the
   long at svc 0x2D + 0x70 = 0xF00000 + 0xEA, and 0x10000 further: $FA00EA + $FB00EA; without it, Force
   Legato crashed). They answer 0x8100 (dongle.c); Atari addresses below 16 MB are program memory, others host
   addresses. */
long svc_05(long base, long offset_from_base)
{
    constexpr std::uint32_t cartridge_start = 0xFA0000U;
    constexpr std::uint32_t cartridge_end = 0xFC0000U;
    constexpr std::uint32_t atari_end = 0x1000000U;
    constexpr long dongle_answer = 0x8100;
    constexpr int logged_reads = 3;

    const auto address = static_cast<std::uint32_t>(base + offset_from_base);
    if (address >= cartridge_start && address < cartridge_end) {
        static int notes;
        if (notes++ < logged_reads) {
            log_note("svc_05: cartridge read 0x{:06X} -> 0x8100 (dongle.c)", address);
        }
        return dongle_answer;
    }
    if (address < atari_end) {
        return address != 0 ? static_cast<long>(be_read16(static_cast<const unsigned char *>(ATARI_PTR(address)))) : 0;
    }
    return static_cast<long>(be_read16(st_pointer(address)));
}

long svc_19(short object)                         /* 0x45016: select object n for editing */
{
    loader_word(var::selected_object) = object;
    select_object();
    edit_done();
    return 0;
}

long svc_20(void *from, void *target)                 /* 0x44FB0: delete [from, to) */
{
    loader_byte(var::relocate_flags) = editing;
    const long result = delete_range(static_cast<unsigned char *>(from), static_cast<unsigned char *>(target));
    loader_byte(var::relocate_flags) = edit_finished;
    return result < 0 ? 1 : 0;
}

long svc_21(void *from_pointer, void *to_pointer) /* 0x44ECA: open a gap of (to - from) bytes at from */
{
    auto *from = static_cast<unsigned char *>(from_pointer);
    const auto *target = static_cast<const unsigned char *>(to_pointer);
    if (!range_ok(from, target)) {
        log_note("svc_21 insert at song+0x{:X}, {} bytes: refused, status 0x{:X}", static_cast<long>(from - song::base()),
                 static_cast<long>(target - from), loader_uword(var::status_word).get());
        return 1;
    }
    const std::ptrdiff_t size = target - from;
    unsigned char *old_end = events_end();
    unsigned char *new_end = offset(old_end, size);
    if (from < song::base()) {
        log_note("svc_21 insert at song-0x{:X}, {} bytes: before the song", static_cast<long>(song::base() - from),
                 static_cast<long>(size));
        set_status(status_outside);
        return 1;
    }
    if (new_end >= mem_limit()) {
        set_status(status_memory_full);
        log_note("svc_21: song memory full");
        return 1;
    }
    loader_byte(var::relocate_flags) = editing;
    Event(new_end).set_raw(list_end);
    set_events_end(new_end);
    /* move.w -(A2),-(A3) while A2 >= from: also moves the word just below `from`, as the loader does. A gap
       behind the end moves nothing (seen before svc 0x0C was written, when events_end was stale) */
    unsigned char *first_moved = offset(from, -2);
    if (first_moved <= old_end) {
        std::memmove(offset(first_moved, size), first_moved, static_cast<std::size_t>(old_end - first_moved));
    }
    move_entries_behind(from, static_cast<std::int32_t>(size));
    loader_byte(var::relocate_flags) = edit_finished;
    return 0;
}

long svc_22(short object)                         /* 0x456D6: compact: drop marker events (0x7F, type 0) */
{
    constexpr unsigned char marker = 0x7F;
    Event read = object_events(static_cast<std::uint16_t>(object));
    Event write = read;
    std::uint32_t value = read.raw();
    for (;;) {
        if ((value & continuation) != 0) {        /* continuation at the start: skip the event group */
            read = read.next_event();
            value = read.raw();
        }
        if (ends_object(value)) {
            break;
        }
        if (read.data1() == marker && read.status() == 0) {
            read = read.next_event();             /* FUN_00047C5E: drop it and its continuations */
            value = read.raw();
            continue;
        }
        for (bool more = true; more; more = (value & continuation) != 0) {   /* keep the event and its continuations */
            copy_event(write, read);
            write = write.next();
            read = read.next();
            value = read.raw();
        }
    }
    if (read == write) {
        return 0;
    }
    copy_event(write, read);                      /* the end event */
    const long removed = delete_range(write.next().address(), read.next().address());
    return removed < 0 ? -1 : removed;            /* bytes removed */
}

long svc_24(short object)                         /* 0x4578A: copy object n's events to the end of song memory */
{
    Event read = object_events(static_cast<std::uint16_t>(object));
    Event write(events_end());
    std::uint32_t value = read.raw();
    if ((value & continuation) == 0 && ends_object(value)) {
        write.set_raw(list_end);                  /* empty: only the end marker, events_end stays */
        return 0;
    }
    for (;;) {
        copy_event(write, read);
        read = read.next();
        write = write.next();
        if (write.address() >= mem_limit()) {
            write = write.previous();
            set_events_end(write.address());
            write.set_raw(list_end);
            return 1;                             /* memory full */
        }
        value = read.raw();
        if ((value & continuation) == 0 && ends_object(value)) {
            break;
        }
    }
    set_events_end(write.address());
    write.set_raw(list_end);
    return 0;
}

long svc_28(short object)                         /* 0x4508C: empty object n */
{
    loader_word(var::selected_object) = object;
    const unsigned count = static_cast<std::uint16_t>(object);
    if (table(count) != table(0)) {
        empty_object(count);
        table(count) = table(0).get();
    }
    edit_done();
    return 0;
}

/* ---- event lists ---- */

long svc_26(long delta)                           /* 0x457E6: move the events from the cursor by delta */
{
    Event event(loader_pointer(var::event_cursor));
    for (;;) {
        const std::uint32_t position = event.position();
        if (position >= song::position_mask) {
            return static_cast<long>(position);
        }
        long moved = static_cast<long>(position) + delta;
        if (moved < 0) {
            moved = 0;                            /* (the loader notes 1 in D3: clipped at 0) */
        }
        if (moved > static_cast<long>(song::position_mask)) {
            moved = static_cast<long>(song::position_mask);   /* (2: clipped at the end) */
        }
        /* FUN_00048D74 */
        event.set_raw((event.raw() & ~song::position_mask) | (static_cast<std::uint32_t>(moved) & song::position_mask));
        event = event.next_event();
    }
}

long loader_encode_cursor()                       /* direct entry 2 (0x48DF2 -> svc 0x1C): back to the cursor */
{
    encode_event(Event(loader_pointer(var::event_cursor)));
    return 0;
}

long svc_2B()                                     /* 0x48DB0: append the decoded event at the end */
{
    hold_recording(1);
    const Event end(events_end());
    if (end.address() >= mem_limit()) {
        hold_recording(-1);
        return 1;
    }
    set_events_end(end.next().address());
    end.next().set_raw(list_end);
    encode_event(end);
    hold_recording(-1);
    if (loader_word(var::not_recording) == 0) {
        loader_word(var::last_length) = 2;
    }
    return 0;
}

/* Test runs (script command "dump"): song memory from song_base up to events_end + 6 as a file, the same
   bytes a saved song has. */
bool song_memory_dump(const char *path)
{
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    const std::ptrdiff_t size = offset(events_end(), event_bytes) - song::base();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the stream writes chars
    file.write(reinterpret_cast<const char *>(song::base()), size);
    file.close();
    return !file.fail();
}

long svc_3A(short object)                         /* 0x44F52: size of object n (0 without a following object) */
{
    const ObjectRange range = object_range(static_cast<std::uint16_t>(object));
    return range.found ? static_cast<long>(range.end - range.start) : 0;
}
