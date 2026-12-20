/* Common condition test for Transform's dialog and the live MIDI input. */
#pragma once

#include <span>

#include "checked.hpp"
#include "song_format.hpp"

namespace transform {

struct Message {
    unsigned status;
    unsigned channel;
    unsigned note;
    unsigned velocity;
};

/* 0x41234..0x412DC. Each two-bit condition compares unsigned bytes.
   The 68000 accepts equality with the low bound before checking the high
   bound in mode 2, even if the two bounds are equal. */
inline bool matches_field(unsigned mode, unsigned value, unsigned low, unsigned high)
{
    switch (mode & 3U) {
    case 0: return true;
    case 1: return value == low;
    case 2: return value == low || (value > low && value < high);
    default: return value < low || value >= high;
    }
}

inline bool matches(const void *settings, Message input)
{
    constexpr std::size_t status_at = 0x18;
    constexpr std::size_t channel_at = 0x19;
    constexpr std::size_t note_at = 0x1B;
    constexpr std::size_t velocity_at = 0x1D;
    constexpr unsigned channel_shift = 2;
    constexpr unsigned note_shift = 4;
    constexpr unsigned velocity_shift = 6;
    const std::span filter{static_cast<const unsigned char *>(settings), velocity_at + 2};
    const unsigned flags = checked_item(filter, 0);
    const unsigned status = input.status;
    const unsigned wanted = checked_item(filter, status_at);
    if ((flags & 1U) != 0 && status != wanted &&
        !(status == song::status_note_off && wanted == song::status_note_on)) {
        return false;
    }
    const auto matches = [&](unsigned shift, unsigned value, std::size_t offset) {
        return matches_field(flags >> shift, value, checked_item(filter, offset),
                             checked_item(filter, offset + 1));
    };
    return matches(channel_shift, input.channel, channel_at) &&
           matches(note_shift, input.note, note_at) &&
           matches(velocity_shift, input.velocity, velocity_at);
}

}  // namespace transform
