/* Common loader accessors for the slot scheduler and its special events. */
#pragma once

#include <cstdint>

#include "creator.h"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"

namespace slot_midi {

inline constexpr std::uint32_t never = 0x7FFFFFFFU;      /* slot time: no event */
inline constexpr unsigned top_bit = 0x80;               /* of a byte */

inline song::Event write_position() { return song::Event(loader_pointer(loader_var::write_pointer)); }
inline bool write_position_below_limit() { return loader_long(loader_var::write_pointer) < loader_long(loader_var::write_limit); }
inline void clear_running_status() { loader_byte(loader_var::running_status) = 0; }

/* 0x456C6 leaves the time and channel intact. */
inline void mark_deleted(song::Event event)
{
    event.byte(1) &= song::channel_mask;
    event.byte(0) = song::data_mask;
    event.byte(4) = 0;
}

void chase_user_data(int slot, song::ObjectHeader header, song::Event event);
void send_chased_user_data(bool keep);
void chase_control(song::Event event);
void send_chased_controls(bool keep);
void control_event(song::Event event, bool from_record_slot);
void transform_input(song::Event event, unsigned port);
void send_extension(song::Event event);
void send_sysex(song::Event &event);
void pseudo_event(int slot, song::ObjectHeader header, song::Event &event);
void select_pattern_for_column(int slot, song::Event &event, int column, unsigned pattern);
void change_track_mute(int slot, int value, bool muted);   /* track_slots.c */

}  // namespace slot_midi
