/* The loader's MIDI input routines: the recorder, translated from the loader's 68000 code
   (CREATOR.PRG; disassembly in Git 97c9a05:creator-work/logs/step47-rx-asm.txt, step47b-portB.txt, step47b-portC.txt).

   Each input port has its own receive interrupt - 0x48162 port A (the ACIA), 0x47D10 port B and 0x47F2E port
   C (Unitor/Export) - and they are copies of one routine with their own variables (input_ports below). It
   gets one byte at a time and collects a channel message in a small buffer (byte 0 status, then the data
   bytes; running status kept). When the message is complete it is written as a 6-byte event at the record
   write pointer (0x4A1E0, behind the song's event lists, in object 1) with the time of the song position;
   byte 5 gets the port in bits 4-5 (0x10 A, 0x20 B, 0x30 C). SysEx is written as an F0 event followed by
   continuation events of 6 data bytes each; the last one is marked. A song position pointer (F2) relocates
   the song when following is on. Notes also go to the clock as outside steps (FUN_0004814A, clock_note_step
   in clock.c).

   MIDI clock and the real-time bytes FA-FC (0x48850, 0x489A6) are handled by clock.c (clock_midi_in).
   Also here: the tempo events written into the record buffer (svc 0x39, 0x484A6-0x484D6), the
   record state (FUN_000465F8, record_state) and the filter table of svc 0x38. */
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

uint32_t slots_play_object(int slot, unsigned object);   /* track_slots.c: FUN_000468CA */
void clock_note_step();                           /* clock.c: FUN_00040CB6 */
void clock_midi_in(unsigned char status, unsigned char *write_at);   /* clock.c: 0x48850 / 0x489A6 */

namespace {

namespace var = loader_var;
using song::Event;

struct InputPort {                                /* the variables one receive routine uses */
    std::uint32_t message;                        /* 16 bytes: status, data bytes */
    std::uint32_t byte_count;                     /* word: next index in the buffer (0 = ignore data) */
    std::uint32_t bytes_needed;                   /* word: data bytes of the message (6 in SysEx) */
    std::uint32_t channel_mode;                   /* byte: bit 7 = a channel mode controller (0x7A-0x7F) */
    std::uint32_t saved_status;                   /* byte: the status before a song position pointer */
    std::uint32_t status_filter;                  /* byte: bit n = drop status 0x8n-0xFn (n = 0-7) */
    unsigned char port_flag;                      /* or'ed into byte 5 of the events */
};

constexpr int port_count = 3;
constexpr std::array<InputPort, port_count> input_ports{{
    { 0x4AC4AU, 0x4A010U, 0x4A012U, 0x4A014U, 0x4A138U, 0x4A061U, 0x10 },   /* A: 0x48162 */
    { 0x4AC5AU, 0x4A016U, 0x4A018U, 0x4A01AU, 0x4A01CU, 0x4A0CBU, 0x20 },   /* B: 0x47D10 */
    { 0x4AC6AU, 0x4A01EU, 0x4A020U, 0x4A022U, 0x4A024U, 0x4A0CDU, 0x30 },   /* C: 0x47F2E */
}};

constexpr std::size_t message_size = 16;          /* the loader's message buffers */
constexpr unsigned message_index_mask = message_size - 1;
constexpr std::size_t record_space = 0x2EE0;      /* bytes of events in a cycle recording before it wraps */
constexpr std::uint32_t never = 0x7FFFFFFFU;      /* ends the record buffer */
constexpr std::uint32_t jump_back = 0x7E000000U;  /* a cycle recording: back to the buffer's start */
constexpr std::uint32_t continuation = 0x80000000U;
constexpr unsigned record_object = 1;
constexpr int take_slot = 0x42;
constexpr unsigned cycle_request = 0x8000;        /* buffer_request bit 15: a cycle recording */

/* MIDI */
constexpr unsigned status_bit = 0x80;
constexpr unsigned status_nibble = 0xF0;
constexpr unsigned channel_nibble = 0x0F;
constexpr unsigned char midi_note_on = 0x90;
constexpr unsigned char midi_controller = 0xB0;
constexpr unsigned char midi_program = 0xC0;
constexpr unsigned one_data_byte_mask = 0xE0;     /* 0xC0 and 0xD0: programs and pressure have one data byte */
constexpr unsigned char first_channel_mode = 0x7A;   /* controllers 0x7A-0x7F: local control, all notes off, modes */
constexpr unsigned char midi_sysex = 0xF0;
constexpr unsigned char midi_song_position = 0xF2;
constexpr unsigned char midi_sysex_end = 0xF7;
constexpr unsigned char midi_clock = 0xF8;
constexpr unsigned data_bits = 7;
constexpr int sysex_chunk = 6;                    /* SysEx data bytes in one continuation event */
constexpr std::uint32_t clocks_per_beat = 6;      /* a song position pointer counts MIDI beats */
constexpr std::uint32_t ticks_per_beat = 0x30;    /* a MIDI beat is a sixteenth note */
constexpr std::uint32_t word_mask = 0xFFFF;

constexpr unsigned top_bit = 0x80;
constexpr unsigned mode_bit = 0x80;               /* InputPort::channel_mode bit 7 */
constexpr unsigned midi_sync_bit = 0x04;          /* clock_flags: song position pointers move the sync position */
constexpr unsigned sync_jumped_bit = 0x02;        /* sync_state */
constexpr unsigned sync_runs_bit = 0x01;
constexpr unsigned relocate_bit = 0x01;           /* relocate_flags */
constexpr unsigned locate_bit = 0x02;
constexpr unsigned run_bit = 0x01;                /* run_flags */
constexpr unsigned by_hand_bit = 0x40;            /* a tempo event set by hand */
constexpr int error_no_sync = 0x2C;               /* status_word: a tempo event without a running sync */
constexpr std::uint32_t tempo_event = 0x70010000U;   /* packed: P_USER 1 */

/* A port's message buffer in loader memory (a view; every access is bounds-checked by loader_byte). */
class Message {
public:
    explicit Message(std::uint32_t address) : address_(address) { }
    [[nodiscard]] unsigned char &at(std::size_t index) const
    {
        return loader_byte(address_ + static_cast<std::uint32_t>(index & message_index_mask));
    }
    /* the big-endian long at bytes index .. index + 3 */
    [[nodiscard]] std::uint32_t long_at(std::size_t index) const
    {
        static_cast<void>(at(index + 3));
        return be_read32(&at(index));
    }

private:
    std::uint32_t address_;
};

Message message(const InputPort &port) { return Message(port.message); }
Event write_pointer() { return Event(loader_pointer(var::write_pointer)); }
void set_write_pointer(Event position) { set_loader_pointer(var::write_pointer, position.address()); }
bool below_limit(Event position) { return position.address() < loader_pointer(var::write_limit); }
void decrement(std::uint32_t address)
{
    loader_word(address) = static_cast<std::int16_t>(loader_word(address) - 1);
}

/* FUN_00048C2E: a channel message at `event` with position `time` */
void write_message(Event event, std::uint32_t time, Message bytes)
{
    event.set_raw(time);
    event.byte(1) = static_cast<unsigned char>(event.byte(1) | (bytes.at(0) & status_nibble));
    event.byte(0) = bytes.at(1);
    event.byte(4) = static_cast<unsigned char>((static_cast<unsigned>(bytes.at(2)) << 1U) | 1U);
    event.flags() = static_cast<unsigned char>(bytes.at(0) & channel_nibble);
}

/* FUN_00048BB4: a continuation event holding the 6 SysEx bytes after `bytes`[0]; `marks` bits 2, 1, 0 go
   into the top bits of bytes 1, 4 and 5 (6 = a full chunk, 1-5 = the bytes used in the last one). */
void write_sysex_chunk(Event event, Message bytes, unsigned marks)
{
    constexpr std::uint32_t byte_1_top = 0x00800000U;
    constexpr std::uint32_t tail_tops = 0x8080U;
    constexpr std::uint32_t byte_4_top = 0x8000U;
    constexpr std::uint32_t byte_5_top = 0x80U;
    constexpr unsigned mark_byte_1 = 4;
    constexpr unsigned mark_byte_4 = 2;
    constexpr unsigned mark_byte_5 = 1;
    constexpr unsigned byte_shift = 8;
    constexpr unsigned word_shift = 16;

    std::uint32_t first = bytes.long_at(0) << byte_shift | continuation;
    first &= ~byte_1_top;
    if ((marks & mark_byte_1) != 0) {
        first |= byte_1_top;
    }
    event.set_raw(first);
    std::uint32_t rest = bytes.long_at(4) >> byte_shift;
    rest &= ~tail_tops;
    if ((marks & mark_byte_5) != 0) {
        rest |= byte_5_top;
    }
    if ((marks & mark_byte_4) != 0) {
        rest |= byte_4_top;
    }
    event.set_tail(static_cast<std::uint16_t>(rest));
    event.byte(3) = static_cast<unsigned char>(rest >> word_shift);
}

/* FUN_00048B2C (A), FUN_00047F0A (B), FUN_00048126 (C): the end of a SysEx message (F7, or a new status):
   writes the bytes left and marks the end */
void end_sysex(const InputPort &port)
{
    loader_word(var::sysex_state) = 0;
    const unsigned count = loader_uword(port.byte_count);
    if (count == 0) {
        return;
    }
    const Event event = write_pointer();
    if (!event.valid()) {
        return;
    }
    const unsigned left = count - 1;
    if (left == 0) {                              /* 0x48B72: nothing left, mark the event before */
        const Event before = event.previous();
        if (before.is_continuation()) {
            before.byte(3) = static_cast<unsigned char>(before.byte(3) | top_bit);
            loader_word(var::last_length) = 2;
        }
        return;
    }
    if (loader_word(port.bytes_needed) != sysex_chunk) {
        return;
    }
    event.next().set_raw(never);                  /* FUN_00048B46 */
    write_sysex_chunk(event, message(port), left);
    event.byte(3) = static_cast<unsigned char>(event.byte(3) | top_bit);
    if (below_limit(event)) {
        set_write_pointer(event.next());
    }
    loader_word(var::last_length) = 2;
}

/* FUN_0004829A: the first note of a recording sets up the record buffer (object 1); in a cycle recording
   (request bit 15) the buffer starts again at its beginning once 0x2EE0 bytes are used. */
void set_up_record_buffer(unsigned request, Event event)
{
    const song::ObjectHeader buffer = song::object(record_object);
    const Event events = buffer.events();
    if ((request & cycle_request) != 0) {
        if (buffer.data(record_space) > event.address()) {
            return;                               /* room left: the request stays */
        }
        events.set_raw(never);
        set_write_pointer(events);
        event.next().set_raw(never);
        event.set_raw(jump_back);
        event.set_tail(1);
    } else {
        Event start(loader_pointer(var::slot_42_event));   /* FUN_00046E0E */
        if (start.address() <= events.address()) {         /* FUN_00043E80: object 1's first event */
            start = events;
        }
        set_write_pointer(start);
        start.set_raw(never);
        set_loader_pointer(var::record_slot_event, start.address());   /* FUN_00046DD6 */
        slots_play_object(take_slot, 0);          /* FUN_000468CA */
        loader_word(var::buffer_slot) = take_slot;
    }
    loader_word(var::buffer_request) = 0;
}

/* 0x48254 (A), 0x47DFC (B), 0x48018 (C): a message is still missing data bytes */
void message_incomplete(int port, std::int16_t needed)
{
    const InputPort &input_port = input_ports.at(static_cast<std::size_t>(port));
    loader_word(var::data_on_hold) = needed;
    if (needed != 2) {
        return;
    }
    const auto bytes = message(input_port);
    if (port != 0 && bytes.at(0) == 0) {             /* (B and C: a song position pointer) */
        return;
    }
    if ((bytes.at(0) & status_nibble) == midi_controller && bytes.at(1) >= first_channel_mode) {
        loader_set_bits(input_port.channel_mode, mode_bit);   /* local control, all notes off, modes: not recorded */
        return;
    }
    loader_clear_bits(input_port.channel_mode, mode_bit);
    const unsigned request = loader_uword(var::buffer_request);
    if (request == 0 || loader_word(var::not_recording) != 0) {
        return;
    }
    set_up_record_buffer(request, write_pointer());
}

/* 0x483DC / FUN_000483EC: a song position pointer (in MIDI beats, 6 clocks each) */
void song_position_in(const InputPort &port)
{
    const auto bytes = message(port);
    bytes.at(0) = loader_byte(port.saved_status);
    if (loader_word(var::follow_spp) == 0) {
        return;
    }
    const std::uint32_t beats = (bytes.at(1) | static_cast<std::uint32_t>(bytes.at(2)) << data_bits) & word_mask;
    if (loader_has_bits(var::clock_flags, midi_sync_bit)) {
        const std::uint32_t clocks = beats * clocks_per_beat;
        loader_long(var::sync_position) = (clocks & word_mask) * (loader_long(var::sync_step) & word_mask);
        loader_set_bits(var::sync_state, sync_jumped_bit);
        return;
    }
    if (loader_byte(var::relocate_busy) != 0) {
        return;
    }
    loader_set_bits(var::relocate_flags, relocate_bit);
    std::uint32_t position = beats * ticks_per_beat;
    if (loader_word(var::double_rate) != 0) {
        position <<= 1U;
    }
    loader_long(var::song_position) = position + song::first_bar;
    loader_word(var::follow_count) = 0;
    loader_set_bits(var::relocate_flags, locate_bit);
}

/* 0x481B8 (A), 0x47D58 (B), 0x47F76 (C): the message in the buffer is complete */
void message_complete(const InputPort &port)
{
    loader_word(port.byte_count) = 1;               /* running status: the next data byte starts a new one */
    const auto bytes = message(port);
    if (bytes.at(0) == 0) {
        song_position_in(port);
        return;
    }
    if (bytes.at(0) <= loader_byte(var::step_input_top) && bytes.at(0) >= midi_note_on && bytes.at(2) != 0) {
        clock_note_step();                        /* FUN_0004814A */
    }
    if (loader_word(var::not_recording) != 0 || loader_has_bits(port.channel_mode, mode_bit)) {
        return;
    }
    const Event event = write_pointer();
    if (!event.valid()) {
        return;                                   /* (no song memory yet) */
    }
    event.next().set_raw(never);
    if (below_limit(event)) {
        set_write_pointer(event.next());
    }
    if (bytes.at(0) == midi_sysex) {
        if (loader_word(port.bytes_needed) == sysex_chunk) {   /* 6 more SysEx bytes */
            write_sysex_chunk(event, bytes, sysex_chunk);
            loader_word(var::last_length) = loader_word(port.bytes_needed).get();
            return;
        }
        loader_word(port.bytes_needed) = sysex_chunk;   /* the first 2 went into the F0 event */
    }
    const std::uint32_t time =
        loader_word(var::other_time_on) != 0 ? loader_long(var::other_time).get() : loader_long(var::song_position).get();
    write_message(event, time, bytes);
    event.flags() = static_cast<unsigned char>(event.flags() | port.port_flag);   /* recorded, from this port */
    loader_word(var::last_length) = loader_word(port.bytes_needed).get();
}

/* a channel message's or a SysEx message's status byte */
void channel_status_in(int port, unsigned char status)
{
    constexpr unsigned filter_shift = 4;
    constexpr unsigned filter_mask = 7;

    const InputPort &input_port = input_ports.at(static_cast<std::size_t>(port));
    const auto bytes = message(input_port);
    loader_clear_bits(input_port.channel_mode, mode_bit);
    if (port == 0) {
        decrement(var::activity);
    }
    if (bytes.at(0) == midi_sysex) {
        end_sysex(input_port);                            /* SysEx without F7 */
    }
    bytes.at(0) = status;
    if (loader_has_bits(input_port.status_filter, 1U << ((static_cast<unsigned>(status) >> filter_shift) & filter_mask))) {
        loader_word(input_port.byte_count) = 0;           /* filtered: its data bytes are dropped */
    } else {
        loader_word(input_port.byte_count) = 1;
        loader_word(input_port.bytes_needed) = (status & one_data_byte_mask) == midi_program ? 1 : 2;
    }
    if (port == 0 && loader_word(var::skip_bytes) != 0) {
        decrement(var::skip_bytes);
    }
}

/* 0x48336 (A), 0x47E54 (B), 0x48070 (C): a status byte */
void status_in(int port, unsigned char status)
{
    if (status <= midi_sysex) {                   /* channel messages and SysEx */
        channel_status_in(port, status);
        return;
    }
    const InputPort &input_port = input_ports.at(static_cast<std::size_t>(port));
    const auto bytes = message(input_port);
    switch (status) {
    case midi_clock:                              /* 0x48850: MIDI clock (clock.c) */
        clock_midi_in(status, write_pointer().address());
        break;
    case midi_song_position:                      /* 0x483C0: song position pointer */
        loader_byte(input_port.saved_status) = bytes.at(0);
        bytes.at(0) = 0;
        loader_word(input_port.byte_count) = 1;
        loader_word(input_port.bytes_needed) = 2;
        break;
    case midi_sysex_end:                          /* 0x48B1A */
        end_sysex(input_port);
        loader_word(input_port.byte_count) = 0;
        loader_word(input_port.bytes_needed) = 0;
        break;
    default:
        if (status > midi_clock) {                /* 0x489A6: start, continue, stop (clock.c) */
            clock_midi_in(status, write_pointer().address());
        }
        break;                                    /* F1, F3-F6: nothing */
    }
}

/* ---- tempo events ---- */

/* FUN_00048C58: an event from a position and a packed status/data long (data 1 in byte 2, status in the
   top byte, data 2 in byte 1, channel in the top byte's low nibble) */
void write_packed(Event event, std::uint32_t time, std::uint32_t packed)
{
    constexpr std::uint32_t status_field = 0x00F00000U;
    constexpr std::uint32_t data_1_field = 0x7F000000U;
    constexpr std::uint32_t data_2_field = 0xFE00U;
    constexpr std::uint32_t recorded_bit = 0x100U;
    constexpr unsigned byte_shift = 8;
    constexpr unsigned top_byte_shift = 24;

    event.set_raw(((packed >> byte_shift) & status_field) | ((packed << byte_shift) & data_1_field) |
                  (time & song::position_mask));
    event.set_tail(static_cast<std::uint16_t>(((packed << 1U) & data_2_field) | recorded_bit |
                                              ((packed >> top_byte_shift) & channel_nibble)));
}

/* FUN_000484D6: a tempo event (P_USER 1 with the whole BPM, its continuation holding the sync position and
   the exact tempo) at `event`, while the song runs. False when nothing was written. */
bool write_tempo_event(Event event)
{
    constexpr unsigned byte_shift = 8;

    if (!event.valid() || !below_limit(event) || !loader_has_bits(var::run_flags, run_bit)) {
        return false;
    }
    const Event second = event.next();
    second.set_raw(never);
    second.next().set_raw(never);
    set_write_pointer(second.next());
    const std::uint32_t packed = tempo_event | ((std::uint32_t{loader_uword(var::tempo_bpm)} << byte_shift) & word_mask);
    write_packed(event, loader_long(var::song_position), packed);
    second.set_raw(loader_long(var::sync_position) | continuation);
    second.set_tail(loader_uword(var::tempo));
    return true;
}

}  // namespace

/* ---- the record state ---- */

/* FUN_000465F8: 0 = not recording, 1 = recording, 2 = recording with 0x4A06C (0x4A06A with external sync) */
int record_state()
{
    if (loader_word(var::external_sync) != 0) {
        return loader_word(var::external_merge) != 0 ? 2 : 1;
    }
    if (loader_word(var::recording) == 0) {
        return 0;
    }
    return loader_word(var::record_merge) != 0 ? 2 : 1;
}

/* FUN_000484CA / FUN_000484CE: a tempo event at the write pointer (`event` nullptr) or at `event`, while
   following a sync (0x4A09A bit 0) */
void recorder_tempo_event(unsigned char *event)
{
    if (!loader_has_bits(var::sync_state, sync_runs_bit)) {
        loader_word(var::status_word) = error_no_sync;   /* 0x4849C */
        return;
    }
    static_cast<void>(write_tempo_event(event != nullptr ? Event(event) : write_pointer()));
}

long svc_39()                                     /* 0x484B0: a tempo change by hand into the record buffer */
{
    if (loader_word(var::not_recording) != 0) {
        return 0;
    }
    const Event event = write_pointer();
    if (write_tempo_event(event)) {
        const Event second = event.next();
        second.byte(0) = static_cast<unsigned char>(second.byte(0) | by_hand_bit);   /* (set by hand) */
    }
    return 0;
}

void recorder_tempo_changed()                     /* 0x484A6 */
{
    if (loader_has_bits(var::tempo_options, 1)) {
        svc_39();
    }
}

/* svc 0x38 (0x4175E): bit `bit` of the 64 entries of the filter table (LOADER_VARS 0x7C) on or off */
long svc_38(short enabled, short bit)
{
    constexpr std::size_t last_entry = 0x80;      /* the entries are words; offsets 2 .. 0x80 */
    constexpr unsigned bit_mask = 7;

    auto *start = static_cast<unsigned char *>(static_cast<void *>(loader_variables()->midi_filter_table));
    if (start == nullptr) {
        return 0;
    }
    const std::span<unsigned char> table(start, last_entry + 1);
    const unsigned mask = 1U << (static_cast<unsigned>(bit) & bit_mask);
    std::size_t offset = 2;                       /* every second byte from offset 2 */
    for (unsigned char &entry : table.subspan(offset)) {
        if (offset % 2 == 0) {
            entry = static_cast<unsigned char>(enabled != 0 ? entry | mask : entry & ~mask);
        }
        ++offset;
    }
    return 0;
}

/* FUN_00048162 (A), FUN_00047D24 (B), FUN_00047F42 (C): one received byte; the caller sets bit 0 of
   0x4A030 around it. Ports 0-2 are A-C. */
void recorder_receive(int port, unsigned char byte)
{
    if (port < 0 || port >= port_count) {
        return;
    }
    const InputPort &input_port = input_ports.at(static_cast<std::size_t>(port));
    if ((byte & status_bit) != 0) {
        status_in(port, byte);
        return;
    }
    if (port == 0) {                              /* only port A counts and skips bytes */
        decrement(var::activity);
        if (loader_word(var::skip_bytes) != 0) {
            decrement(var::skip_bytes);
            return;
        }
    }
    unsigned count = loader_uword(input_port.byte_count);
    if (count == 0) {
        return;
    }
    message(input_port).at(count) = byte;           /* (the loader's buffers are 16 bytes) */
    count = (count + 1) & word_mask;
    loader_word(input_port.byte_count) = static_cast<std::int16_t>(count);
    const unsigned needed = loader_uword(input_port.bytes_needed);
    if (needed >= count) {
        message_incomplete(port, static_cast<std::int16_t>(needed));
    } else {
        message_complete(input_port);
    }
}
