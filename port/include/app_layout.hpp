/* Names for the application export. Keep the exact integer literal types used by
   Pure C's decompiled expressions. The loader's public constants are unsigned. */
#pragma once

#include <cstddef>
#include "song_format.hpp"

/* The MIDI page and the compatibility check share the frame slot.
   The MIDI page only draws. Its caller ignores D0 in this mode. */
inline short midi_panel_frame(int, int)
{
    draw_midi_panel_output();
    return 0;
}

#define ST_BAR_ONE 0x1e00
#define ST_TICK_MASK 0xfffff
#define ST_HEADER_BYTES 0x2c
#define ST_FIELD_BYTES 0xe

static_assert(ST_BAR_ONE == song::first_bar);
static_assert(ST_TICK_MASK == song::position_mask);
static_assert(ST_HEADER_BYTES == song::object_header_size);

/* The page table is indexed in bytes. At 0x101506 the first object supplies
   the position of the second, and word 1 selects the value in the data block.
   Words 2-3 and 5-6 have different interpretations for different field kinds. */
struct PageField {
    be<short> source_object;
    be<short> data_offset;
    be<short> parameters[2];
    be<short> target_object;
    be<short> format;
    be<short> kind;
};
/* Names for the byte displacements used by the 68000 instructions. */
enum PageFieldOffset : int {
    ST_FIELD_DATA = 2,
    ST_FIELD_PARAM_1 = 4,
    ST_FIELD_PARAM_2 = 6,
    ST_FIELD_TARGET = 8,
    ST_FIELD_FORMAT = 10,
    ST_FIELD_KIND = 0xc,
};
static_assert(sizeof(PageField) == ST_FIELD_BYTES);
static_assert(offsetof(PageField, data_offset) == ST_FIELD_DATA);
static_assert(offsetof(PageField, parameters[0]) == ST_FIELD_PARAM_1);
static_assert(offsetof(PageField, parameters[1]) == ST_FIELD_PARAM_2);
static_assert(offsetof(PageField, target_object) == ST_FIELD_TARGET);
static_assert(offsetof(PageField, format) == ST_FIELD_FORMAT);
static_assert(offsetof(PageField, kind) == ST_FIELD_KIND);

/* These are writable views. Always use the current loader pointer, even
   after a service call changes it. Preserve the signedness at each access. */
#define ST_EVENT_TICK (*(be<int> *)ldr_event_position_ptr)
#define ST_EVENT_CURSOR (*(be<int> *)ldr_event_cursor_ptr)
#define ST_CURSOR_BITS (*(be<undefined4> *)ldr_event_cursor_ptr)
#define ST_EVENT_VELOCITY (*(be<short> *)ldr_decoded_velocity_ptr)
#define ST_EVENT_STATUS (*(be<ushort> *)ldr_decoded_status_ptr)
#define ST_EVENT_FLAGS (*(be<short> *)ldr_decoded_flags_ptr)
#define ST_EVENT_NOTE (*(be<short> *)ldr_decoded_note_ptr)
#define ST_MOVE_DEPTH (*(be<undefined2> *)ldr_move_depth_ptr)
#define ST_RUN_FLAGS (*(be<short> *)ldr_run_flags_ptr)
#define ST_RECORDING (*(be<short> *)ldr_recording_ptr)
#define ST_SONG_TICK (*(be<int> *)ldr_song_position_ptr)

/* The same loader word may be decoded as signed data or used as a
   bit pattern. Preserve the access type used in each ST expression. */
#define ST_EVENT_STATUS_SIGNED (*(be<short> *)ldr_decoded_status_ptr)
#define ST_EVENT_PORT (*(be<short> *)ldr_decoded_port_ptr)
#define ST_STATUS_BITS (*(be<undefined2> *)ldr_decoded_status_ptr)
#define ST_PORT_BITS (*(be<undefined2> *)ldr_decoded_port_ptr)
#define ST_NOTE_BITS (*(be<undefined2> *)ldr_decoded_note_ptr)
#define ST_VELOCITY_BITS (*(be<undefined2> *)ldr_decoded_velocity_ptr)
#define ST_FLAGS_BITS (*(be<undefined2> *)ldr_decoded_flags_ptr)
#define ST_TICK_BITS (*(be<undefined4> *)ldr_event_position_ptr)
#define ST_EVENT_POSITION (*(be<long> *)ldr_event_position_ptr)
#define ST_EVENT_ADDRESS (*(be<long> *)ldr_event_cursor_ptr)
#define ST_SONG_POSITION (*(be<long> *)ldr_song_position_ptr)
#define ST_EVENTS_END (*(be<int> *)ldr_events_end_ptr)
#define ST_MEMORY_LIMIT (*(be<int> *)ldr_mem_limit_ptr)
#define ST_LOADER_STATUS (*(be<undefined2> *)ldr_svc11)
#define ST_TEMPO (*(be<short> *)ldr_tempo_ptr)
#define ST_CURRENT_TRACK (*(be<short> *)ldr_current_track_ptr)
#define ST_CURRENT_PATTERN (*(be<short> *)ldr_current_pattern_ptr)
#define ST_SYNC_MODE (*(be<ushort> *)ldr_sync_mode_ptr)
#define ST_SOLO_SLOT (*(be<ushort> *)ldr_solo_slot_ptr)
#define ST_CLICK_TICKS (*(be<short> *)ldr_click_ticks_ptr)

/* Trap 8, service 0x12. The base is 0x4A02E in the loader. */
#define ST_EXTERNAL_SYNC (*(be<short> *)ldr_svc12)
#define ST_EXTERNAL_SYNC_BITS (*(be<undefined2> *)ldr_svc12)
#define ST_RELOCATE_FLAGS (*(be<undefined2> *)ldr_svc12_0A_ptr)
#define ST_END_NOTES_REQUEST (*(be<short> *)ldr_end_notes_request_ptr)
#define ST_PUNCHED_IN (*(be<undefined2> *)ldr_punched_in_ptr)
#define ST_CYCLE_FLAGS (*(be<ushort> *)ldr_cycle_flags_ptr)
#define ST_LOADER_REQUEST (*(be<undefined2> *)ldr_svc12_2E_ptr)
#define ST_32_TRACKS (*(be<short> *)ldr_thirty_two_tracks_ptr)
#define ST_CLICK_ENABLED (*(be<undefined2> *)ldr_click_on_ptr)
#define ST_DOUBLE_RATE (*(be<short> *)ldr_svc12_74_ptr)
#define ST_FRAME_FORMAT (*(be<short> *)ldr_svc12_82_ptr)
#define ST_PREVIEW_OBJECT (*(be<short> *)ldr_preview_object_ptr)
