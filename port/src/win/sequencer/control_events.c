/* C-Lab control values and bit switches, 0x4155C..0x4175C.
   The 64 entries addressed by service 0x38 hold flags and the last
   eight-bit value. The MIDI wire format uses pitch bend on port A. */
#include <algorithm>
#include <span>

#include "checked.hpp"
#include "slot_events.hpp"
#include "stubs.h"

void loader_send_on_port(int index, unsigned char byte);
void loader_send_byte(unsigned char byte);

namespace slot_midi {

namespace {

constexpr unsigned controls = 64;
constexpr unsigned selected = 0x04;
constexpr unsigned switched = 0x40;
constexpr unsigned switch_bit = 6;
constexpr unsigned switch_on = 0x20;
constexpr unsigned changed_while_on = 0x10;
constexpr unsigned adjust_mode = 2;
constexpr unsigned replace_mode = 1;
constexpr unsigned mode_mask = 0xFF;
constexpr unsigned value_override = 0x100;
constexpr unsigned marker_override = 0x200;
constexpr short invalid_control = 0x2B;

void send_control(unsigned number, unsigned value, unsigned command)
{
    constexpr unsigned value_bit = 0x40;
    const unsigned index = number - 1;
    const unsigned high = (index >> 4) | ((value & 1U) != 0 ? value_bit : 0U);
    loader_send_on_port(0, static_cast<unsigned char>(song::status_bend | (index & song::channel_mask)));
    loader_send_byte(static_cast<unsigned char>(command | high));
    loader_send_byte(static_cast<unsigned char>(value >> 1));
}

void switch_control(song::Event event, unsigned number, unsigned char &flags, unsigned value)
{
    constexpr int last_bit = 7;
    const int bit = event.data2();
    if (bit > last_bit)
        return;
    const unsigned mask = 1U << static_cast<unsigned>(bit);
    const bool enabled = (event.channel() & 1U) != 0;
    flags = static_cast<unsigned char>(enabled ? flags | mask : flags & ~mask);
    if (bit == switch_bit)
        send_control(number, enabled ? 0U : value, enabled ? switch_on : 0U);
}

/* In relative mode, incoming fader moves change the offset. Playback
   applies that offset to the value in the track, saturating at both ends. */
void adjust_control(song::Event event, unsigned offset, bool recording, int previous, int &value)
{
    constexpr int maximum = 255;
    constexpr unsigned char even_bits = 0xFE;
    auto &delta = loader_word(loader_var::control_deltas + offset);
    if (recording) {
        delta = static_cast<short>(delta + value - previous);
        return;
    }
    value = std::clamp(value + delta, 0, maximum);
    const auto byte = static_cast<unsigned char>(value);
    event.flags() = static_cast<unsigned char>((event.flags() & even_bits) | (byte & 1U));
    event.byte(4) = static_cast<unsigned char>((event.byte(4) & 1U) | (byte & even_bits));
}

}  // namespace

void control_event(song::Event event, bool from_record_slot)
{
    const unsigned number = ((event.channel() >> 1) << 7) | event.data1();
    if (number == 0 || number > controls) {
        loader_word(loader_var::status_word) = invalid_control;
        return;
    }
    auto *start = static_cast<unsigned char *>(static_cast<void *>(loader_variables()->midi_filter_table));
    if (start == nullptr)
        return;
    const std::span table{start, 2 * (controls + 1)};
    const unsigned offset = 2 * number;
    auto &flags = checked_item(table, offset);
    auto &previous = checked_item(table, offset + 1);
    const unsigned mode = loader_word(loader_var::external_sync) == 0 ? 0U : static_cast<unsigned>(loader_uword(loader_var::control_mode));
    const bool marker = event.status() == song::status_marker;
    const unsigned override_bit = marker ? marker_override : value_override;
    const bool replace = (mode & override_bit) == 0 && (mode & mode_mask) == replace_mode;
    if (replace && !from_record_slot && (flags & selected) != 0) {
        mark_deleted(event);
        return;
    }
    bool filter_recording = replace || (mode & override_bit) != 0;
    if (marker) {
        switch_control(event, number, flags, previous);
    } else {
        int value = event.data2() * 2 + static_cast<int>(event.channel() & 1U);
        if ((mode & value_override) == 0 && (mode & mode_mask) == adjust_mode)
            adjust_control(event, offset, from_record_slot, previous, value);
        else
            filter_recording = mode != 0;
        previous = static_cast<unsigned char>(value);
        send_control(number, previous, (flags & switched) != 0 ? changed_while_on : 0U);
    }
    if (filter_recording && from_record_slot && ((mode & override_bit) != 0 || (flags & selected) == 0))
        mark_deleted(event);
}

/* 0x41446 and 0x414A0. The low two flag bits mark entries which
   have not been touched during this locate. */
void chase_control(song::Event event)
{
    constexpr unsigned char touched = 0xFC;
    constexpr int last_bit = 7;
    const unsigned number = ((event.channel() >> 1) << 7) | event.data1();
    auto *start = static_cast<unsigned char *>(static_cast<void *>(loader_variables()->midi_filter_table));
    if (number == 0 || number > controls || start == nullptr)
        return;
    const std::span table{start, 2 * (controls + 1)};
    auto &flags = checked_item(table, 2 * number);
    if (event.status() == song::status_marker) {
        if (event.data2() > last_bit)
            return;
        const unsigned mask = 1U << static_cast<unsigned>(event.data2());
        flags &= touched;
        flags = static_cast<unsigned char>((event.channel() & 1U) != 0 ? flags | mask : flags & ~mask);
    } else {
        flags &= touched;
        checked_item(table, 2 * number + 1) = static_cast<unsigned char>(event.data2() * 2 + (event.channel() & 1U));
    }
}

/* 0x414EC: restore the last values, reset stale controls and clear
   relative offsets even on a locate that suppresses MIDI output. */
void send_chased_controls(bool keep)
{
    auto *start = static_cast<unsigned char *>(static_cast<void *>(loader_variables()->midi_filter_table));
    if (start == nullptr)
        return;
    clear_running_status();
    const std::span table{start, 2 * (controls + 1)};
    for (unsigned number = controls; number != 0; --number) {
        const unsigned offset = 2 * number;
        loader_word(loader_var::control_deltas + offset) = 0;
        auto &flags = checked_item(table, offset);
        auto &value = checked_item(table, offset + 1);
        if ((flags & 2U) != 0) {
            if ((flags & 1U) != 0)
                continue;
            value = 0;
            flags &= static_cast<unsigned char>(~switched);
        }
        flags |= 2U;
        if (keep)
            continue;
        if ((flags & switched) != 0) {
            send_control(number, value, changed_while_on);
            send_control(number, 0, switch_on);
        } else {
            send_control(number, value, 0);
        }
    }
}

}  // namespace slot_midi
