/* Addresses of the C-Lab loader's variables (0x40000-0x4BFFF) that the port's loader, sequencer and AES code read
   and write through loader_memory.hpp. One name per address: some variables serve several purposes in the
   loader, the comment names the other uses. Collected from the files of src/win (C++ Core Guidelines work,
   tools\guidelines-addresses.ps1). */
#ifndef LOADER_ADDRESSES_HPP
#define LOADER_ADDRESSES_HPP

#include <cstdint>

namespace loader_var {

inline constexpr std::uint32_t taps_left = 0x40CCAU;   /* word in the loader's code: taps still to come (svc 0x18 clears it) */
inline constexpr std::uint32_t first_tap = 0x40CCCU;   /* long: _hz_200 at the first tap */
inline constexpr std::uint32_t last_tap = 0x40CD0U;   /* long: _hz_200 at the last tap */
inline constexpr std::uint32_t port_table = 0x419D0U;   /* 8 longs: the port routines' 68000 addresses */
inline constexpr std::uint32_t reset_table = 0x48D1EU;   /* per channel: D0 00, E0 00 40, B0 01 00, B0 40 00, B0 7B 00 */
inline constexpr std::uint32_t notes_off_table = 0x48D29U;   /* per channel: B0 7B 00 (all notes off), FF ends */
inline constexpr std::uint32_t program_table = 0x49382U;   /* 96 bytes: port * 16 + channel, bit 7 = sent */
inline constexpr std::uint32_t user_values = 0x49442U;    /* eight tables of 6 ports x 16 channels */
inline constexpr std::uint32_t requested_pattern = 0x4A096U;    /* word, P_USER 31..34 */
inline constexpr std::uint32_t arrange_depth = 0x4A12AU;        /* word, nested pattern changes */
inline constexpr std::uint32_t active_column = 0x4A2ECU;        /* pointer to the current column offset */
inline constexpr std::uint32_t volume_table = 0x493E2U;
inline constexpr std::uint32_t status_word = 0x49F86U;   /* error code for the program (svc 0x11) */
inline constexpr std::uint32_t tempo = 0x49F88U;   /* word: tempo * 100, 0..25000 */
inline constexpr std::uint32_t solo_slot = 0x49F8EU;   /* word: != 0 = only this slot plays */
inline constexpr std::uint32_t sync_mode_word = 0x49F92U;   /* word: high byte 0, low byte = SYNC_FLAGS */
inline constexpr std::uint32_t clock_flags = 0x49F93U;   /* byte bit 0: tempo following (countdown 0x4A004); also used as sync_flags */
inline constexpr std::uint32_t decoded = 0x49F94U;   /* word: status | channel; also used as decoded_status */
inline constexpr std::uint32_t decoded_note = 0x49F97U;   /* byte: note (low byte of word 0x49F96) */
inline constexpr std::uint32_t decoded_velocity = 0x49F98U;   /* word: velocity */
inline constexpr std::uint32_t decoded_flags = 0x49FA0U;   /* word: 0 = 6-byte event, else extension flags */
inline constexpr std::uint32_t decoded_port = 0x49FA2U;   /* word: port */
inline constexpr std::uint32_t click_ticks = 0x49FA4U;   /* word: ticks between clicks */
inline constexpr std::uint32_t column_off = 0x49FACU;   /* 4 words: column switched off */
inline constexpr std::uint32_t record_base = 0x49FB8U;   /* word: slot of track 1 (1) */
inline constexpr std::uint32_t clock_ticks = 0x49FBAU;   /* word: ticks per MIDI clock (8 at 192 per quarter) */
inline constexpr std::uint32_t no_transpose = 0x49FC0U;   /* word: channels the column transpose leaves alone */
inline constexpr std::uint32_t last_length = 0x49FCAU;   /* word: length of the last message written; also used as list_changed */
inline constexpr std::uint32_t tempo_bpm = 0x49FDEU;   /* word: low byte = whole BPM, the value of the event */
inline constexpr std::uint32_t tempo_bpm_byte = 0x49FDFU;   /* byte: whole BPM of the tempo */
inline constexpr std::uint32_t step_input_top = 0x49FE5U;   /* byte: highest status that counts as an outside step */
inline constexpr std::uint32_t follow_negative = 0x49FE6U;   /* word: < 0 = slow down when no steps come */
inline constexpr std::uint32_t follow_steps = 0x49FE8U;   /* word: ticks per outside step */
inline constexpr std::uint32_t follow_shift = 0x49FEAU;   /* word: tempo change = steps << shift */
inline constexpr std::uint32_t note_click = 0x49FEEU;   /* byte: click on the sound chip at each note */
inline constexpr std::uint32_t follow_click = 0x49FEFU;   /* byte: click on the sound chip at each step */
inline constexpr std::uint32_t note_taps = 0x49FF2U;   /* word: taps that start the song (0 = the first note) */
/* byte bit 1: an outside step moves one tick only; also used as follow_one_step */
inline constexpr std::uint32_t tempo_options = 0x49FF9U;
inline constexpr std::uint32_t follow_count = 0x4A004U;   /* word: ticks left until the next outside step or MIDI clock */
inline constexpr std::uint32_t missed_ticks = 0x4A00AU;   /* word: ticks lost while the clock was held */
inline constexpr std::uint32_t selected_object = 0x4A026U;   /* object chosen by svc 0x19 / 0x28 */
inline constexpr std::uint32_t running_status = 0x4A02CU;   /* byte: cleared when the port changes */
inline constexpr std::uint32_t external_sync = 0x4A02EU;   /* word: Unitor/Export sync (svc 0x12 block) */
inline constexpr std::uint32_t clock_hold = 0x4A030U;   /* byte bit 0: clock held (the MIDI input routines set it) */
inline constexpr std::uint32_t run_flags = 0x4A032U;   /* byte bit 0: song position runs; also used as run_state, run_request */
inline constexpr std::uint32_t locate_flags = 0x4A033U;   /* byte: bit 0 a locate wants the song position re-set */
inline constexpr std::uint32_t play_algorithm = 0x4A034U;   /* word: Play Algorithm menu toggle, svc_12 + 6 */
/* 1 while song memory is being moved, 0x0B after; also used as edit_state, play_errors */
inline constexpr std::uint32_t relocate_flags = 0x4A038U;
inline constexpr std::uint32_t relocate_busy = 0x4A039U;   /* byte: svc 0x27 waits until it is 0 */
/* word: the program's request to end sounding notes (play_routine.c, end_notes_request) */
inline constexpr std::uint32_t preview_track = 0x4A03AU;
inline constexpr std::uint32_t recording = 0x4A03CU;   /* word: recording (set by the program) */
inline constexpr std::uint32_t punched_in = 0x4A03EU;   /* word: autodrop between the locators */
inline constexpr std::uint32_t not_recording = 0x4A040U;   /* nesting count of deletes; also used as move_depth */
inline constexpr std::uint32_t request_flags = 0x4A042U;   /* bit 0: object 1 was rebuilt; also used as changed_flags */
inline constexpr std::uint32_t request_preview = 0x4A044U;   /* word: play the cursor event (0xF0: the editor's request) */
inline constexpr std::uint32_t data_on_hold = 0x4A048U;   /* word: data bytes of a message still incomplete */
inline constexpr std::uint32_t cycle_flags = 0x4A04AU;   /* word: bit 0 cycle, bit 1 autodrop */
inline constexpr std::uint32_t stopped_note = 0x4A053U;   /* byte: 1 after a stop */
/* PC-relative reads use the extension word address on the 68000.
   0x46A9E + 0x35BC is the signed base for an arrange column.
   0x46308 + 0x3D54 is the separate request word cleared at 0x4630E. */
inline constexpr std::uint32_t transpose_base = 0x4A05AU;
inline constexpr std::uint32_t loader_request = 0x4A05CU;
inline constexpr std::uint32_t stop_request = 0x4A062U;   /* word: 1 = MIDI stop ended a recording (for the program) */
inline constexpr std::uint32_t external_merge = 0x4A06AU;   /* word */
inline constexpr std::uint32_t record_merge = 0x4A06CU;   /* word */
inline constexpr std::uint32_t control_port_on = 0x4A06EU;   /* word: send control bytes (FUN_00047CC2) */
/* word: follow MIDI start/stop and song position pointers; also used as follow_start */
inline constexpr std::uint32_t follow_spp = 0x4A070U;
inline constexpr std::uint32_t thirty_two = 0x4A072U;   /* word: 32 tracks per pattern */
inline constexpr std::uint32_t click_on = 0x4A074U;   /* word: metronome on */
inline constexpr std::uint32_t midi_click_on = 0x4A076U;   /* word: the metronome also as a MIDI note */
inline constexpr std::uint32_t click_port = 0x4A078U;   /* word: its port (bits 4-6) and channel */
inline constexpr std::uint32_t click_note = 0x4A07AU;   /* word */
inline constexpr std::uint32_t click_velocity = 0x4A07CU;   /* byte: port code for control bytes; also used as control_port */
inline constexpr std::uint32_t buffer_slot = 0x4A07EU;   /* word: a slot whose notes end after the ticks */
inline constexpr std::uint32_t other_time_on = 0x4A080U;   /* word; also used as lag_cleared */
inline constexpr std::uint32_t buffer_request = 0x4A082U;   /* word: set up the record buffer at the next note */
inline constexpr std::uint32_t start_sent = 0x4A098U;   /* byte bit 0: start sent / tempo event due */
inline constexpr std::uint32_t sync_state = 0x4A09AU;   /* byte: bit 0 sync runs, bit 1 new position, bit 2 busy; also used as sync_flags */
/* word: two ticks per interrupt carry at low tempos; also used as double_position */
inline constexpr std::uint32_t double_rate = 0x4A0A2U;
inline constexpr std::uint32_t follow_total = 0x4A0ACU;   /* word: sum of outside steps (+8 each) */
inline constexpr std::uint32_t timer_table = 0x4A0B0U;   /* word: timer table for SYNC_FLAGS bit 5 */
inline constexpr std::uint32_t play_disabled = 0x4A0BAU;   /* word: != 0 = the play routine does nothing */
inline constexpr std::uint32_t sort_busy = 0x4A0BBU;   /* bit 0 set while svc 0x30 sorts */
inline constexpr std::uint32_t timer_source = 0x4A0BDU;   /* byte bit 0: external-sync routine 0x458AE */
inline constexpr std::uint32_t phase_step = 0x4A0BEU;   /* word: added to the phase every interrupt */
inline constexpr std::uint32_t phase = 0x4A0C2U;   /* word: carry = one tick */
inline constexpr std::uint32_t phase_step_copy = 0x4A0C6U;   /* word */
inline constexpr std::uint32_t tempo_scale = 0x4A0D4U;   /* word: phase step = tempo * scale / 10000 */
inline constexpr std::uint32_t sort_descending = 0x4A0D8U;   /* word: events at one position sorted by falling note */
inline constexpr std::uint32_t send_pointer = 0x4A0DAU;   /* word: send the song position pointer */
inline constexpr std::uint32_t timer_constant = 0x4A0DEU;   /* word: set with the timer table (read by the program) */
inline constexpr std::uint32_t pending_ticks = 0x4A0E8U;   /* word: ticks the play routine has not handled yet; also used as cursor_word */
inline constexpr std::uint32_t lag_check = 0x4A0FCU;   /* word: lag check running */
inline constexpr std::uint32_t step_scale_on = 0x4A101U;   /* byte bit 0: scale the phase step by 0x4A102 */
inline constexpr std::uint32_t step_scale = 0x4A102U;   /* word: / 0x200, negative = off */
inline constexpr std::uint32_t last_punch = 0x4A122U;   /* word: PUNCHED_IN at the last tick */
inline constexpr std::uint32_t activity = 0x4A126U;   /* word: counts down with every byte (port A only) */
inline constexpr std::uint32_t skip_bytes = 0x4A128U;   /* word: data bytes still to drop (port A only) */
inline constexpr std::uint32_t sysex_state = 0x4A12CU;   /* word */
inline constexpr std::uint32_t before_list = 0x4A142U;   /* byte bit 0: the sync is before the first point / past */
inline constexpr std::uint32_t two_ticks = 0x4A144U;   /* word: 1 = each carry is two ticks (tempo above 144) */
inline constexpr std::uint32_t follow_step = 0x4A146U;   /* word: outside steps since the last tick */
/* long: LOADER_VARS 0x10, moved on by the tick; also used as song_position_addr */
inline constexpr std::uint32_t song_position = 0x4A164U;
inline constexpr std::uint32_t play_position = 0x4A16CU;   /* long: position the play routine has reached */
inline constexpr std::uint32_t event_position = 0x4A170U;   /* LOADER_VARS 0x1C: position of the decoded event */
inline constexpr std::uint32_t event_cursor = 0x4A174U;   /* LOADER_VARS 0x20: current event */
inline constexpr std::uint32_t sort_end = 0x4A1A4U;   /* LOADER_VARS 0x50: where the last sort stopped */
inline constexpr std::uint32_t sync_position = 0x4A1A8U;   /* long */
inline constexpr std::uint32_t sync_step = 0x4A1ACU;   /* long */
inline constexpr std::uint32_t point = 0x4A1B0U;   /* long: the next tempo point (pointer) */
inline constexpr std::uint32_t last_sync = 0x4A1B4U;   /* long: sync position of the point passed last */
inline constexpr std::uint32_t next_sync = 0x4A1B8U;   /* long: sync position of the next point (also 0x4A1F4) */
inline constexpr std::uint32_t list_start = 0x4A1BCU;   /* long: first event of object 5 */
inline constexpr std::uint32_t list_search = 0x4A1C0U;   /* long: where svc lookups start */
inline constexpr std::uint32_t write_pointer = 0x4A1E0U;   /* long: record write pointer; also used as events_end */
inline constexpr std::uint32_t object_0_address = 0x4A1E8U;
inline constexpr std::uint32_t next_sync_copy = 0x4A1F4U;
inline constexpr std::uint32_t follow_position = 0x4A238U;   /* long: song position at the last outside step */
inline constexpr std::uint32_t pre_roll = 0x4A240U;   /* long: added to the left locator when cycling */
inline constexpr std::uint32_t other_time = 0x4A2F4U;   /* long */
inline constexpr std::uint32_t next_due = 0x4A2F8U;   /* long: earliest slot time */
inline constexpr std::uint32_t tempo_event_wait = 0x4A304U;   /* word: clocks until the next tempo event (mode 0xA3) */
inline constexpr std::uint32_t default_header_ptr = 0x4A30EU;   /* stored in the song header at 0x3D8 */
inline constexpr std::uint32_t slot_time = 0x4A36EU;   /* longs: absolute position of the next event, 0x7FFFFFFF none */
inline constexpr std::uint32_t slot_event = 0x4A47EU;   /* longs: event pointer */
inline constexpr std::uint32_t slot_42_event = 0x4A586U;   /* long: event pointer of slot 0x42 */
inline constexpr std::uint32_t record_slot_event = 0x4A58AU;   /* long: event pointer of slot 0x43 (0x4A47E + 4 * 0x43) */
inline constexpr std::uint32_t slot_object = 0x4A58EU;   /* longs: object number */
inline constexpr std::uint32_t slot_offset = 0x4A69EU;   /* longs: added to the event positions */
inline constexpr std::uint32_t column_offset = 0x4A7F4U;   /* 4 longs: position offset per arrange column */
inline constexpr std::uint32_t column_transpose = 0x4A804U;   /* 4 longs (word used): transpose per column */
inline constexpr std::uint32_t column_mutes = 0x4A814U;   /* 4 longs (word used): muted tracks per column */
inline constexpr std::uint32_t slot_velocity = 0x4A824U;   /* words: last note-on velocity per slot */
inline constexpr std::uint32_t ghost_slots = 0x4A934U;   /* bytes: slots playing the record buffer as a ghost, 0 ends */
inline constexpr std::uint32_t track_ports = 0x4A9C4U;   /* longs: port routine per channel/track (FUN_00047C8E) */

/* added by hand while converting src/win/sequencer/track_slots.c */
inline constexpr std::uint32_t current_pattern = 0x49F8CU;        /* word */
inline constexpr std::uint32_t preview_object = 0x49FA6U;         /* word: the object whose port and channel a preview uses */
inline constexpr std::uint32_t preview_length = 0x49FA8U;         /* word: ticks a previewed note sounds */
inline constexpr std::uint32_t record_track_channel = 0x49FB4U;   /* word */
inline constexpr std::uint32_t record_track_slot = 0x49FB6U;      /* word */
inline constexpr std::uint32_t unitor_value = 0x49FFBU;           /* byte: P_USER 25 */
inline constexpr std::uint32_t tempo_override = 0x4A046U;         /* word: cleared when a tempo event sets the tempo */
inline constexpr std::uint32_t chord_preview = 0x4A050U;          /* word: preview all events at the cursor position */
inline constexpr std::uint32_t take_counter = 0x4A05EU;           /* word: 0-15 */
inline constexpr std::uint32_t slots_changed = 0x4A090U;          /* word */
inline constexpr std::uint32_t preview_ticks = 0x4A09CU;          /* word: counts down, then the preview's notes end */
inline constexpr std::uint32_t program_chase_on = 0x4A09FU;       /* byte bit 0 */
inline constexpr std::uint32_t volume_chase_on = 0x4A0A1U;        /* byte bit 0 */
inline constexpr std::uint32_t ghost_request = 0x4A0B9U;          /* byte bit 0: find the ghost slots again */
inline constexpr std::uint32_t record_channel = 0x4A0CEU;         /* word */
inline constexpr std::uint32_t thru_channel = 0x4A0D0U;           /* word */
inline constexpr std::uint32_t pattern_mutes = 0x4A12EU;          /* word: muted tracks 1-16 of the current pattern */
inline constexpr std::uint32_t no_chase = 0x4A13EU;               /* word: no chase after this locate (cycle, keep) */
inline constexpr std::uint32_t pattern_mutes_high = 0x4A140U;     /* word: muted tracks 17-32 */
inline constexpr std::uint32_t write_limit = 0x4A158U;            /* long: the record write pointer's limit */
inline constexpr std::uint32_t ghost_list_position = 0x4A1ECU;    /* long */
inline constexpr std::uint32_t song_change_event = 0x4A258U;      /* long: the P_USER 20 event (the program acts on it) */
inline constexpr std::uint32_t earlier_take = 0x4A2F0U;           /* long: slot 0x42's events (takes recorded before) */
inline constexpr std::uint32_t slot_note_flags = 0x4A7AEU;        /* bytes per slot */
inline constexpr std::uint32_t merge_event_size = 0x4A7F2U;       /* word */
inline constexpr std::uint32_t ghost_table = 0x4A97AU;            /* bytes per slot: the slot plays the record buffer */

/* added by hand while converting src/win/sequencer/play_routine.c */
inline constexpr std::uint32_t omni_off_list = 0x48D2DU;          /* MIDI list: omni off, poly */
inline constexpr std::uint32_t omni_on_list = 0x48D34U;           /* MIDI list: omni on */
inline constexpr std::uint32_t full_volume_list = 0x48D38U;       /* MIDI list: volume 127 */
inline constexpr std::uint32_t current_track = 0x49F8AU;          /* word */
inline constexpr std::uint32_t clock_byte = 0x49FBCU;             /* word: the MIDI clock byte (0xF8), < 0x80 = none */
inline constexpr std::uint32_t tempo_source = 0x49FC6U;           /* byte: cleared when the program's tempo is taken */
inline constexpr std::uint32_t preview_marker = 0x4A006U;         /* word: -2 before the preview's tick (0x4629C) */
/* word: ticks to the next MIDI clock, negative = clocks owed (count-in) */
inline constexpr std::uint32_t clock_counter = 0x4A00EU;
/* word: port A's next message byte (recorder.c); 1 = no message is coming in */
inline constexpr std::uint32_t port_a_byte_count = 0x4A010U;
inline constexpr std::uint32_t clock_reload = 0x4A0A4U;           /* word: ticks per MIDI clock, the counter's start value */
inline constexpr std::uint32_t pointer_source = 0x4A1CCU;        /* pointer request base, then the first result */
inline constexpr std::uint32_t pointer_second = 0x4A1DCU;        /* result from the next 64K bank */
inline constexpr std::uint32_t request_event = 0x409F8U;         /* message for the RMG data request */
inline constexpr std::uint32_t pointer_request = 0x4A0A6U;        /* word: request 0x46044 (pointers 0x4A1CC/0x4A1DC) */
inline constexpr std::uint32_t cycle_no_chase = 0x4A0E4U;         /* byte: no_chase for the jump back of a cycle */
inline constexpr std::uint32_t port_speed = 0x4A124U;             /* word: the MIDI ACIA's speed count (fast enough: >= 0x28) */
inline constexpr std::uint32_t table_base = 0x4A130U;             /* long: base of the program's word table (0x4617A) */
inline constexpr std::uint32_t song_tempo_on_start = 0x4A131U;    /* byte: svc 0x27 at bar 1 takes the song's tempo */
inline constexpr std::uint32_t table_offset = 0x4A134U;           /* long: added to table_base */
inline constexpr std::uint32_t data_request = 0x4A13AU;           /* word: > 0 a data request to send, -1 waiting for the answer */
inline constexpr std::uint32_t data_request_ticks = 0x4A13CU;     /* word: ticks left for the answer */
inline constexpr std::uint32_t control_chase_on = 0x4A0A9U;       /* byte bit 0 */
inline constexpr std::uint32_t locate_event_offset = 0x4A2A4U;   /* long, offset for P_USER 17/18 */
inline constexpr std::uint32_t control_mode = 0x49FCCU;           /* word: control recording and playback */
inline constexpr std::uint32_t control_deltas = 0x4AE92U;         /* signed words, one per control */
inline constexpr std::uint32_t notation_count = 0x4A120U;         /* word: 0x44900 object scan */
inline constexpr std::uint32_t transform_offsets = 0x40FD4U;      /* longs: rule offsets within object 7 */
inline constexpr std::uint32_t incoming_sysex = 0x4A2B4U;         /* pointer to a received SysEx event */
inline constexpr std::uint32_t object_7_address = 0x4A218U;       /* long */
inline constexpr std::uint32_t sync_start_position = 0x4A234U;    /* long: the sync position that starts the song */
inline constexpr std::uint32_t tick_hook = 0x4A244U;              /* long: a routine called every tick (RMG) */
inline constexpr std::uint32_t left_locator = 0x4A254U;           /* long: the left locator, counted from bar 1 */
inline constexpr std::uint32_t locate_seen = 0x4A298U;            /* long: set to 1 by a locate when 0 */
inline constexpr std::uint32_t cycle_hook = 0x4A2A8U;             /* long: a routine called at the locators (RMG) */
inline constexpr std::uint32_t send_list = 0x4A2B8U;              /* long: a MIDI list of the program (request 10) */
inline constexpr std::uint32_t sync_high_water = 0x4A2FCU;        /* long: the highest sync position seen */
inline constexpr std::uint32_t correct_countdown = 0x4A300U;      /* word: passes until the tempo list is corrected */
inline constexpr std::uint32_t unitor_port_bits = 0x4A302U;       /* word: Unitor/Export port bits to send (dropped) */

/* added by hand while converting src/win/sequencer/clock.c */
inline constexpr std::uint32_t tick_lag_max = 0x49FAAU;           /* word: largest lag of the play position seen */
inline constexpr std::uint32_t found_word = 0x49FC2U;             /* word: direct entry 1, the entry's word at +10 */
inline constexpr std::uint32_t found_byte = 0x49FC5U;             /* byte: direct entry 1, the entry's byte at +4, halved */
inline constexpr std::uint32_t follow_limit = 0x49FECU;           /* word: largest tempo change of an outside step */
inline constexpr std::uint32_t continue_count = 0x4A064U;         /* word: MIDI continue waits one clock first */
inline constexpr std::uint32_t start_count = 0x4A068U;            /* word: MIDI start waits one clock first */
inline constexpr std::uint32_t found_position = 0x4A1C4U;         /* long: direct entry 1, the entry's position */
inline constexpr std::uint32_t found_long = 0x4A1C8U;             /* long: direct entry 1, the entry's long at +6 */
inline constexpr std::uint32_t note_step_count = 0x4A8A8U;        /* word: + 7 per note from MIDI in */

/* added by hand while converting src/win/loader */
inline constexpr std::uint32_t keep_busy = 0x4A150U;              /* byte bit 0: svc 0x0B (keep the recording) is running */

inline constexpr std::uint32_t midi_byte_hook = 0x41BCCU;         /* long: a routine called for each MIDI byte (svc 0x36) */
inline constexpr std::uint32_t second_task = 0x4ABA2U;             /* svc 0x34 */
inline constexpr std::uint32_t second_task_message = second_task + 0x72;
inline constexpr std::uint32_t score_task = 0x4AAFAU;             /* the score task's block (svc 0x2D) */
inline constexpr std::uint32_t score_task_message = 0x4AB6CU;     /* word: score_task + 0x72, the message of svc 0x2E */
inline constexpr std::uint32_t score_task_memory_end = 0x4AB8AU;  /* long: score_task + 0x90, the end of the task's memory */
/* NOTATOR.FTN's memory on the ST, from the first free byte after the program's Malloc(4) to the end it notes in
   score_task + 0x90: in Hatari the program then pads its Malloc(10) block with Malloc(0x16E48) up to that end
   (init_memory, 0x12E194), so the end lies 0x16E48 - 10 bytes behind that block. (Its header asks for 0x14BD2:
   basepage, TEXT, DATA, BSS; the rest is what the task takes for itself.) */
inline constexpr std::uint32_t score_task_memory_bytes = 0x16E3EU;

inline constexpr std::uint32_t notes_off_slot = 0x4A00CU;         /* word: the slot whose notes a request ended last (0xFF: none) */
inline constexpr std::uint32_t object_restart = 0x4A056U;         /* word: != 0 = a slot starts its object again after such a request */

}  // namespace loader_var

#endif
