/* Effects of the track parameters on a single note. */
#pragma once

#include <algorithm>
#include <array>
#include "song_format.hpp"

namespace track {

inline constexpr int highest_note = 127;
inline constexpr int octave = 12;

/* FUN_000445DE / FUN_000445E8: a transposed note back into 0-127, by octaves */
inline int fold_note(int note, int transpose_byte)
{
    constexpr unsigned top_bit = 0x80;
    while (note > highest_note || note < 0)
        note += (static_cast<unsigned>(transpose_byte) & top_bit) != 0 ? octave : -octave;
    return note;
}

inline int transposed(int note, int amount, unsigned char amount_byte)
{
    note += amount;
    return note > highest_note || note < 0 ? fold_note(note, amount_byte) : note;
}

/* 0x44AFC: the track's compression / expansion of a note-on velocity, then its velocity offset */
inline int track_velocity(song::ObjectHeader header, int velocity)
{
    constexpr int fixed = 4;
    constexpr int fixed_velocity = 0x40;
    constexpr int highest_velocity = 0x7F;
    constexpr std::array<int, 6> add = { 0x00, 0x20, 0x30, 0x38, 0x3C, 0x3E };
    constexpr std::array<int, 4> subtract = { 0x00, 0x40, 0xC0, 0xFF };
    const int compress = header.compression();
    if (compress == fixed)
        velocity = fixed_velocity;
    else if (compress > 0 && compress < static_cast<int>(add.size()))
        velocity = (velocity >> compress) + add.at(static_cast<std::size_t>(compress));
    else if (compress < 0 && compress > -static_cast<int>(subtract.size()))
        velocity = (velocity << -compress) - subtract.at(static_cast<std::size_t>(-compress));
    return std::clamp(velocity + header.velocity(), 1, highest_velocity);
}

inline bool outside_note_range(song::ObjectHeader header, unsigned char note)
{
    return header.highest_note() != 0 && (note > header.highest_note() || note < header.lowest_note());
}

}  // namespace track
