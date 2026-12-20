/* Event cursor services of the C-Lab loader, translated from the loader's 68000 code (CREATOR.PRG;
   addresses in the comments, disassembly in Git 97c9a05:creator-work/logs/step19-svc-asm.txt and dis-loader-full.txt).

   An event list is a row of 6-byte records in song memory (big-endian): a head (long) and a word.
     head bits 0-19   position (0xFFFFF ends a list, 0xFFFFE is a marker the sort may stop at)
     head bits 20-23  status (0x9 note on, 0x8 note off, ...), byte 0 bits 0-6 the note (data 1)
     head bit 31      continuation: the record belongs to the event before it
     word bits 0-3    channel, bits 4-8 port, byte 4 bits 1-7 velocity (data 2)
   The cursor (LOADER_VARS 0x20 = 0x4A174) points at one event; "decoding" copies that event into the loader
   words 0x49F94.. that the program reads and that svc 0x2B writes back (song_memory.c, encode_event).

   The record layout is song::Event (song_format.hpp). */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"
#include "transform.hpp"

namespace {

namespace var = loader_var;
using song::Event;

using Record = std::array<unsigned char, song::event_size>;   /* one record, kept aside */

constexpr std::uint32_t end_position = song::list_end;        /* ends an event list */
constexpr std::uint32_t marker_position = song::take_end;     /* the sort of svc 0x30 stops here as well */
constexpr std::uint32_t merge_minimum = 0xBB8;    /* free bytes needed for the merge buffer (3000) */
constexpr std::ptrdiff_t merge_reserve = 0x7D0;   /* kept free behind events_end while merging (2000) */
constexpr std::ptrdiff_t merge_gap = 0x14;        /* the buffer starts this far behind the reserve */

/* Sort mode bits (D5 in the loader). */
constexpr std::uint32_t keep_note_order = 0x80000000U;    /* svc 0x30: a note off may not come before its note on */
constexpr std::uint32_t note_order_fixed = 0x40000000U;   /* set when such a pair was put right */
constexpr std::uint32_t stop_at_marker = 0x20000000U;     /* svc 0x30: stop at position 0xFFFFE as well */

constexpr std::uint32_t continuation = 0x80000000U;
constexpr unsigned word_mask = 0xFFFF;
constexpr unsigned byte_mask = 0xFF;
constexpr unsigned byte_shift = 8;
constexpr unsigned word_shift = 16;
constexpr unsigned top_shift = 24;
constexpr unsigned top_bit = 0x80;
constexpr unsigned note_mask = 0x7F;
constexpr unsigned velocity_bits = 0xFE;          /* of byte 4: a note on with velocity 0 is a note off */
constexpr unsigned port_field = 0x1F0;            /* of the event's word */
constexpr unsigned port_shift = 4;
constexpr unsigned port_mask = 0x1F;
constexpr unsigned char deleted_note = 0x7F;      /* svc 0x23: an event marked as deleted (svc 0x22 drops it) */
constexpr std::int16_t status_bad_extension = 0x11;

/* the decoded words (0x49F94, 96, ...) */
constexpr std::uint32_t decoded_word_1 = var::decoded + 2;
constexpr std::uint32_t decoded_word_2 = var::decoded + 4;
constexpr std::uint32_t decoded_word_3 = var::decoded + 6;
constexpr std::uint32_t decoded_word_4 = var::decoded + 8;
constexpr std::uint32_t decoded_word_5 = var::decoded + 10;
/* extension flags in decoded_flags */
constexpr unsigned mark_byte_5 = 1;
constexpr unsigned mark_byte_4 = 2;
constexpr unsigned mark_byte_1 = 4;

unsigned status_and_channel(Event event) { return event.status() | event.channel(); }
unsigned velocity(Event event) { return static_cast<unsigned>(event.data2()); }

Event cursor() { return Event(loader_pointer(var::event_cursor)); }
void set_cursor(Event event) { set_loader_pointer(var::event_cursor, event.address()); }

Event first_head(Event event)                     /* FUN_00045352 */
{
    while (event.is_continuation()) {
        event = event.next();
    }
    return event;
}

bool ends_list(std::uint32_t position, std::uint32_t mode)   /* the end test of FUN_000454D6 */
{
    if (position < marker_position) {
        return false;
    }
    return (mode & stop_at_marker) != 0 || position >= end_position;
}

void copy_record(Event target, Event from) { std::ranges::copy(from.bytes(), target.bytes().begin()); }
void keep_record(Record &kept, Event from) { std::ranges::copy(from.bytes(), kept.begin()); }
void put_record(Event target, const Record &kept) { std::ranges::copy(kept, target.bytes().begin()); }
void swap_records(Event first, Event second) { std::ranges::swap_ranges(first.bytes(), second.bytes()); }
bool is_continuation(const Record &record) { return (record.front() & top_bit) != 0; }

/* FUN_00048B88: an extension record into the decoded words */
void decode_extension(Event event)
{
    constexpr std::uint32_t byte_1_top = 0x00800000U;
    constexpr unsigned byte_4_top = 0x8000;
    constexpr unsigned byte_5_top = 0x0080;

    unsigned flags = 0;
    std::uint32_t data = event.raw() & ~continuation;
    if ((data & byte_1_top) != 0) {
        data &= ~byte_1_top;
        flags |= mark_byte_1;
    }
    unsigned second = event.tail();
    if ((second & byte_4_top) != 0) {
        second &= ~byte_4_top;
        flags |= mark_byte_4;
    }
    if ((second & byte_5_top) != 0) {
        second &= ~byte_5_top;
        flags |= mark_byte_5;
    }
    loader_word(decoded_word_3) = static_cast<std::int16_t>(data & byte_mask);
    loader_word(decoded_word_2) = static_cast<std::int16_t>((data >> byte_shift) & byte_mask);
    loader_word(decoded_word_1) = static_cast<std::int16_t>((data >> word_shift) & byte_mask);
    loader_word(var::decoded) = static_cast<std::int16_t>(data >> top_shift);
    loader_word(decoded_word_5) = static_cast<std::int16_t>(second & byte_mask);
    loader_word(decoded_word_4) = static_cast<std::int16_t>(second >> byte_shift);
    if (flags == 0) {
        flags = mark_byte_5;
        loader_word(var::status_word) = status_bad_extension;
    }
    loader_word(var::decoded_flags) = static_cast<std::int16_t>(flags);
}

/* FUN_00048EA6: the event at the cursor into the decoded words. */
void decode_cursor_event()
{
    const Event event = cursor();
    if (event.is_continuation()) {
        decode_extension(event);
        return;
    }
    loader_word(var::decoded_flags) = 0;
    loader_long(var::event_position) = event.position();
    loader_byte(var::decoded_note) = event.data1();
    loader_word(var::decoded) = static_cast<std::int16_t>(status_and_channel(event));
    loader_word(var::decoded_velocity) = static_cast<std::int16_t>(velocity(event) & note_mask);
    loader_word(var::decoded_port) = static_cast<std::int16_t>((static_cast<unsigned>(event.tail()) >> port_shift) & port_mask);
}

/* FUN_000452B2: from `event` on, the event that equals the decoded one (position, note, velocity, status);
   an invalid Event when there is none. */
Event find_decoded_event(Event event)
{
    for (;;) {
        const std::uint32_t list_position = event.position();
        if (list_position >= end_position) {
            return Event(nullptr);
        }
        if (list_position == loader_long(var::event_position) && (event.data1() & note_mask) == loader_byte(var::decoded_note) &&
            velocity(event) == loader_byte(var::decoded_velocity + 1) &&
            status_and_channel(event) == loader_byte(var::decoded + 1)) {
            return event;
        }
        event = event.next_event();
    }
}

bool is_real_note_on(Event event)
{
    return event.status() == song::status_note_on && (event.byte(4) & velocity_bits) != 0;
}

/* 0x45576: two single-record events with the same note were just swapped; `later` is the one behind. */
void pair_same_note(Event later, std::uint32_t &mode)
{
    const Event earlier = later.previous();
    if (later.channel() != earlier.channel()) {
        return;                                   /* other channel */
    }
    const unsigned later_status = later.status();
    if (is_real_note_on(later) || (later_status != song::status_note_on && later_status != song::status_note_off)) {
        return;                                   /* a real note on, or no note at all */
    }
    const unsigned earlier_status = earlier.status();
    if (is_real_note_on(earlier)) {
        if ((mode & keep_note_order) == 0) {
            return;
        }
        mode |= note_order_fixed;                 /* note on before its note off: the off goes first again */
        later.set_raw((later.raw() & ~song::position_mask) | earlier.position());
        swap_records(earlier, later);
        return;
    }
    if (earlier_status != song::status_note_on && earlier_status != song::status_note_off) {
        return;
    }
    const unsigned later_port = later.tail() & port_field;   /* 0x45606: two note offs change ports */
    const unsigned earlier_port = earlier.tail() & port_field;
    later.set_tail(static_cast<std::uint16_t>((later.tail() & ~port_field) | earlier_port));
    earlier.set_tail(static_cast<std::uint16_t>((earlier.tail() & ~port_field) | later_port));
}

/* FUN_00045662: the event at `current` (with its continuations) goes in front of the event before it. */
void move_event_back(Event current, std::uint32_t &mode)
{
    Record kept{};
    const Event slot = current.previous();
    keep_record(kept, slot);                      /* last record of the event before */
    copy_record(slot, current);
    if (!current.next().is_continuation()) {
        put_record(current, kept);                /* 0x4564E */
        if (is_continuation(kept)) {
            Event record = current;               /* 0x4562C: the head of the event before follows */
            for (;;) {
                record = record.previous();
                const bool more = record.previous().is_continuation();
                swap_records(record.previous(), record);
                if (!more) {
                    return;
                }
            }
        }
        if (current.previous().data1() == current.data1()) {
            pair_same_note(current, mode);
        }
        return;
    }
    Event moved_head = current;                   /* 0x45674: the continuations follow their head */
    for (bool more = true; more; more = current.next().is_continuation()) {
        current = current.next();
        copy_record(current.previous(), current);
    }
    for (;;) {                                    /* 0x4568A: the records of the event before go behind */
        put_record(current, kept);
        if (!is_continuation(kept)) {
            return;
        }
        const Event limit = current;
        moved_head = moved_head.previous();
        current = moved_head;
        keep_record(kept, current.previous());
        for (bool more = true; more; more = current < limit) {
            copy_record(current.previous(), current);
            current = current.next();
        }
        current = current.previous();
    }
}

/* at one position `before` may stay in front of `event` */
bool in_order_at_same_position(Event before, Event event)
{
    const bool notes_in_order =
        loader_word(var::sort_descending) != 0 ? before.data1() >= event.data1() : before.data1() <= event.data1();
    if (notes_in_order) {
        return true;
    }
    const unsigned status = event.status();
    return status != song::status_note_on && status != song::status_marker;
}

struct SortResult {
    std::uint32_t value;                          /* D0: the mode without bit 31, low word 1 if anything moved */
    Event stop;                                   /* where the sort stopped */
};

/* FUN_000454D6: sort the list at `start` by position (an event that is out of place moves back step by step).
   At one position, a note on (status 0x9) or status 0x4 event goes before an event with a higher note
   (lower with sort_descending). */
SortResult sort_events(Event start, std::uint32_t mode)
{
    Event event = start;
    std::uint32_t moved = 0;
    bool done = false;
    while (!done) {
        std::uint32_t list_position = event.position();      /* 0x454DA */
        if (ends_list(list_position, mode)) {
            break;
        }
        for (;;) {                                /* 0x454FA */
            const std::uint32_t before_at = list_position;
            const Event before = event;
            event = event.next_event();
            list_position = event.position();
            if (ends_list(list_position, mode)) {
                done = true;
                break;
            }
            if (list_position > before_at || (list_position == before_at && in_order_at_same_position(before, event))) {
                continue;
            }
            const Event current = event;          /* 0x45548 */
            event = event.previous_event();
            move_event_back(current, mode);
            moved = 1;
            if (event > start) {
                event = event.previous_event();
                if (event <= start) {
                    event = start;
                }
            } else {
                event = start;
            }
            break;
        }
    }
    return SortResult{(mode & ~keep_note_order) | moved, event};
}

/* FUN_0004547E: sort, remember where it stopped, keep the cursor on the decoded event. */
long sort_keeping_cursor(Event list, std::uint32_t mode)
{
    const SortResult result = sort_events(list, mode);
    set_loader_pointer(var::sort_end, result.stop.address());
    if ((result.value & word_mask) == 0) {
        return static_cast<long>(result.value);
    }
    const Event found = find_decoded_event(list);
    if (found.valid()) {
        set_cursor(found);
    }
    return 1;
}

/* one event with its continuations from `from` to `out`, a record per step as the loader copies; false when
   `out` reached `limit` */
bool copy_group(Event &out, Event &from, const unsigned char *limit)
{
    for (bool more = true; more; more = from.is_continuation()) {
        copy_record(out, from);
        out = out.next();
        from = from.next();
        if (out.address() >= limit) {
            return false;
        }
    }
    return true;
}

/* 0x453CA: the runs at `left` and `right` (the first one ends where the second starts) merged to `out`;
   false when the buffer is full */
bool merge_runs(Event left, Event right, Event &out, const unsigned char *limit)
{
    const Event first_end = right;
    std::uint32_t right_at = right.position();
    while (left < first_end) {
        const std::uint32_t left_at = left.position();
        if (right_at < left_at) {
            if (!copy_group(out, right, limit)) { /* 0x453FA */
                return false;
            }
            right_at = right.position();
            continue;
        }
        if (right_at == left_at && right_at >= end_position) {
            return true;
        }
        if (!copy_group(out, left, limit)) {      /* 0x453DE */
            return false;
        }
    }
    while (right_at < end_position) {             /* 0x4540E */
        if (!copy_group(out, right, limit)) {
            return false;
        }
        right_at = right.position();
    }
    return true;
}

struct MergeResult {
    std::uint32_t value;                          /* D0 */
    Event start;                                  /* the list's first event */
};

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): an address in song memory
unsigned char *offset(unsigned char *address, std::ptrdiff_t bytes) { return address + bytes; }

/* FUN_00045374: the list at `first` holds two sorted runs; the second one starts where the positions fall
   (searched from `second`). Sorts the second run, merges both through a buffer behind events_end and copies
   the result back. Without room (or with one run only) it sorts the whole list instead (FUN_000454D4,
   sort_events). */
MergeResult merge_events(Event first, Event second)
{
    const Event start = first_head(first);
    Event right = first_head(second);
    const auto sort_all = [start] { return MergeResult{sort_events(start, 0).value, start}; };
    if (right < start) {
        return sort_all();
    }
    std::uint32_t highest = 0;                    /* FUN_00045330 */
    std::uint32_t list_position = 0;
    for (;;) {
        list_position = right.position();
        if (list_position >= end_position || list_position < highest) {
            break;
        }
        highest = list_position;
        right = right.next_event();
    }
    if (list_position >= end_position) {
        return sort_all();
    }
    static_cast<void>(sort_events(right, 0));
    LOADER_VARS *vars = loader_variables();
    auto *const limit = static_cast<unsigned char *>(static_cast<void *>(vars->mem_limit));
    unsigned char *const events_end = loader_pointer(var::write_pointer);
    if (static_cast<std::uint32_t>(limit - events_end) < merge_minimum) {
        return sort_all();
    }
    unsigned char *const reserve_end = offset(events_end, merge_reserve);
    vars->mem_limit = static_cast<void *>(reserve_end);
    const Event buffer(offset(reserve_end, merge_gap));
    Event out = buffer;
    const bool merged = merge_runs(start, right, out, limit);
    vars->mem_limit = static_cast<void *>(limit);
    if (!merged) {                                /* 0x45360: the buffer is full */
        return sort_all();
    }
    out.set_raw(end_position);                    /* 0x45424: back into the list */
    Event from = buffer;
    Event target = start;
    for (bool more = true; more; more = from.is_continuation() || from.position() < end_position) {
        copy_record(target, from);
        target = target.next();
        from = from.next();
    }
    target.set_raw(end_position);
    return MergeResult{1, start};
}

}  // namespace

/* Direct entry 7 (0x411E0). The Transform dialog passes its settings
   on the stack. The loader compares them with the current decoded event. */
long loader_transform_matches(const void *settings)
{
    const unsigned decoded = loader_uword(loader_var::decoded);
    return transform::matches(settings, {decoded & song::status_mask, decoded & song::channel_mask,
                                         loader_byte(loader_var::decoded_note),
                                         static_cast<unsigned char>(loader_uword(loader_var::decoded_velocity))});
}

long loader_decode_cursor()                       /* direct entry 0 (0x48E9A -> svc 0x1B), registers kept */
{
    decode_cursor_event();
    return 0;
}

/* Both searches skip continuations and pair overlapping notes on the
   same channel. Only the trap service moves and decodes the cursor. */
static Event find_note_release()
{
    Event event = cursor();
    if (!event.valid() || event.ends_list())
        return Event(nullptr);
    const unsigned channel = static_cast<unsigned>(loader_word(var::decoded)) & song::channel_mask;
    const unsigned note_on = song::status_note_on | channel;
    const unsigned note_off = song::status_note_off | channel;
    int open_notes = 1;                           /* (the loader also touches the dongle at 0xFA0000) */
    for (;;) {
        event = event.next_event();
        if (event.position() >= end_position) {
            return Event(nullptr);
        }
        if ((event.data1() & note_mask) != loader_byte(var::decoded_note)) {
            continue;
        }
        const unsigned status = status_and_channel(event);
        if (status == note_on && velocity(event) != 0) {
            open_notes++;
            continue;
        }
        if (status != note_on && status != note_off) {
            continue;
        }
        open_notes--;
        if (open_notes != 0) {
            continue;
        }
        return event;
    }
}

long loader_note_off_position()                   /* entries 3 and 4, 0x45240 and 0x451CC */
{
    const Event found = find_note_release();
    return found.valid() ? static_cast<long>(found.position()) : 0;
}

long svc_1D()                                     /* 0x4524C */
{
    const Event found = find_note_release();
    if (!found.valid())
        return 0;
    set_cursor(found);
    decode_cursor_event();
    return static_cast<long>(found.position());
}

long svc_1E(void *list)                           /* 0x45474: sort a list, the cursor stays on its event */
{
    decode_cursor_event();
    return sort_keeping_cursor(Event(static_cast<unsigned char *>(list)), 0);
}

long svc_23()                                     /* 0x456BA: mark the event at the cursor as deleted */
{
    const Event event = cursor();                 /* FUN_000456C0; svc 0x22 removes such events */
    if (!event.is_continuation()) {
        event.byte(1) = static_cast<unsigned char>(event.byte(1) & song::channel_mask);
        event.byte(0) = deleted_note;
        event.byte(4) = 0;
    }
    return 0;
}

std::uint32_t events_merge(unsigned char *first, unsigned char *second)   /* FUN_00045374 for the recorder */
{
    return merge_events(Event(first), Event(second)).value;
}

long svc_2C(void *first, void *second)            /* 0x454A6: merge the two sorted runs of a list */
{
    decode_cursor_event();
    const MergeResult result =
        merge_events(Event(static_cast<unsigned char *>(first)), Event(static_cast<unsigned char *>(second)));
    if ((result.value & word_mask) == 0) {
        return static_cast<long>(result.value);
    }
    const Event found = find_decoded_event(result.start);
    if (found.valid()) {
        set_cursor(found);
    }
    return 1;
}

long svc_30(void *list)                           /* 0x4544E: sort a list up to a marker, keep off/on pairs */
{
    decode_cursor_event();
    loader_set_bits(var::sort_busy, 1);
    const long result = sort_keeping_cursor(Event(static_cast<unsigned char *>(list)), keep_note_order | stop_at_marker);
    loader_clear_bits(var::sort_busy, 1);
    return result;
}
