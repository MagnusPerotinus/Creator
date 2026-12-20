/* The tempo list, translated from the loader's 68000 code (CREATOR.PRG 0x48530-0x487A0; disassembly
   in Git 97c9a05:creator-work/logs/step47c-asm2.txt).

   Object 5 holds tempo points: a P_USER 1 event (status 0x70, data 1 = 1, data 2 = whole BPM) at a song
   position, followed by a continuation whose first long is the sync position (bit 31 set) and whose last word
   is the exact tempo * 100 - the same 12-byte events the recorder writes (recorder.c, 0x484D6
   write_tempo_event). When the song follows a sync position (sync_state bit 0: SMPTE or MIDI clock counted by
   sync_step, clock.c), passing a point's sync position puts the song on the point's position and plays on at
   its tempo. */
#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

void clock_set_tempo(short tempo);                /* clock.c: 0x49F88 and FUN_00047266 */

namespace {

using song::Event;

constexpr std::uint32_t follow_count = loader_var::follow_count;   /* word: ticks to the next point */
constexpr std::uint32_t correction_divisor = 0x4A108U;                /* word */
constexpr std::uint32_t never = 0x7FFFFFFFU;
constexpr std::uint32_t sync_mask = 0x7FFFFFFFU;                      /* a point's sync position (bit 31 marks the continuation) */
constexpr unsigned tempo_list_object = 5;
constexpr unsigned char run_bit = 1;
constexpr std::uint32_t last_usable_position = 0xFF000U;

Event point_at(std::uint32_t address) { return Event(loader_pointer(address)); }
void set_point(std::uint32_t address, Event event) { set_loader_pointer(address, event.address()); }

/* FUN_0004868C: an event with a sync position after it */
bool is_point(Event event) { return event.position() != song::list_end && event.next().is_continuation(); }
std::uint32_t point_sync(Event event) { return event.next().raw() & sync_mask; }
std::uint16_t point_tempo(Event event) { return event.next().tail(); }       /* tempo * 100 */

Event previous_event(Event event)                 /* FUN_00047C68: back over continuations */
{
    Event before = event.previous();
    while (before.is_continuation())
        before = before.previous();
    return before;
}

void set_next_sync(std::uint32_t sync)
{
    loader_long(loader_var::next_sync) = sync;
    loader_long(loader_var::next_sync_copy) = sync;
}

/* FUN_0004860C: from `point`, the first point whose sync position is at or after `sync`; `next` gets its
   sync position (never past the list), `last` the one before. Returns the song position to go to. */
std::uint32_t find_point(Event &point, std::uint32_t &next, std::uint32_t &last, std::uint32_t sync)
{
    constexpr unsigned short following_modes = 0x2C;
    constexpr unsigned short internal_mode = 0x80;
    std::uint32_t list_position = song::first_bar;
    if (is_point(point)) {
        list_position = point.position();
        next = point_sync(point);
        if (next >= sync) {                       /* before the first point */
            loader_byte(loader_var::before_list) |= 1;
            return list_position;
        }
        for (;;) {
            last = next;
            point = point.next_event();           /* past the continuation */
            list_position = point.position();
            if (list_position >= song::list_end || !point.next().is_continuation())
                break;
            next = point_sync(point);
            if (next >= sync)
                return list_position;
        }
        point = previous_event(point);            /* back to the last point */
        list_position = point.position();
    }
    const auto mode = static_cast<unsigned short>(loader_word(loader_var::sync_mode_word));   /* 0x48666: past the list */
    if ((mode & following_modes) != 0 && (mode & internal_mode) == 0)
        loader_byte(loader_var::run_flags) &= static_cast<unsigned char>(~run_bit);
    next = never;
    return list_position;
}

}  // namespace

/* FUN_00048530: back to the list's first point; returns its position (bar 1 without one) */
std::uint32_t tempo_list_reset()
{
    loader_long(loader_var::last_sync) = 0;
    if (song::base() == nullptr)
        return song::first_bar;
    const Event list = song::object(tempo_list_object).events();   /* FUN_00043E80 */
    set_point(loader_var::point, list);
    set_point(loader_var::list_start, list);
    set_point(loader_var::list_search, list);
    if (is_point(list)) {
        set_next_sync(point_sync(list));
        return list.position();
    }
    set_next_sync(never);
    return song::first_bar;
}

/* FUN_000485DA: while a sync runs, the point for the sync position; returns the position to go to */
std::uint32_t tempo_list_seek(std::uint32_t start)
{
    if ((loader_byte(loader_var::sync_state) & 1) == 0)
        return start;
    Event point = point_at(loader_var::point);    /* (A6 from FUN_00048530 tempo_list_reset: the list's start) */
    if (!point.valid())
        return start;
    std::uint32_t next = loader_long(loader_var::next_sync);
    std::uint32_t last = loader_long(loader_var::last_sync);
    const std::uint32_t position = find_point(point, next, last, loader_long(loader_var::sync_position));
    loader_long(loader_var::last_sync) = last;
    set_next_sync(next);
    set_point(loader_var::point, point);
    return position;
}

/* FUN_0004859A: a sync jumped (sync_state bit 1, play routine): the song goes to the matching point */
void tempo_list_locate()
{
    constexpr unsigned char relocate = 1;
    constexpr unsigned char reset_slots_keep_tempo_list = 0x10 | 2;   /* locate (bit 1); bit 4: slots_reset keeps
                                                                        the tempo list (track_slots.c) */
    loader_word(follow_count) = 0;
    const std::uint32_t position = tempo_list_seek(tempo_list_reset());
    if (loader_byte(loader_var::relocate_flags) != 0 || position >= song::take_end)
        return;
    loader_byte(loader_var::before_list) |= 1;
    loader_byte(loader_var::relocate_flags) |= relocate;
    loader_long(loader_var::song_position) = position;
    loader_byte(loader_var::relocate_flags) |= reset_slots_keep_tempo_list;
}

/* FUN_000486DA: the sync passed the next point: the song stands on its position, its tempo plays until
   the point after it */
void tempo_list_pass()
{
    constexpr unsigned phase_step_divisor = 0x200;
    constexpr unsigned lowest_phase_step = 0x1000;
    constexpr unsigned word_mask = 0xFFFF;
    loader_byte(loader_var::before_list) &= static_cast<unsigned char>(~1U);
    const Event passed = point_at(loader_var::point);
    if (!passed.valid())
        return;
    loader_long(loader_var::last_sync) = loader_long(loader_var::next_sync);
    const std::uint32_t list_position = passed.position();
    const Event point = passed.next_event();      /* FUN_00047C5E: the next point */
    set_point(loader_var::point, point);
    set_next_sync(point_sync(point));
    if (!is_point(point)) {
        set_next_sync(never);
        loader_word(follow_count) = static_cast<short>(song::first_bar);   /* (0x48798: the word 0x1E00) */
        return;
    }
    loader_long(loader_var::song_position) = list_position;
    loader_word(follow_count) = static_cast<short>(point.position() - list_position);
    clock_set_tempo(static_cast<short>(point.previous().tail()));   /* the passed point's exact tempo */
    if ((loader_byte(loader_var::step_scale_on) & 1) != 0) {
        const short scale = loader_word(loader_var::step_scale);
        if (scale >= 0) {
            unsigned step = static_cast<unsigned>(static_cast<unsigned short>(scale)) *
                            static_cast<unsigned short>(loader_word(loader_var::phase_step)) / phase_step_divisor;
            if ((step & word_mask) <= lowest_phase_step)
                step = lowest_phase_step;
            loader_word(loader_var::phase_step) = static_cast<short>(step);
        }
    }
    loader_word(loader_var::phase_step_copy) = loader_word(loader_var::phase_step);
    loader_byte(loader_var::tempo_bpm_byte) = static_cast<unsigned char>(point.previous().previous().data2());
}

/* FUN_00046446 (from the play routine every 0x46 passes with step_scale_on bit 0): the song position worked
   out again from the sync position since the last point: last point's position + (sync - its sync) * tempo /
   the divisor / 2 */
void tempo_list_correct()
{
    constexpr std::uint32_t word_limit = 0xFFFF;
    const Event point = point_at(loader_var::point);
    if (!point.valid() || point == point_at(loader_var::list_start))
        return;
    const Event before = point.previous().previous();   /* the point before: 12 bytes back */
    std::uint32_t list_position = before.position();
    if (list_position >= last_usable_position)
        return;
    const auto since = static_cast<std::int32_t>(loader_long(loader_var::sync_position) - point_sync(before));
    if (since < 0)
        return;
    const auto divisor = static_cast<unsigned short>(loader_word(correction_divisor));
    if (divisor == 0)
        return;                                   /* (divu by 0 would trap) */
    const std::uint32_t product = static_cast<std::uint32_t>(static_cast<unsigned short>(since)) * point_tempo(point);
    std::uint32_t quotient = product / divisor;
    if (quotient > word_limit)                    /* divu.w overflow: the register keeps the product */
        quotient = product;
    const auto step = static_cast<std::int32_t>(static_cast<short>(quotient & word_limit));   /* ext.l */
    list_position += static_cast<std::uint32_t>(step) >> 1;  /* lsr.l #1 */
    if (list_position >= last_usable_position)
        return;
    loader_long(loader_var::song_position) = list_position;
    loader_word(follow_count) = 0;
}

void tempo_list_follow()                          /* FUN_000486CE: from the MIDI clock (clock.c) */
{
    if (loader_long(loader_var::next_sync) <= loader_long(loader_var::sync_position))
        tempo_list_pass();
}
