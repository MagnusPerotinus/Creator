/* SysEx and P_USER events in the loader's track slots. */
#include <algorithm>
#include <span>

#include "checked.hpp"

#include "slot_events.hpp"
#include "stubs.h"

bool midi_wait_for_reply(unsigned milliseconds);  /* midi_devices.c */
void loader_select_port(int index);              /* loader_midi.c */
void loader_send_byte(unsigned char byte);        /* loader_midi.c: FUN_00041B06 */
void clock_set_tempo(short tempo);                /* clock.c: 0x49F88 and FUN_00047266 */

namespace slot_midi {

using song::Event;

constexpr unsigned char midi_sysex_start = 0xF0;
constexpr unsigned char midi_sysex_end = 0xF7;
constexpr unsigned char midi_song_select = 0xF3;
constexpr unsigned value_top_flag = 8;            /* 0x44578 extends certain commands to eight bits */
constexpr std::size_t song_tempo_offset = 0x3F0;  /* long: tempo * 10000 */

/* 0x448B4 and 0x48B88. The high bits in three bytes encode a count.
   A zero wraps the 68000 byte counter, sending 256 bytes (M1DEMO). */
void send_extension(Event event)
{
    constexpr int count_wraps_to = 256;
    int count = ((event.byte(1) & top_bit) != 0 ? 4 : 0) |
                ((event.byte(4) & top_bit) != 0 ? 2 : 0) |
                ((event.flags() & top_bit) != 0 ? 1 : 0);
    if (count == 0)
        count = count_wraps_to;
    for (int index = 0; index < count; index++)
        loader_send_byte(*event.data(static_cast<std::size_t>(index)) & song::data_mask);
}

/* 0x447EC-0x44866: a SysEx event: F0, data 1, data 2, then the bytes of its continuations (FUN_00048B88: 3
   flag bits give their count, FUN_000448B4 sends them); an event 0x70 with data 1 0x7F after it ends this
   message and starts the next (F7 F0), 0x7E goes on in the same message (both after a wait, 0x44868, left
   out); then F7. `event` ends on the last event used. */
void send_sysex(Event &event)
{
    constexpr int guard_limit = 1000;
    constexpr unsigned char marker_same_message = 0x7E;
    constexpr unsigned char marker_next_message = 0x7F;
    clear_running_status();                       /* FUN_00047CD8 */
    loader_send_byte(midi_sysex_start);
    for (int guard = 0; guard < guard_limit; guard++) {
        loader_send_byte(event.data1() & song::data_mask);        /* 0x447F4 */
        loader_send_byte(static_cast<unsigned char>(event.data2()));
        while (event.next().is_continuation()) {
            event = event.next();
            send_extension(event);
        }
        const Event marker = event.next();        /* 0x44832: a marker 0x70 7E/7F, then another 0xF0 event */
        const unsigned char kind = marker.data1() & song::data_mask;
        if (marker.status() != song::status_pseudo || kind < marker_same_message || marker.next().status() != song::status_sysex)
            break;
        event = marker.next();                    /* FUN_00044868 (its wait of data 2 left out) */
        if (kind == marker_next_message) {        /* 7F: the next message, 7E: the same one goes on */
            loader_send_byte(midi_sysex_end);
            loader_send_byte(midi_sysex_start);
        }
    }
    loader_send_byte(midi_sysex_end);
}

/* 0x44466: P_USER 122 copies the event after it (with its continuations) into the record buffer at the
   song position; `event` is left on the last part copied, so that event does not play itself */
static void copy_into_record_buffer(Event &event)
{
    ++loader_word(loader_var::not_recording);
    Event from = event.next_event();              /* FUN_00047C5E: the next event */
    if (!from.ends_list()) {                      /* FUN_00048D92 */
        bool first = true;
        for (;;) {
            if (!write_position_below_limit())
                break;
            const Event target = write_position();
            set_loader_pointer(loader_var::write_pointer, target.next().address());
            target.next().set_raw(never);
            if (first)                            /* the event itself: at the song position */
                target.set_raw((from.raw() & song::status_bits) | loader_long(loader_var::song_position));
            else
                target.set_raw(from.raw());
            target.set_tail(from.tail());
            first = false;
            event = from;
            if (!from.next().is_continuation())
                break;
            from = from.next();
        }
    }
    --loader_word(loader_var::not_recording);
}

/* 0x44318..0x443B0. Object 7 stores eight banks of 16 MIDI definitions.
   The low nibble selects the definition even on a track with a fixed MIDI channel. */
constexpr unsigned channels = 16;
constexpr unsigned port_count = 6;
constexpr unsigned table_stride = port_count * channels;
constexpr unsigned banks = 8;
constexpr unsigned first_user_command = 5;

static void send_definition(unsigned bank, unsigned channel, unsigned value)
{
    constexpr unsigned settings = 7;
    constexpr std::size_t definitions = 0x133C;
    constexpr std::size_t definition_size = 16;
    constexpr std::size_t zero_value = 14;
    constexpr std::size_t other_value = 15;
    constexpr short missing_definition = 0x3E;
    clear_running_status();
    const auto offset = definitions + (bank * channels + channel) * definition_size;
    const auto length = svc_3A(settings);
    if (length <= 0 || offset + definition_size > static_cast<std::size_t>(length)) {
        loader_word(loader_var::status_word) = missing_definition;
        return;
    }
    const std::span message{song::object(settings).data(offset), definition_size};
    const auto status = checked_item(message, 0);
    if (status == 0) {
        loader_word(loader_var::status_word) = missing_definition;
        return;
    }
    /* 0x44144. Zero skips a byte, one substitutes the event value,
       and all other bytes store a literal plus two. */
    loader_send_byte(status);
    for (std::size_t offset_in_message = 1; offset_in_message < zero_value; ++offset_in_message) {
        const auto token = checked_item(message, offset_in_message);
        if (token == 0)
            continue;
        unsigned data = 0;
        if (token == 1) {
            data = value;
            const auto off = checked_item(message, zero_value);
            if ((off & top_bit) != 0)
                data = value == 0 ? off & song::data_mask : checked_item(message, other_value);
        } else {
            data = token - 2U;
        }
        loader_send_byte(static_cast<unsigned char>(data));
    }
    if (status == midi_sysex_start)
        loader_send_byte(midi_sysex_end);
}

static void send_user_data(song::ObjectHeader header, unsigned bank, Event event)
{
    const unsigned index = header.port_index() + event.channel();
    const unsigned value = static_cast<unsigned>(event.data2());
    if (index < table_stride)
        loader_byte(loader_var::user_values + bank * table_stride + index) = static_cast<unsigned char>(value | top_bit);
    send_definition(bank, event.channel(), value);
}

/* 0x4906E. Chase records the last value on each port and channel before
   a locate. Unlike playback it never sends the intermediate values. */
void chase_user_data(int slot, song::ObjectHeader header, Event event)
{
    constexpr unsigned bpm_format = 0x8000;
    constexpr unsigned first_hook = 17;
    constexpr unsigned second_hook = 18;
    const unsigned number = event.data1();
    if (number == 1) {
        const auto extra = event.next();
        loader_uword(loader_var::tempo_override) = extra.is_continuation() ? extra.tail() :
            static_cast<unsigned short>(bpm_format | (event.tail() >> 1));
    } else if (number == 3 || number == 4) {
        const int track = event.data2();
        if (track >= 1 && track <= static_cast<int>(channels))
            change_track_mute(slot, track, number == 3);
    } else if (number >= first_user_command && number < first_user_command + banks) {
        const unsigned bank = number - first_user_command;
        const unsigned index = header.port_index() + event.channel();
        if (index < table_stride)
            loader_byte(loader_var::user_values + bank * table_stride + index) = static_cast<unsigned char>(event.data2());
    } else if (number == first_hook || number == second_hook) {
        set_loader_pointer(loader_var::locate_seen, event.address());
        loader_long(loader_var::locate_event_offset) = loader_long(loader_var::slot_offset + 4 * static_cast<unsigned>(slot));
    }
}

/* 0x49262 visits the banks in pairs and the channels in reverse order. */
void send_chased_user_data(bool keep)
{
    for (unsigned pair = 0; pair < banks; pair += 2) {
        for (unsigned remaining = table_stride; remaining != 0; --remaining) {
            const unsigned index = remaining - 1;
            for (unsigned bank = pair; bank < pair + 2; ++bank) {
                auto &value = loader_byte(loader_var::user_values + bank * table_stride + index);
                if ((value & top_bit) != 0)
                    continue;
                if (!keep) {
                    loader_select_port(static_cast<int>(index / channels));
                    send_definition(bank, index & song::channel_mask, value);
                }
                value |= top_bit;
            }
        }
    }
}

/* 0x4443A clears D2 before 0x44578, so only channel bit 3 can
   select a nonzero wait. The original took 8,046,340 emulated cycles
   from 0x4444C to 0x44464 in monochrome Hatari. */
static void wait_for_reply(Event event)
{
    constexpr unsigned timeout_ms = 1003;
    constexpr short timed_out = 0x26;
    loader_word(loader_var::sysex_state) = 1;
    if ((event.channel() & value_top_flag) != 0 && midi_wait_for_reply(timeout_ms))
        loader_word(loader_var::sysex_state) = 0;
    else
        loader_word(loader_var::status_word) = timed_out;
}

/* 0x4421E: the Pseudo ("P_USER") events of the manual (chapter 8.7). */
void pseudo_event(int slot, song::ObjectHeader header, Event &event)
{
    // NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): the numbers are compared with the event's data byte
    enum Number : int {
        absolute_tempo = 1, relative_tempo = 2, mute_track = 3, demute_track = 4, user_data_first = 5, user_data_last = 12,
        song_change = 0x14, hardware_first = 0x15, hardware_last = 0x18, unitor = 0x19, hooks_end = 0x14,
        pattern_first = 0x1F, pattern_last = 0x22, song_select = 0x32, raw_byte = 0x64, control_port = 0x65, skip = 0x78, copy_next = 0x7A,
        wait = 0x7D,
    };
    constexpr int first_sysex_marker = 0x7E;
    constexpr short unsupported_command = 0x1E;
    constexpr int tempo_unit = 100;
    constexpr int lowest_tempo = 2500;
    constexpr int relative_centre = 0x80;
    constexpr unsigned char external_tempo = 0x21;    /* clock_flags: the tempo comes from outside */
    const int number = event.data1() & static_cast<int>(song::data_mask);
    const int value = event.data2();
    const int extended = (event.channel() & value_top_flag) != 0 ? value | static_cast<int>(top_bit) : value;
    switch (number) {
    case absolute_tempo: {                        /* 0x441C4: absolute tempo (4 decimals in a continuation) */
        if (loader_byte(loader_var::clock_flags) == external_tempo)
            return;
        const Event extra = event.next();
        const int tempo = std::max(extra.is_continuation() ? static_cast<int>(extra.tail()) : extended * tempo_unit, lowest_tempo);
        clock_set_tempo(static_cast<short>(tempo));
        loader_word(loader_var::tempo_override) = 0;  /* 0x441AC */
        return;
    }
    case relative_tempo: {                        /* 0x441F6: tempo relative to the song's (header 0x3F0) */
        const int tempo = (extended - relative_centre) * tempo_unit + static_cast<int>(be_read32(song::at(song_tempo_offset)) / tempo_unit);
        clock_set_tempo(static_cast<short>(tempo));
        loader_word(loader_var::tempo_override) = 0;
        return;
    }
    case mute_track:
    case demute_track: {                          /* 0x4452C / 0x44544: mute / demute a track of this pattern */
        change_track_mute(slot, value, number == mute_track);
        return;
    }
    case unitor:                                  /* 0x4413C */
        loader_byte(loader_var::unitor_value) = static_cast<unsigned char>(value);
        return;
    case song_change:                             /* 0x44134: load/exchange song - the program does it */
        set_loader_pointer(loader_var::song_change_event, event.address());
        return;
    case song_select:                             /* 0x444F0: MIDI song select */
        clear_running_status();
        loader_send_byte(midi_song_select);
        loader_send_byte(static_cast<unsigned char>(value & static_cast<int>(song::data_mask)));
        return;
    case raw_byte:                                /* 0x44522: one byte as it is */
        clear_running_status();
        loader_send_byte(static_cast<unsigned char>(extended));
        return;
    case control_port:                            /* 0x4450A: control port on/off */
        loader_word(loader_var::control_port_on) = extended != 0 ? 1 : 0;
        return;
    case skip:                                    /* 0x44500 */
        loader_word(loader_var::skip_bytes) = static_cast<short>(extended);
        return;
    case copy_next:
        copy_into_record_buffer(event);           /* 0x44466 */
        return;
    case wait:
        wait_for_reply(event);
        return;
    default:
        break;
    }
    if (number >= user_data_first && number <= user_data_last)
        send_user_data(header, static_cast<unsigned>(number - user_data_first), event);
    else if (number >= hardware_first && number <= hardware_last) {
        /* 0x40F2A queues the port bits even without Unitor. The other
           commands only write to hardware when the interface is present. */
        constexpr unsigned port_mask = 0xE0;
        if (number == hardware_first) {
            const unsigned bits = (static_cast<unsigned>(value) << 5) & port_mask;
            loader_word(loader_var::unitor_port_bits) = static_cast<short>(loader_uword(loader_var::unitor_port_bits) | bits);
        }
    } else if (number < hooks_end) {
        /* The supplied loader points this optional callback at RTS. */
        constexpr std::uint32_t hook = 0x4A28C;
        constexpr std::uint32_t return_only = 0x4703C;
        if (loader_long(hook) != 0 && loader_pointer(hook) != loader_address(return_only))
            stub_once("track slots: custom 68000 P_USER hook at 0x4A28C");
    } else if (number >= pattern_first && number <= pattern_last) {
        /* 0x44408 subtracts 0x15. The low two bits select columns 2, 3, 0, 1. */
        constexpr int column_origin = 0x15;
        constexpr int last_pattern = 99;
        if (value <= last_pattern) {
            loader_word(loader_var::requested_pattern) = static_cast<short>(value);
            const int column = (number - column_origin) & 3;
            select_pattern_for_column(slot, event, column, static_cast<unsigned>(value));
        }
    } else if (number > raw_byte && number < first_sysex_marker) {
        loader_word(loader_var::status_word) = unsupported_command;   /* 0x4430E: unsupported command */
    }
}

}  // namespace slot_midi
