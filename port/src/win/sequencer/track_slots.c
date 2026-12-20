/* The loader's track slots: the events of the song go out from here, translated from the loader's
   68000 code (CREATOR.PRG; addresses in the comments, disassembly in Git 97c9a05:creator-work/logs/step45b-asm*.txt).

   The play routine keeps 68 slots (0x00-0x43), each playing one object's event list:
     slot 0        the arrange list (object 3) in arrange mode, else object 0
     slots 1-64    the tracks of the patterns: 16 per arrange column a-d (pattern p = objects (p+1)*16 ..)
     slots 0x41-42 more objects (set by the program; played like slot 0)
     slot 0x43     object 1, the record buffer: MIDI thru and recording
   Per slot (longs at): slot_time next event time, slot_event event pointer, slot_object object number,
   slot_offset position offset (the object's delay + the offset of its arrange column). Every tick the slots
   whose time has come send their events (FUN_0004779C, play_due_slots); an arrange event loads a pattern's 16
   tracks into its column's slots (0x46A38, load_column), a loop event starts the object again (0x469D0,
   loop_event).

   The event and object header layouts are in include/song_format.hpp.

   Special events, control messages and live Transform rules are in the adjacent sequencer files. */
#include <algorithm>
#include <array>
#include <cstdlib>

#include "creator.h"
#include "loader_addresses.hpp"
#include "slot_events.hpp"
#include "track_parameters.hpp"
#include "song_format.hpp"
#include "stubs.h"

void loader_send_byte(unsigned char byte);        /* loader_midi.c: FUN_00041B06 */
void loader_set_track_port(unsigned short port_bits, unsigned short track);   /* FUN_00047C8E */
void loader_send_status(unsigned char status, unsigned char port_channel);   /* loader_midi.c: FUN_000419A0 */
std::uint32_t tempo_list_reset();                 /* tempo_list.c: FUN_00048530 */
std::uint32_t tempo_list_seek(std::uint32_t position);   /* tempo_list.c: FUN_000485DA */
std::uint32_t events_merge(unsigned char *first, unsigned char *second);   /* event_cursor.c: FUN_00045374 */
int record_state();                               /* recorder.c: FUN_000465F8 */

namespace {

using song::Event;
using song::ObjectHeader;
using slot_midi::clear_running_status;
using slot_midi::never;
using slot_midi::write_position;
using slot_midi::write_position_below_limit;

constexpr int slot_count = 0x44;
constexpr int record_slot = 0x43;
constexpr int take_slot = 0x42;                   /* plays the takes recorded before */
constexpr int first_track_slot = 1;
constexpr int last_track_slot = 0x40;
constexpr int tracks_per_column = 16;
constexpr int column_count = 4;
constexpr int column_mask = column_count - 1;
constexpr int track_mask = tracks_per_column - 1;
constexpr std::uint32_t last_position = 0xFFFF0U; /* the play position stops here */
constexpr int chase_entries = 0x60;               /* program/volume tables: 6 ports * 16 channels */
constexpr unsigned char sent_bit = 0x80;          /* chase tables: the value was sent */
constexpr unsigned char run_bit = 1;              /* run_flags bit 0: the song runs */
constexpr unsigned char keep_bit = 8;             /* relocate_flags bit 3: keep the play position */
constexpr unsigned char tempo_list_kept_bit = 0x10;   /* relocate_flags bit 4 */
constexpr int sysex_running = 6;                  /* last_length while a SysEx message still comes in */
constexpr unsigned char controller_volume = 7;
constexpr unsigned char midi_program = 0xC0;
constexpr unsigned char midi_controller = 0xB0;

/* song header offsets */
constexpr std::size_t no_transpose_table = 0x42;  /* words per port: channels the column transpose leaves alone */
constexpr std::size_t arrange_mode_offset = 0x324;

struct SoundingNote {
    unsigned char port_bits = 0;
    unsigned char channel = 0;
    unsigned char note = 0;

    // 0x44D72: a slot's bitmap rotates the pitch by 16 per channel.
    unsigned bitmap_index() const { return (note + 16U * channel) & 0x7FU; }
};

/* ---- notes still sounding, per slot ----
   The loader keeps per slot a bit table of the notes it switched on (0x44DBC/0x44DA2, tables behind
   0x4A168 + 0x440) and sends their note-offs when a slot gets another object (0x44BF6, via 0x44C5E). Here a
   short list per slot does the same job: a note-on adds, its note-off removes; notes_off sends the
   note-offs of whatever is left. */
struct SoundingList {
    static constexpr std::size_t limit = 32;
    std::array<SoundingNote, limit> notes{};
    std::size_t count = 0;
};

struct PreviewNote {
    unsigned char port_bits = 0;
    unsigned char status = 0;
    unsigned char note = 0;
};

struct PreviewList {
    static constexpr std::size_t limit = 16;
    std::array<PreviewNote, limit> notes{};
    std::size_t count = 0;
};

struct SlotState {
    bool ready = false;                           /* the slots point into song memory (after the first reset) */
    bool chasing = false;                         /* the slots catch up after a locate: note programs/volumes */
    std::array<SoundingList, slot_count> sounding{};
    PreviewList preview;                          /* the notes the editor's preview sounds (0x461DC) */
    int last_note = -1;                           /* the last note number send_event sent */
};

SlotState &state()
{
    static SlotState slots;
    return slots;
}

SoundingList &sounding(int slot) { return state().sounding.at(static_cast<std::size_t>(slot)); }

/* ---- the slot tables in loader memory ---- */

be<std::uint32_t> &slot_long(std::uint32_t table, int index) { return loader_long(table + 4 * static_cast<std::uint32_t>(index)); }
be<std::int16_t> &column_word(std::uint32_t table, int column) { return loader_word(table + 4 * static_cast<std::uint32_t>(column)); }
Event slot_events(int slot) { return Event(loader_pointer(loader_var::slot_event + 4 * static_cast<std::uint32_t>(slot))); }
void set_slot_events(int slot, Event events)
{
    set_loader_pointer(loader_var::slot_event + 4 * static_cast<std::uint32_t>(slot), events.address());
}
ObjectHeader slot_object(int slot) { return song::object(slot_long(loader_var::slot_object, slot)); }
int column_of_slot(int slot) { return ((slot - 1) >> 4) & column_mask; }
bool song_ready() { return song::base() != nullptr; }

/* FUN_00046D3C: the slot's time from the position of its next event */
void set_slot_time(int slot, std::uint32_t position)
{
    slot_long(loader_var::slot_time, slot) = position >= song::list_end ? never : position + slot_long(loader_var::slot_offset, slot);
}

/* the events an object plays: its own, or (a ghost) those of the object it copies */
Event object_events(ObjectHeader header)
{
    const unsigned ghost = header.ghost_of();
    if (ghost == 0)
        return header.events();
    const ObjectHeader original = song::object(ghost);
    if (original.address() == loader_pointer(loader_var::object_0_address))
        return song::object(1).events();          /* (of object 0: the record buffer, list 0x4A1EC/0x4A97A) */
    return original.events();
}

/* FUN_000468CA: slot plays `object` from its start; returns the time of its first event */
std::uint32_t set_slot_object(int slot, unsigned object)
{
    slot_long(loader_var::slot_object, slot) = object;
    const ObjectHeader header = song::object(object);
    auto offset = static_cast<std::uint32_t>(header.delay());
    if (slot < take_slot && slot > 0)
        offset += slot_long(loader_var::column_offset, column_of_slot(slot));
    slot_long(loader_var::slot_offset, slot) = offset;
    const Event events = object_events(header);
    set_slot_events(slot, events);
    const std::uint32_t first = events.position();
    if (first >= song::list_end) {
        slot_long(loader_var::slot_time, slot) = song::list_end;
        return song::list_end;
    }
    slot_long(loader_var::slot_time, slot) = first + offset;
    return first + offset;
}

/* ---- chase (0x46C1E with 0x49154/0x49198, then FUN_000491CE, chase_send): while the slots catch up after a locate,
   the last program and volume (controller 7) per port and channel are noted (bit 7 clear = still to send)
   and sent once the slots stand at the play position, as the song had set them there ---- */

int event_channel(ObjectHeader header, Event event)
{
    const int channel = header.track_channel();
    return channel != 0 ? channel - 1 : static_cast<int>(event.channel());
}

void chase_event(int slot, ObjectHeader header, Event event)
{
    if (event.status() == song::status_pseudo) {
        if (!header.muted())
            slot_midi::chase_user_data(slot, header, event);
        return;
    }
    if (event.status() == song::status_marker || event.status() == song::status_hardware) {
        slot_midi::chase_control(event);
        return;
    }
    const bool program = event.status() == song::status_program;
    const bool volume = event.status() == song::status_controller && event.data1() == controller_volume;
    if (!program && !volume)
        return;
    if (header.muted() || header.filters(program ? song::filter_programs : song::filter_controllers))
        return;
    const unsigned index = header.port_index() | static_cast<unsigned>(event_channel(header, event));
    if (index >= chase_entries)
        return;
    if (program)
        loader_byte(loader_var::program_table + index) = event.data1() & song::data_mask;
    else
        loader_byte(loader_var::volume_table + index) = static_cast<unsigned char>(event.data2() & song::data_mask);
}

void chase_send()                                 /* 0x491CE */
{
    const bool keep = (loader_byte(loader_var::relocate_flags) & keep_bit) != 0;
    slot_midi::send_chased_user_data(keep);
    clear_running_status();
    for (int index = chase_entries - 1; index >= 0; index--) {
        const auto entry = static_cast<std::uint32_t>(index);
        const unsigned char program = loader_byte(loader_var::program_table + entry);
        if ((program & sent_bit) == 0) {
            if ((loader_byte(loader_var::program_chase_on) & 1) != 0 && !keep) {
                loader_send_status(midi_program, static_cast<unsigned char>(index));
                loader_send_byte(program);
            }
            loader_byte(loader_var::program_table + entry) |= sent_bit;
        }
        const unsigned char volume = loader_byte(loader_var::volume_table + entry);
        if ((volume & sent_bit) == 0) {
            if ((loader_byte(loader_var::volume_chase_on) & 1) != 0 && !keep) {
                loader_send_status(midi_controller, static_cast<unsigned char>(index));
                loader_send_byte(controller_volume);
                loader_send_byte(volume);
            }
            loader_byte(loader_var::volume_table + entry) |= sent_bit;
        }
    }
    if (loader_has_bits(loader_var::control_chase_on, 1))
        slot_midi::send_chased_controls(keep);
}

/* a loop event: status 0x40, data 1 = 0, sub-type 0 */
bool is_loop_event(Event event)
{
    return event.data1() == 0 && event.status() == song::status_marker && event.channel() < 2;
}

/* FUN_00046BA4 / FUN_00046BC0: the first event at or after `target` (a position inside the object); with the
   object's loop on, loop events fold the target back by the loop length. Returns the length the target was
   folded by; `found` gets the event's position. */
std::uint32_t seek(int slot, Event &event, ObjectHeader header, std::uint32_t target, std::uint32_t &found)
{
    constexpr int guard_limit = 1000000;
    const Event start = event;
    std::uint32_t wanted = target;
    for (int guard = 0; guard < guard_limit; guard++) {
        if (event.is_continuation()) {
            event = event.next();
            continue;
        }
        const std::uint32_t position = event.position();
        if (position >= wanted)
            break;
        if (header.loop() != 0 && is_loop_event(event) && event.sub_status() == 0 && position > song::first_bar) {
            const std::uint32_t length = position - song::first_bar;
            while (position < wanted)
                wanted -= length;
            event = start;
            continue;
        }
        if (state().chasing)
            chase_event(slot, header, event);
        event = event.next();
    }
    found = event.position();
    return target - wanted;
}

/* ---- sounding notes ---- */

void note_started(int slot, unsigned char port_bits, int channel, int note)
{
    SoundingList &list = sounding(slot);
    if (list.count < SoundingList::limit)
        list.notes.at(list.count++) = { port_bits, static_cast<unsigned char>(channel), static_cast<unsigned char>(note) };
}

void note_ended(int slot, int channel, int note)
{
    SoundingList &list = sounding(slot);
    for (std::size_t index = 0; index < list.count; index++) {
        if (list.notes.at(index).channel == channel && list.notes.at(index).note == note) {
            list.notes.at(index) = list.notes.at(--list.count);
            return;
        }
    }
}

void notes_off(int slot)
{
    SoundingList &list = sounding(slot);
    // 0x44C70 and 0x44C8A scan the bytes and their bits from high to low.
    std::sort(list.notes.begin(), list.notes.begin() + static_cast<std::ptrdiff_t>(list.count),
              [](const SoundingNote &a, const SoundingNote &b) { return a.bitmap_index() > b.bitmap_index(); });
    for (std::size_t index = 0; index < list.count; index++) {
        const SoundingNote &note = list.notes.at(index);
        loader_set_track_port(note.port_bits, static_cast<unsigned short>(slot));
        clear_running_status();
        /* 0x44D32 releases a held note with a zero-velocity Note On.
           A Note Off read from a song keeps its own velocity in send_note. */
        loader_send_byte(static_cast<unsigned char>(song::status_note_on | note.channel));
        loader_send_byte(note.note);
        loader_send_byte(0);
    }
    list.count = 0;
    clear_running_status();
}

/* ---- arrange and loop events ---- */

/* 0x46A38: an arrange event loads pattern (data 1) into its column's 16 slots, with the column's offset,
   transpose (velocity byte - 0x3F) and muted tracks (from its continuation) */
void load_column(int slot, Event event, int column, unsigned pattern, int transpose)
{
    constexpr unsigned short mutes_mask = 0x7F7F;      /* the continuation's tail; bits 7 and 15 from its byte 0 */
    constexpr unsigned short mute_track_8 = 0x80;
    constexpr unsigned short mute_track_16 = 0x8000;
    constexpr unsigned last_object = 0x640;           /* the last pattern's first track (0x640-0x64F) */
    constexpr unsigned last_object_32 = 0x630;        /* the same for 32 tracks (two patterns' objects) */
    constexpr short error_object_number = 0x16;       /* status_word: the pattern number was too big */
    constexpr unsigned object_mask = 0xFFF;
    constexpr int last_column_start_32 = 0x21;        /* column c's first slot is 16c + 1: 32 tracks fit from 0x21 */
    clear_running_status();
    ++loader_word(loader_var::arrange_depth);
    if (pattern == 0)                             /* pattern 0: the end of the song */
        loader_byte(loader_var::run_flags) &= static_cast<unsigned char>(~run_bit);
    const Event extra = event.next();             /* a continuation: the pattern starts in its middle */
    std::uint32_t position = event.position();
    std::uint32_t start = song::first_bar;
    unsigned short mutes = 0;
    if (extra.is_continuation()) {
        start = extra.position();
        mutes = extra.tail() & mutes_mask;
        if ((extra.byte(0) & 1) != 0)
            mutes |= mute_track_8;
        if ((extra.byte(0) & 2) != 0)
            mutes |= mute_track_16;
    } else {
        position += slot_long(loader_var::slot_offset, slot);
    }
    slot_long(loader_var::column_offset, column) = position - start;
    set_loader_pointer(loader_var::active_column, &slot_long(loader_var::column_offset, column));
    column_word(loader_var::column_transpose, column) = static_cast<short>(transpose + loader_word(loader_var::transpose_base));
    column_word(loader_var::column_mutes, column) = static_cast<short>(mutes);
    const int first = column * tracks_per_column + 1;
    int end = first + tracks_per_column;
    unsigned object = ((pattern + 1) << 4) & object_mask;
    if (object > last_object) {
        object = last_object;
        loader_word(loader_var::status_word) = error_object_number;
    }
    if (loader_word(loader_var::thirty_two) != 0 && object <= last_object_32 && first <= last_column_start_32) {
        end += tracks_per_column;
        slot_long(loader_var::column_offset, column + 1) = slot_long(loader_var::column_offset, column);
        slot_long(loader_var::column_transpose, column + 1) = slot_long(loader_var::column_transpose, column);
    }
    for (int slot_index = first; slot_index < end && slot_index <= last_track_slot; slot_index++, object++) {
        notes_off(slot_index);                             /* 0x44BF6: the old pattern's notes end */
        const std::uint32_t time = set_slot_object(slot_index, object);
        const std::uint32_t now = loader_long(loader_var::play_position);
        if (time < now) {                         /* started in the past: the first event from now */
            Event pointer = slot_events(slot_index);
            std::uint32_t found = 0;
            const std::uint32_t folded = seek(slot_index, pointer, song::object(object),
                                              now - slot_long(loader_var::slot_offset, slot_index), found);
            slot_long(loader_var::slot_offset, slot_index) = slot_long(loader_var::slot_offset, slot_index) + folded;
            set_slot_events(slot_index, pointer);
            set_slot_time(slot_index, found);
        }
    }
    loader_byte(loader_var::ghost_request) |= 1;
    --loader_word(loader_var::arrange_depth);
    loader_word(loader_var::slots_changed) = 1;
}

void arrange_event(int slot, Event event)
{
    constexpr int transpose_centre = 0x3F;
    const int column = static_cast<int>(event.channel()) & column_mask;
    load_column(slot, event, column, event.data1(), event.data2() - transpose_centre);
}

/* 0x469D0: a loop event starts the object again, the offset moves on by the loop length */
void loop_event(int slot, Event &event)
{
    constexpr std::uint32_t before_first_bar = 0x1DF0;   /* 0x10 ticks before bar 1 (0x1E00) */
    const std::uint32_t length = event.position() - song::first_bar;
    notes_off(slot);                               /* 0x469D2 ends the old notes before looping */
    slot_long(loader_var::slot_offset, slot) = slot_long(loader_var::slot_offset, slot) + length;
    const ObjectHeader header = slot_object(slot);
    Event pointer = object_events(header);
    std::uint32_t found = 0;
    seek(slot, pointer, header, before_first_bar, found);
    event = pointer.previous();                   /* the caller steps to the next event */
}

/* 0x448CE: subtype 1 can restart the list at its existing offset.
   Subtype 15 runs the 0x44900 scan. Each empty object cancels one
   non-empty object, without letting the count drop below zero. */
void notation_event(int slot, Event &event)
{
    constexpr unsigned restart = 0x7E;
    constexpr unsigned scan = 15;
    constexpr unsigned object_count = 0x650;
    if (event.channel() == 1 && event.data1() == restart) {
        event = object_events(slot_object(slot)).previous();
    } else if (event.channel() == scan) {
        if (event.data2() == 0) {
            event.byte(0) = 0;
            event.byte(4) = 0;
            return;
        }
        const auto empty = be_read32(song::at(song::object_table_offset));
        short count = 0;
        for (unsigned index = 0; index < object_count; ++index) {
            if (be_read32(song::at(song::object_table_offset + 4 * index)) != empty)
                ++count;
            else if (count > 0)
                --count;
        }
        loader_word(loader_var::notation_count) = count;
    }
}

/* ---- sending one event (FUN_00044996, send_event) ---- */

/* FUN_00044606 (slots other than 0x43): the status byte with the track's or the event's channel; false when
   the track's channel filter leaves the event out */
bool status_out(unsigned status, ObjectHeader header, Event event, int &channel)
{
    channel = header.track_channel();
    if (channel == 0) {
        channel = static_cast<int>(event.channel());
    } else {
        channel--;
        if (header.channel_filter() && static_cast<int>(event.channel()) != channel)
            return false;                         /* channel filter: only the track's channel */
    }
    const auto byte = static_cast<unsigned char>(status | static_cast<unsigned>(channel));
    if (byte != loader_byte(loader_var::running_status)) {    /* 0x4473E */
        loader_byte(loader_var::running_status) = byte;
        loader_send_byte(byte);
    }
    return true;
}

bool trace_notes()                                /* CREATOR_TRACE_NOTES=1: which slot and object play a note */
{
    static const bool wanted = std::getenv("CREATOR_TRACE_NOTES") != nullptr;   // NOLINT(concurrency-mt-unsafe): read once
    return wanted;
}

/* 0x44A9E / 0x44AA2: note on and note off */
void send_note(int slot, ObjectHeader header, Event event, short column_transpose)
{
    constexpr unsigned char deleted_note = 0x7F;
    const unsigned char data1 = event.data1();
    const int data2 = event.data2();
    const int velocity = event.status() == song::status_note_on ? data2 : 0;
    if (header.filters(song::filter_notes) || data1 == 0 || data1 == deleted_note || track::outside_note_range(header, data1))
        return;
    int channel = 0;
    if (!status_out(event.status(), header, event, channel))   /* note off: 0x80, release velocity */
        return;
    int note = track::transposed(data1, header.transpose(), header.transpose_byte());
    const auto untouched = static_cast<unsigned short>(loader_word(loader_var::no_transpose));
    if (column_transpose != 0 && ((untouched >> static_cast<unsigned>(channel)) & 1U) == 0)
        note = track::transposed(note, column_transpose, static_cast<unsigned char>(column_transpose));
    loader_send_byte(static_cast<unsigned char>(note));
    state().last_note = note;
    if (velocity == 0) {                          /* 0x44B62 */
        loader_send_byte(static_cast<unsigned char>(data2));
        note_ended(slot, channel, note);
        return;
    }
    note_started(slot, header.port_channel(), channel, note);
    if (trace_notes())
        log_note("NOTE {:02X} ch {} slot 0x{:02X} object {} position 0x{:05X}", note, channel, slot,
                 slot_long(loader_var::slot_object, slot).get(), event.position());
    const int sent = track::track_velocity(header, velocity);
    loader_send_byte(static_cast<unsigned char>(sent));
    loader_word(loader_var::slot_velocity + 2 * static_cast<std::uint32_t>(slot)) = static_cast<short>(sent);
}

void send_event(int slot, ObjectHeader header, Event &event, short column_transpose)
{
    constexpr short error_continuation = 6;
    constexpr short error_not_an_event = 7;
    const unsigned char data1 = event.data1();
    if (event.is_continuation()) {                /* 0x44968 */
        loader_word(loader_var::status_word) = error_continuation;
        return;
    }
    const auto data2 = static_cast<unsigned char>(event.data2());
    int channel = 0;
    switch (event.status()) {
    case song::status_arrange:
        arrange_event(slot, event);
        return;
    case song::status_marker:                     /* 0x4159A: control index zero is the loop marker */
        if (is_loop_event(event)) {
            loop_event(slot, event);
            return;
        }
        [[fallthrough]];
    case song::status_hardware:
        slot_midi::control_event(event, slot == record_slot);
        return;
    case song::status_note_off:
    case song::status_note_on:
        send_note(slot, header, event, column_transpose);
        return;
    case song::status_poly_pressure: {            /* 0x44A52 */
        if (header.filters(song::filter_poly_pressure) || track::outside_note_range(header, data1))
            return;
        if (!status_out(song::status_poly_pressure, header, event, channel))
            return;
        int note = track::transposed(data1, header.transpose(), header.transpose_byte());
        note = track::transposed(note, column_transpose, static_cast<unsigned char>(column_transpose));
        loader_send_byte(static_cast<unsigned char>(note));
        loader_send_byte(data2);
        return;
    }
    case song::status_controller:                 /* 0x449F6 */
        if (header.filters(song::filter_controllers) || !status_out(song::status_controller, header, event, channel))
            return;
        loader_send_byte(data1);
        loader_send_byte(data2);
        if (data1 == controller_volume)           /* the last volume per port/channel */
            loader_byte(loader_var::volume_table + (header.port_index() | static_cast<unsigned>(channel))) =
                static_cast<unsigned char>(data2 | sent_bit);
        return;
    case song::status_program:                    /* 0x4476E */
        if (header.filters(song::filter_programs))
            return;
        clear_running_status();
        if (!status_out(song::status_program, header, event, channel))
            return;
        loader_send_byte(data1);
        loader_byte(loader_var::program_table + (header.port_index() | static_cast<unsigned>(channel))) =
            static_cast<unsigned char>(data1 | sent_bit);
        return;
    case song::status_pressure:                   /* 0x447AA: channel pressure */
        if (header.filters(song::filter_pressure) || !status_out(song::status_pressure, header, event, channel))
            return;
        loader_send_byte(data1);
        return;
    case song::status_bend:                       /* 0x44A36: pitch bend */
        if (header.filters(song::filter_bend) || !status_out(song::status_bend, header, event, channel))
            return;
        loader_send_byte(data1);
        loader_send_byte(data2);
        return;
    case song::status_sysex:                      /* 0x447BC */
        if (!header.filters(song::filter_sysex))
            slot_midi::send_sysex(event);
        return;
    case song::status_pseudo:                     /* 0x4421E: Pseudo event P_USER (data 1 = its number) */
        slot_midi::pseudo_event(slot, header, event);
        return;
    case song::status_notation:
        notation_event(slot, event);
        return;
    default:                                      /* 0x10, 0x20, 0x50 (0x44972): not an event type */
        loader_word(loader_var::status_word) = error_not_an_event;
        return;
    }
}

struct Playback {
    ObjectHeader header;
    short transpose;
    bool muted;
};

Playback prepare_slot(int slot)
{
    constexpr unsigned port_bits = 0xE0;
    short column_transpose = 0;
    bool muted = false;
    if (slot >= first_track_slot && slot <= last_track_slot) {   /* a pattern track: column mutes, solo */
        const int index = slot - loader_word(loader_var::record_base);
        const int track = index & track_mask;
        const int column = (index >> 4) & column_mask;
        const auto mutes = static_cast<unsigned short>(column_word(loader_var::column_mutes, column));
        if (((mutes >> static_cast<unsigned>(track)) & 1U) != 0 ||
            loader_word(loader_var::column_off + 2 * static_cast<std::uint32_t>(column)) != 0)
            muted = true;
        column_transpose = column_word(loader_var::column_transpose, column);
        const short solo = loader_word(loader_var::solo_slot);    /* (compared with the slot number * 4) */
        if (solo != 0 && solo != slot * 4)
            muted = true;
    }
    const ObjectHeader header = slot_object(slot);
    if (header.muted())
        muted = true;
    loader_set_track_port(header.port_channel(), static_cast<unsigned short>(slot));
    loader_word(loader_var::no_transpose) =
        static_cast<short>(be_read16(song::at(no_transpose_table + ((header.port_channel() & port_bits) >> 3))));
    return {header, column_transpose, muted};
}

/* FUN_00047AA2 / FUN_00047A84 (0x47AFE): the slot's events that are due; `silent` only follows arrange and
   loop events (catching up after a locate) */
void play_slot_events(int slot, bool silent)
{
    constexpr int guard_limit = 10000;
    auto playback = prepare_slot(slot);
    Event event = slot_events(slot);
    const std::uint32_t now = loader_long(loader_var::play_position);
    for (int guard = 0; guard < guard_limit; guard++) {
        const unsigned status = event.status();
        const bool marker = is_loop_event(event);    /* 0x47C1C: a muted slot still follows loops */
        if (!silent && !playback.muted) {
            send_event(slot, playback.header, event, playback.transpose);
            /* A pattern command can replace its own slot before the next event. */
            if (status == song::status_pseudo && slot_object(slot).address() != playback.header.address())
                playback = prepare_slot(slot);
        } else if (silent && state().chasing && status != song::status_arrange && !marker) {
            chase_event(slot, playback.header, event);
        } else if (status == song::status_arrange) {
            arrange_event(slot, event);
        } else if (marker) {
            loop_event(slot, event);
        }
        event = event.next_event();
        set_slot_events(slot, event);
        set_slot_time(slot, event.position());
        const std::uint32_t time = slot_long(loader_var::slot_time, slot);
        if (silent ? time >= now : time > now)    /* catching up stops before the play position */
            break;
        // 0x47C4E skips just one event. A later track may unmute this
        // slot before the next tick, even halfway through a chord.
        if (!silent && playback.muted)
            break;
        // 0x47BD6-0x47C06: with Play Algorithm on, only arrange commands,
        // P_USER and nonzero-velocity Note Ons can follow on the same tick.
        // Leave the next event due so later slots play before we resume it.
        if (!silent && loader_word(loader_var::play_algorithm) != 0) {
            const unsigned next = event.status();
            if (next != song::status_arrange && next != song::status_pseudo &&
                !(next == song::status_note_on && event.data2() != 0))
                break;
        }
    }
}

/* ---- the record slot 0x43: MIDI thru ----

   The receive routines (recorder.c) write what comes in at the record write pointer; slot 0x43 points at
   the next of those events and is due at once (time 0) while one is there, so the next tick sends it out
   with the record track's settings (object 1's header: port, channel, transpose ...). That is Creator's
   MIDI thru. While recording but not punched in, the events are marked deleted after they were sent. */

std::uint32_t slot_due_now(int slot)              /* FUN_000476F4: time 0 while an event waits */
{
    const std::uint32_t list_position = slot_events(slot).position();
    const std::uint32_t time = list_position < song::list_end ? 0 : list_position;
    slot_long(loader_var::slot_time, slot) = time;
    return time;
}

std::uint32_t record_slot_times()                 /* FUN_000476CA: returns slot 0x43's time */
{
    constexpr std::uint32_t ghost_list_length = 16;
    for (std::uint32_t list_position = loader_var::ghost_slots; loader_byte(list_position) != 0
         && list_position < loader_var::ghost_slots + ghost_list_length; list_position++) {
        const int slot = loader_byte(list_position);
        if (slot >= slot_count)
            break;
        if ((loader_byte(loader_var::run_flags) & run_bit) != 0)   /* running: a ghost plays at the event's position */
            set_slot_time(slot, slot_events(slot).position());
        else
            slot_due_now(slot);
    }
    return slot_due_now(record_slot);
}

void record_events_arrived()                      /* FUN_0004771C: a message was written */
{
    if (loader_word(loader_var::last_length) == sysex_running)   /* (a SysEx message is still coming) */
        return;
    loader_word(loader_var::last_length) = 0;
    loader_long(loader_var::next_due) = 0;
    record_slot_times();
}

void play_record_slot()                           /* FUN_000479E2 */
{
    constexpr int guard_limit = 10000;
    constexpr unsigned char input_port_bits = 0xF0;  /* byte 5 of a received event: its input port */
    const ObjectHeader header = song::object(1);
    loader_set_track_port(header.port_channel(), record_slot);
    Event event = slot_events(record_slot);
    const std::uint32_t now = loader_long(loader_var::play_position);
    for (int guard = 0; guard < guard_limit; guard++) {
        const Event played = event;
        /* (0x47A0E calls the hook 0x4A294 for each event - the program's, not set up in the port) */
        const unsigned char from_port = event.flags() & input_port_bits;   /* FUN_00041096: the input port's flag goes */
        event.flags() &= static_cast<unsigned char>(song::channel_mask);
        if (from_port != input_port_bits) {       /* (0xF0 = marked: not sent again) */
            if (from_port != 0)
                slot_midi::transform_input(event, from_port >> 4);
            if (!event.ends_list())
                send_event(record_slot, header, event, 0);   /* FUN_00044996 */
        }
        event = event.next_event();               /* FUN_00047C5E */
        set_slot_events(record_slot, event);
        if (loader_word(loader_var::recording) != 0 && loader_word(loader_var::punched_in) == 0) {
            slot_midi::mark_deleted(played);
        }
        if (loader_word(loader_var::last_length) == sysex_running) {   /* the rest of a SysEx message is still coming */
            slot_long(loader_var::slot_time, record_slot) = never;
            return;
        }
        if (record_slot_times() > now)
            return;
    }
}

/* FUN_00044BCC: the preview's notes off */
void preview_stop()
{
    PreviewList &preview = state().preview;
    for (std::size_t index = 0; index < preview.count; index++) {
        const PreviewNote &note = preview.notes.at(index);
        loader_set_track_port(note.port_bits, record_slot);
        loader_send_byte(note.status);
        loader_send_byte(note.note);
        loader_send_byte(0);
    }
    preview.count = 0;
    clear_running_status();
}

}  // namespace

/* 0x40A64 sends one event or a continuation from the request buffer.
   Return true only if the caller must wait for more SysEx data. */
bool slots_send_request(int request)
{
    constexpr int end_after_data = 7;
    constexpr int end_only = 8;
    constexpr unsigned char end_sysex = 0xF7;
    const auto header = song::object(1);
    clear_running_status();
    loader_set_track_port(header.port_channel(), record_slot);
    if (request != end_only) {
        Event event(loader_address(loader_var::request_event));
        if (!event.is_continuation()) {
            const bool wait_for_reply = event.status() == song::status_sysex;
            send_event(0, header, event, 0);
            return wait_for_reply;
        }
        slot_midi::send_extension(event);
        if (request != end_after_data)
            return true;
    }
    loader_send_byte(end_sysex);
    return false;
}

/* 0x46A24 and 0x44428. P_USER switches a column without transposing it.
   If the current slot was replaced, continue at the new list's first event. */
void slot_midi::select_pattern_for_column(int slot, Event &event, int column, unsigned pattern)
{
    constexpr unsigned depth_limit = 3;
    constexpr short error_nested_pattern = 0x24;
    if (loader_uword(loader_var::arrange_depth) >= depth_limit) {
        loader_word(loader_var::status_word) = error_nested_pattern;
        return;
    }
    load_column(slot, event, column, pattern, 0);
    const auto next = slot_events(slot);
    if (next.valid() && next.address() != event.address())
        event = next.previous();                     /* the caller advances by one event */
}

/* 0x4452C and 0x44544. Muting a track also ends its sounding notes. */
void slot_midi::change_track_mute(int slot, int value, bool muted)
{
    constexpr int column_slot_bits = 0x30;
    loader_word(loader_var::slots_changed) = static_cast<short>(slot);   /* FUN_0004454E */
    const int column = column_of_slot(slot);
    const int track = (value - 1) & track_mask;
    const auto mutes = static_cast<unsigned short>(column_word(loader_var::column_mutes, column));
    if (muted) {
        column_word(loader_var::column_mutes, column) = static_cast<short>(mutes | (1U << static_cast<unsigned>(track)));
        const int target = (((slot - 1) & column_slot_bits) | track) + 1;
        if (target > 0 && target < slot_count)
            notes_off(target);                /* 0x44C48: its sounding notes end */
    } else {
        column_word(loader_var::column_mutes, column) = static_cast<short>(mutes & ~(1U << static_cast<unsigned>(track)));
    }
}

/* svc 0x29 (0x4675E): the muted tracks of arrange column `column` (16 per word; the second word for tracks
   17-32); for the current pattern also kept in pattern_mutes / pattern_mutes_high (slots_reset takes them
   from there) */
long svc_29(short column, short mutes, short mutes_high)
{
    constexpr unsigned short last_column_with_high_word = 8;
    const int index = column & column_mask;       /* FUN_0004678E */
    column_word(loader_var::column_mutes, index) = mutes;
    column_word(loader_var::column_mutes, index + 1) = mutes_high;
    loader_word(loader_var::pattern_mutes) = mutes;
    if (static_cast<unsigned short>(column) <= last_column_with_high_word)
        loader_word(loader_var::pattern_mutes_high) = mutes_high;
    return 0;
}

long svc_2F(short column)                         /* 0x4679C: the muted tracks of a column */
{
    return static_cast<unsigned short>(column_word(loader_var::column_mutes, column & column_mask));
}

/* FUN_00046D6A (play routine request ghost_request bit 0): the list of slots whose object is a ghost of object 0
   (they play the record buffer; ghost_slots, 0 ends) and the table ghost_table of them */
void slots_find_ghosts()
{
    if (!song_ready() || !state().ready)
        return;
    for (std::uint32_t index = 0; index < slot_count; index++)
        loader_byte(loader_var::ghost_table + index) = 0;
    std::uint32_t list = loader_var::ghost_slots;
    for (int slot = 1; slot < slot_count && list < loader_var::ghost_slots + slot_count; slot++) {
        const unsigned ghost = slot_object(slot).ghost_of();
        if (ghost != 0 && song::object(ghost).address() == loader_pointer(loader_var::object_0_address)) {
            loader_byte(list++) = static_cast<unsigned char>(slot);
            loader_byte(loader_var::ghost_table + static_cast<std::uint32_t>(slot)) = static_cast<unsigned char>(slot);
        }
    }
    loader_byte(list) = 0;
    loader_long(loader_var::ghost_list_position) = 0;
}

std::uint32_t slots_play_object(int slot, unsigned object)   /* FUN_000468CA for the recorder (recorder.c) */
{
    return set_slot_object(slot, object);
}

/* FUN_000467C4: all slots to the start of their objects (arrange mode: slot 0 plays the arrange list) */
void slots_reset()
{
    constexpr unsigned arrange_object = 3;
    if (!song_ready())
        return;
    state().ready = true;
    for (int slot = 0; slot < slot_count; slot++)  /* notes left sounding by the old position */
        notes_off(slot);
    set_loader_pointer(loader_var::object_0_address, song::object(0).address());   /* FUN_000467B4 */
    loader_long(loader_var::next_due) = 0;
    if ((loader_byte(loader_var::relocate_flags) & tempo_list_kept_bit) == 0)   /* the tempo list from its start */
        tempo_list_seek(tempo_list_reset());      /* FUN_00048530, FUN_000485DA */
    for (int column = 0; column < column_count; column++) {
        slot_long(loader_var::column_offset, column) = 0;
        slot_long(loader_var::column_transpose, column) = 0;
        slot_long(loader_var::column_mutes, column) = 0;
    }
    int slot = 0;
    if (*song::at(arrange_mode_offset) != 0) {    /* arrange mode */
        set_slot_object(0, arrange_object);
        slot = first_track_slot;
    } else {                                      /* the current pattern's tracks */
        column_word(loader_var::column_mutes, 0) = loader_word(loader_var::pattern_mutes);
        column_word(loader_var::column_mutes, 1) = loader_word(loader_var::pattern_mutes_high);
        set_slot_object(0, 0);
        unsigned object = (static_cast<unsigned>(loader_word(loader_var::current_pattern)) + 1) << 4;
        const int tracks = loader_word(loader_var::thirty_two) != 0 ? 2 * tracks_per_column : tracks_per_column;
        for (slot = first_track_slot; slot <= tracks; slot++)
            set_slot_object(slot, object++);
    }
    for (; slot < record_slot; slot++) {          /* 0x46868: the other slots wait at object 0's end */
        slot_long(loader_var::slot_object, slot) = 0;
        set_slot_events(slot, ObjectHeader(loader_pointer(loader_var::object_0_address)).events());
        slot_long(loader_var::slot_time, slot) = song::list_end;
        slot_long(loader_var::slot_offset, slot) = 0;
    }
    set_slot_object(record_slot, 1);
}

void slots_notes_off(int slot)                    /* FUN_00044C3A: the slot's sounding notes end */
{
    if (slot < 0 || slot >= slot_count)
        return;
    loader_byte(loader_var::slot_note_flags + static_cast<std::uint32_t>(slot)) = 0;
    notes_off(slot);
}

/* 0x44B8C clears the object filter and visits slots 0x43 down to zero.
   STOP must drain the per-slot lists even on devices that ignore CC 123. */
void slots_end_all_notes()
{
    loader_word(loader_var::preview_track) = 0;
    for (int slot = slot_count - 1; slot >= 0; --slot) {
        loader_word(loader_var::notes_off_slot) = static_cast<std::int16_t>(slot);
        slots_notes_off(slot);
    }
}

static void play_due_slots(std::uint32_t now);

void slots_thru()                                 /* FUN_00047736: while stopped, thru still works */
{
    if (!song_ready() || !state().ready)
        return;
    if (loader_word(loader_var::last_length) != 0)
        record_events_arrived();
    if (loader_byte(loader_var::ghost_slots) != 0) {
        /* 0x47758 enters the slot scan with D0 = 0 only when new input
           set next_due to zero. Leave future events alone while stopped. */
        if (loader_long(loader_var::next_due) == 0)
            play_due_slots(0);
        return;
    }
    if (loader_long(loader_var::play_position) >= slot_long(loader_var::slot_time, record_slot))
        play_record_slot();
}

/* FUN_00044584: the record track changes (`which` 0: the record slot 0x43 with object 1; else the slot in
   record_track_slot): its thru channel is set and its sounding notes end */
void slots_record_track(int which)
{
    int slot = record_slot;
    unsigned object = 1;
    if (which == 0) {
        loader_word(loader_var::thru_channel) = loader_word(loader_var::record_channel);
    } else {
        slot = loader_word(loader_var::record_track_slot);
        loader_word(loader_var::thru_channel) = loader_word(loader_var::record_track_channel);
        if (slot < 0 || slot >= slot_count)
            return;
        object = slot_long(loader_var::slot_object, slot);
    }
    if (song::object(object).track_channel() != 0) {
        const int channel = loader_word(loader_var::thru_channel) & static_cast<int>(song::channel_mask);
        loader_word(loader_var::thru_channel) = static_cast<short>(channel + 1);
    } else {
        loader_word(loader_var::thru_channel) = 0;
    }
    slots_notes_off(slot);                        /* FUN_00044C3A */
}

/* FUN_0004664E (after a relocation while recording): the take so far is closed with a marker, sorted into
   the record buffer, and slot 0x42 plays the buffer from the take's start (so a cycle recording hears its
   earlier takes) while slot 0x43 waits at the write pointer for the next one */
void slots_record_take()
{
    constexpr std::uint32_t take_end_event = 0x7F0FFFFEU;   /* note 0x7F at position 0xFFFFE */
    constexpr std::uint16_t take_end_tail = 0x0100;
    constexpr std::uint32_t continuation_and_position = 0x800FFFFFU;
    constexpr int take_count_mask = 0xF;
    constexpr int running_and_started = 3;
    if (!song_ready() || !state().ready)
        return;
    Event take = slot_events(record_slot);
    if ((loader_byte(loader_var::relocate_flags) & keep_bit) != 0) {   /* 0x46620: keep - only if the last take is closed */
        if (take.ends_list() || (write_position().previous().raw() & continuation_and_position) != song::take_end)
            return;
    } else {
        loader_word(loader_var::buffer_request) = 0;
        const int recording = record_state();
        if (recording == 0)
            return;
        if (recording == 1 && (loader_byte(loader_var::run_flags) & running_and_started) == running_and_started)
            loader_word(loader_var::buffer_request) = 1;   /* the buffer is set up at the first note (recorder.c) */
        loader_word(loader_var::take_counter) = static_cast<short>((loader_word(loader_var::take_counter) + 1) & take_count_mask);
        if (loader_word(loader_var::last_length) == sysex_running)
            return;
        const Event events = song::object(1).events();
        /* (0x466B6: written through code patched for the protection) */
        loader_word(loader_var::merge_event_size) = static_cast<short>(song::event_size);
        ++loader_word(loader_var::not_recording);
        const Event end = write_position();
        if (end.address() > events.address() && write_position_below_limit()) {
            end.next().set_raw(never);            /* the take's end marker: 0x7F at 0xFFFFE */
            set_loader_pointer(loader_var::write_pointer, end.next().address());
            end.set_raw(take_end_event);
            end.set_tail(take_end_tail);
        }
        take = slot_events(record_slot);
        unsigned char *earlier = loader_pointer(loader_var::earlier_take);   /* slot 0x42 */
        events_merge(take.address(), earlier != nullptr ? earlier : take.address());   /* FUN_00045374 */
        loader_long(loader_var::other_time) = loader_long(loader_var::song_position);
        --loader_word(loader_var::not_recording);
    }
    /* 0x46736 */
    set_slot_events(take_slot, take);
    slot_long(loader_var::slot_object, take_slot) = 1;
    slot_long(loader_var::slot_offset, take_slot) = static_cast<std::uint32_t>(song::object(1).delay());   /* FUN_00046C98 */
    set_slot_time(take_slot, take.position());    /* FUN_00046D24 */
    const Event end = write_position();
    set_slot_events(record_slot, end);
    set_slot_time(record_slot, end.position());   /* FUN_00046D30 */
}

/* FUN_0004776E / FUN_0004779C: every slot whose time has come plays; next_due = the earliest time left */
void slots_play_tick()
{
    if (!song_ready() || !state().ready)
        return;
    if (loader_word(loader_var::last_length) != 0)   /* 0x4776E: new events from MIDI in */
        record_events_arrived();
    const std::uint32_t now = loader_long(loader_var::play_position);
    if (now < loader_long(loader_var::next_due))
        return;
    play_due_slots(now);
}

/* Both the running and stopped paths enter here at 0x4779C. */
static void play_due_slots(std::uint32_t now)
{
    for (int slot = 0; slot < record_slot; slot++)
        if (now >= slot_long(loader_var::slot_time, slot))
            play_slot_events(slot, false);
    if (now >= slot_long(loader_var::slot_time, record_slot))
        play_record_slot();                       /* 0x479BC */
    std::uint32_t next = last_position;
    for (int slot = 0; slot < slot_count; slot++)
        next = std::min<std::uint32_t>(next, slot_long(loader_var::slot_time, slot));
    loader_long(loader_var::next_due) = next;
}

/* FUN_00046E36 (simplified): after a locate the slots catch up to the play position without sending notes;
   arrange and loop events still act, so the right patterns are in the slots */
void slots_catch_up()
{
    constexpr int pass_limit = 100;
    constexpr short error_position = 0x23;
    if (!song_ready() || !state().ready)
        return;
    std::uint32_t now = loader_long(loader_var::play_position);
    if (now >= last_position) {
        loader_long(loader_var::play_position) = last_position;
        loader_word(loader_var::status_word) = error_position;
        now = last_position;
    }
    state().chasing = loader_word(loader_var::no_chase) == 0;   /* 0x46C1E: no chase after a cycle or keep */
    for (int pass = 0; pass < pass_limit; pass++) {
        bool moved = false;
        for (int slot = 0; slot < record_slot; slot++) {
            if (slot_long(loader_var::slot_time, slot) < now) {
                play_slot_events(slot, true);
                moved = true;
            }
        }
        if (!moved)
            break;
    }
    if (state().chasing)
        chase_send();                             /* 0x46F04 -> FUN_000491CE */
    state().chasing = false;
    loader_long(loader_var::next_due) = 0;
}

/* 0x460FE (FUN_00046C98: the slot's offset from the object's delay; FUN_00046F16): the object a slot plays was
   changed while its notes were ended (its delay, its events): the slot takes the object's position offset
   again and catches up to the play position without sending notes. Not for slot 0: catching up the arrange list would load its patterns again. */
void slots_restart_slot(int slot)
{
    constexpr int pass_limit = 100;
    if (!song_ready() || !state().ready || slot < first_track_slot || slot >= slot_count)
        return;
    set_slot_object(slot, slot_long(loader_var::slot_object, slot));
    const std::uint32_t now = loader_long(loader_var::play_position);
    for (int pass = 0; pass < pass_limit && slot_long(loader_var::slot_time, slot) < now; pass++)
        play_slot_events(slot, true);
}

/* ---- the editor's preview (0x461DC-0x462B6): the event at the cursor sounds ---- */

/* 0x4621A: the event at the cursor (LOADER_VARS 0x20) goes out on the port and channel of object
   preview_object; with chord_preview set the events at the same position too. The notes end after
   preview_length ticks. */
void slots_preview_cursor()
{
    constexpr int events_limit = 64;
    preview_stop();
    if (!song_ready())
        return;
    Event event(loader_pointer(loader_var::event_cursor));
    if (!event.valid() || event.is_continuation())
        return;
    loader_word(loader_var::preview_ticks) = loader_word(loader_var::preview_length);
    const ObjectHeader header = song::object(static_cast<unsigned short>(loader_word(loader_var::preview_object)));
    clear_running_status();
    loader_set_track_port(header.port_channel(), record_slot);
    const std::uint32_t position = event.position();
    PreviewList &preview = state().preview;
    for (int guard = 0; guard < events_limit; guard++) {
        const unsigned status = event.status();
        if (status != song::status_arrange && status != song::status_marker) {
            state().last_note = -1;
            Event sent = event;
            send_event(record_slot, header, sent, 0);
            if (status == song::status_note_on && state().last_note >= 0 && preview.count < PreviewList::limit)
                preview.notes.at(preview.count++) = { header.port_channel(), loader_byte(loader_var::running_status),
                                                      static_cast<unsigned char>(state().last_note) };
        }
        event = event.next_event();
        if (loader_word(loader_var::chord_preview) == 0 || event.position() != position)
            break;
    }
}

void slots_preview_tick()                         /* 0x462A4: count down preview_ticks, then notes off */
{
    if (loader_word(loader_var::preview_ticks) != 0) {
        --loader_word(loader_var::preview_ticks);
        if (loader_word(loader_var::preview_ticks) == 0)
            preview_stop();
    }
}
