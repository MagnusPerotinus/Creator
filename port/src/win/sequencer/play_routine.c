/* The loader's play routine and transport services, translated from the loader's 68000 code
   (CREATOR.PRG; addresses in the comments, disassembly in Git 97c9a05:creator-work/logs/dis-loader-full.txt).

   The clock's tick (clock.c, 0x45A00) counts pending ticks; the first pending tick runs the play routine
   (0x45BF2-0x463B6), which works through every tick between its own position (loader_var::play_position) and
   the song position: relocation after a locate, start and stop, then per tick the metronome, the MIDI clock,
   cycle and autodrop at the locators, the events (track_slots.c) and the play position. Afterwards it handles
   the program's requests (0x46114-0x462BC).

   Also here: locate/start/stop (svc 0x27, svc 0x18, the transport keys of svc 0x0C), MIDI start/continue/stop
   and the song position pointer on the control port.

   Note on the disassembly: in "btst #n,(d16,PC)" the displacement word comes after the bit number, so the
   address is instruction + 4 + d16 (not + 2): 0x45AC2 btst #0,(0x456C,PC) tests 0x4A032. */
#include <cstddef>
#include <cstdint>

#include <windows.h>

#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

void loader_send_control(unsigned char byte);     /* loader_midi.c: FUN_00047CC2 */
void loader_send_byte(unsigned char byte);        /* loader_midi.c: FUN_00041B06 */
void midi_all_notes_off();                        /* loader_midi.c: FUN_00048952 */
void midi_reset_channels();                       /* loader_midi.c: FUN_00048930 */
void loader_wait_port_a_sent();                   /* loader_midi.c: FUN_000421C6 */
void loader_send_port_a_now(unsigned char byte);  /* loader_midi.c: FUN_00047CE8 */
void loader_send_on_port(int index, unsigned char byte);   /* loader_midi.c: FUN_00041A38.. */
void midi_send_list(uint32_t list);               /* loader_midi.c: FUN_00048966 */
void midi_send_list_at(const unsigned char *list);   /* loader_midi.c: FUN_0004897E */
void song_memory_refresh_end();                   /* song_memory.c: 0x465BC */
bool slots_send_request(int request);           /* track_slots.c: 0x40A64 */
void slots_reset();                               /* track_slots.c: FUN_000467C4 */
void slots_catch_up();                            /* track_slots.c: FUN_00046E36 */
void slots_play_tick();                           /* track_slots.c: FUN_0004776E */
void slots_preview_cursor();                      /* track_slots.c: 0x4621A */
void slots_preview_tick();                        /* track_slots.c: 0x462A4 */
uint32_t slots_play_object(int slot, unsigned object);   /* track_slots.c: FUN_000468CA */
void slots_record_take();                         /* track_slots.c: FUN_0004664E */
void slots_record_track(int which);               /* track_slots.c: FUN_00044584 */
void slots_end_all_notes();                       /* track_slots.c: FUN_00044B8C */
void slots_notes_off(int slot);                   /* track_slots.c: FUN_00044C3A */
void slots_thru();                                /* track_slots.c: FUN_00047736 */
void slots_find_ghosts();                         /* track_slots.c: FUN_00046D6A */
void slots_restart_slot(int slot);                /* track_slots.c: FUN_00046C98, FUN_00046F16 */
void clock_set_tempo(short tempo);                /* clock.c: 0x49F88 and FUN_00047266 */
void interrupt_lock();                            /* clock.c */
void interrupt_unlock();
double timer_a_rate();                            /* clock.c: interrupts a second, 0 while stopped */
int record_state();                               /* recorder.c: FUN_000465F8 */
void recorder_tempo_event(unsigned char *event);  /* recorder.c: FUN_000484CA */
void tempo_list_locate();                         /* tempo_list.c: FUN_0004859A */
void tempo_list_pass();                           /* tempo_list.c: FUN_000486DA */
void tempo_list_correct();                        /* tempo_list.c: FUN_00046446 */
void sound_chip_setup();                          /* sound_chip.c: FUN_000439F4 */
void midi_click();                               /* metronome.c */
void metronome_tick();
void midi_clock_tick();

long svc_18();

namespace {

namespace var = loader_var;

/* relocate_flags (byte 0x4A038) */
constexpr unsigned relocate_bit = 0x01;           /* a relocation is wanted (alone: the play routine is held) */
constexpr unsigned locate_bit = 0x02;             /* with relocate_bit: a locate request */
constexpr unsigned busy_bit = 0x04;               /* the relocation is being done */
constexpr unsigned keep_bit = 0x08;               /* keep the play position */
constexpr unsigned preview_bit = 0x20;            /* keep the preview track */
constexpr unsigned pre_roll_bit = 0x80;           /* count-in / pre-roll */
constexpr unsigned after_locate_mask = 0x63;      /* the bits a relocation leaves */

/* run_flags (byte 0x4A032) */
constexpr unsigned run_bit = 0x01;                /* the song position runs */
constexpr unsigned started_bit = 0x02;            /* the start was sent */
constexpr unsigned running = run_bit | started_bit;

/* sync_state (byte 0x4A09A) */
constexpr unsigned sync_runs_bit = 0x01;
constexpr unsigned sync_jumped_bit = 0x02;
constexpr unsigned sync_busy_bit = 0x04;

/* sync mode (byte 0x49F93, the low byte of sync_mode_word) */
constexpr unsigned tempo_follow_bit = 0x01;       /* following outside steps */
constexpr unsigned sync_follow_bit = 0x20;        /* the song follows a sync position */
constexpr unsigned sync_wait_bit = 0x80;
constexpr unsigned sync_mode_smpte = 0xA0;       /* sync_follow_bit | sync_wait_bit */
constexpr unsigned low_byte = 0xFF;

/* request_flags (byte 0x4A042) */
constexpr unsigned request_bit = 0x01;            /* the record slot back to object 1 */
constexpr unsigned refresh_bit = 0x02;            /* empty the record buffer first */
constexpr unsigned table_bit = 0x04;              /* object 1's header words from the program's table */

/* cycle_flags (word 0x4A04A) */
constexpr unsigned cycle_bit = 0x01;
constexpr unsigned autodrop_bit = 0x02;

/* MIDI */
constexpr unsigned char midi_sysex_start = 0xF0;
constexpr unsigned char midi_song_position = 0xF2;
constexpr unsigned char midi_start = 0xFA;
constexpr unsigned char midi_continue = 0xFB;
constexpr unsigned char midi_stop = 0xFC;
constexpr unsigned char midi_active_sensing = 0xFE;
constexpr unsigned midi_data_mask = 0x7F;
constexpr unsigned midi_data_bits = 7;
constexpr unsigned pointer_limit = 0x3FFF;        /* a song position pointer has 14 bits */

/* song header offsets */
constexpr std::size_t clock_start_offset = 0x08;  /* word: the MIDI clock counter's value at a locate */
constexpr std::size_t record_pre_roll_offset = 0x22;   /* word: ticks before the left locator when recording */
constexpr std::size_t stop_options_offset = 0x375;     /* byte: bit 1 reset the channels at a stop, bit 3 no
                                                          active sensing */
constexpr std::size_t left_locator_offset = 0x388;     /* long */
constexpr std::size_t right_locator_offset = 0x3B0;    /* long */
constexpr std::size_t song_tempo_offset = 0x3F0;       /* long: tempo * 10000 */
constexpr unsigned stop_resets_channels = 0x02;
constexpr unsigned stop_without_sensing = 0x08;
constexpr std::uint32_t song_tempo_divisor = 100;      /* to the loader's tempo * 100 */

constexpr int record_slot = 0x43;
constexpr unsigned record_object = 1;
constexpr unsigned object_7 = 7;
constexpr int port_count = 6;                     /* MIDI ports A-F */
constexpr int port_a_fast = 0x100;                /* port_speed: fast enough is >= 0x28 */
constexpr unsigned sixteenth_ticks = 0x30;        /* ticks of a sixteenth (a 4/4 bar is 0x300) */
constexpr unsigned sixteenth_ticks_double = 0x60; /* the same while double_rate is set */
constexpr std::uint32_t without_bit_0 = 0xFFFFEU; /* a position, its lowest bit ignored */
constexpr std::uint32_t bar_ticks = 0x300;        /* a bar of 4/4 */
constexpr std::uint32_t last_locate = 0xFFF00U;   /* svc 0x27 ignores positions from here on */
constexpr std::uint32_t shortest_cycle = 0xA0;    /* the locators must be further apart than this to cycle */
constexpr std::uint32_t sync_jump = 0x46;         /* the sync fell back by more than this: a new position */
constexpr int correct_first = 0x32;               /* passes until the first tempo list correction */
constexpr int correct_every = 0x46;
constexpr unsigned correct_scale_limit = 0x50;
constexpr int data_request_wait = 0x1F4;          /* ticks a data request waits for its answer (500) */
constexpr int guard_limit = 100000;               /* passes of the play routine in one call */
constexpr unsigned object_limit = 0x64F;          /* the last object number (the table has 0x650) */
constexpr unsigned tracks_mask = 0x1F;
constexpr unsigned pattern_shift = 4;             /* pattern p = objects (p + 1) * 16 .. */
constexpr unsigned bpm_scale = 100;               /* tempo values are BPM * 100 */
constexpr unsigned bpm_shift = 8;                 /* tempo_override < 0: the BPM in the high byte */
constexpr unsigned tempo_keeps_sign = 0x04;       /* tempo_override: bit 2 keeps bit 15 */
constexpr unsigned tempo_positive = 0x7FFF;
constexpr std::size_t conterm = 0x484;            /* TOS system variable: bit 1 = keys repeat */
constexpr unsigned conterm_repeat = 0x02;
constexpr std::uintptr_t cartridge_start = 0xFA0000U;   /* the ST's cartridge port */
constexpr std::uintptr_t cartridge_end = 0xFC0000U;

/* svc 0x27 (0x43D3E): the protection's checksum took about 7 VBLs (71.2 Hz) on the ST */
constexpr DWORD checksum_ms = 100;
constexpr int locate_wait_ms = 200;
constexpr int relocate_wait_ms = 1000;
constexpr long cycles_per_round = 28;             /* st_count_down: 68000 cycles of one round */
constexpr long cycles_per_ms = 8000;              /* the ST's 68000 runs at 8 MHz */

bool song_ready() { return song::base() != nullptr; }
std::uint32_t song_long(std::size_t offset) { return be_read32(song::at(offset)); }
std::uint16_t song_word(std::size_t offset) { return be_read16(song::at(offset)); }
bool control_port_sends_pointer()
{
    return loader_word(var::send_pointer) != 0 && loader_word(var::control_port_on) != 0;
}

/* ---- MIDI start / continue / stop on the control port ---- */

void send_start()                                 /* FUN_000473D2 */
{
    loader_set_bits(var::start_sent, 1);
    loader_byte(var::stopped_note) = 0;
    loader_send_control(loader_long(var::play_position) <= song::first_bar ? midi_start : midi_continue);
    /* (0x49FFB: FUN_00040F3E starts the Unitor/Export ports - no such hardware here, dropped) */
}

void send_stop()                                  /* FUN_0004732E */
{
    slots_end_all_notes();
    sound_chip_setup();                           /* FUN_000439F4: the sound chip set up again (it clicks) */
    midi_all_notes_off();
    const bool ready = song_ready();
    const unsigned options = ready ? *song::at(stop_options_offset) : 0U;
    if (ready && (options & stop_resets_channels) != 0) {
        midi_reset_channels();
    }
    loader_send_control(midi_stop);
    loader_wait_port_a_sent();
    loader_byte(var::running_status) = 0;
    if (ready && (options & stop_without_sensing) == 0) {   /* 0x47368: active sensing on every port */
        loader_send_port_a_now(midi_active_sensing);   /* (FUN_00047CE8 twice, then FUN_00047CFA counts how */
        loader_send_port_a_now(midi_active_sensing);   /* long the ACIA was busy: port_speed, which the preview */
        loader_send_port_a_now(midi_active_sensing);   /* request checks; here the ports are always fast) */
        loader_word(var::port_speed) = port_a_fast;
        for (int port = 1; port < port_count; port++) {   /* FUN_00041A46 .. FUN_00041A7E: ports B-F */
            loader_send_on_port(port, midi_active_sensing);
        }
    }
    loader_byte(var::stopped_note) = 1;
    /* (0x473AC: a check of the trace vector for the protection; 0x49FFB: FUN_00040F6C stops the Unitor/Export
       ports - dropped) */
}

/* ---- relocation (FUN_00047436): the play position follows a locate ---- */

void start_from_song_start()                      /* FUN_000475B6 */
{
    loader_set_bits(var::start_sent, 1);
    loader_byte(var::running_status) = 0;
    loader_long(var::play_position) = song::first_bar;
    unsigned run = loader_byte(var::run_flags);
    if (run == running) {                         /* running and started: stop, then start again */
        send_stop();
        run = run_bit;
    }
    if (run == run_bit) {
        loader_send_control(midi_start);
        loader_set_bits(var::run_flags, started_bit);
        loader_byte(var::stopped_note) = 0;
    } else if (control_port_sends_pointer()) {
        loader_send_control(midi_start);          /* start, stop and a pointer of 0 for the slaves */
        loader_send_control(midi_stop);           /* (two short waits 0x47632 between them) */
        loader_send_control(midi_song_position);
        loader_send_byte(0);
        loader_send_byte(0);
    }
}

/* FUN_0004764C: whole sixteenths of the clock counter (a count-in, or clocks owed) move the song position
   pointer the slaves get; the counter keeps the rest. The play position itself is not moved. */
std::uint16_t count_in_sixteenths(std::uint16_t sixteenths, unsigned sixteenth)
{
    const int counter = loader_word(var::clock_counter);
    if (counter == 0) {
        return sixteenths;
    }
    const unsigned value = counter < 0 ? static_cast<unsigned>(-counter) : static_cast<unsigned>(counter);
    if (value < sixteenth) {
        return sixteenths;
    }
    const unsigned whole = value / sixteenth;
    const int rest = static_cast<int>(value % sixteenth);
    if (counter > 0) {
        loader_word(var::clock_counter) = static_cast<std::int16_t>(rest);
        return static_cast<std::uint16_t>(sixteenths - whole);
    }
    loader_word(var::clock_counter) = static_cast<std::int16_t>(-rest);
    return static_cast<std::uint16_t>(sixteenths + whole);
}

/* the play position goes to the sixteenth at or before the song position; the slaves get it as a song
   position pointer (in sixteenths, 14 bits) */
void relocate_to_sixteenth(std::uint32_t position)
{
    const unsigned sixteenth = loader_word(var::double_rate) != 0 ? sixteenth_ticks_double : sixteenth_ticks;
    const auto sixteenths = static_cast<std::uint16_t>((position - song::first_bar + sixteenth) / sixteenth - 1);
    const unsigned pointer = count_in_sixteenths(sixteenths, sixteenth);
    if (pointer <= pointer_limit && control_port_sends_pointer()) {
        loader_send_control(midi_song_position);  /* FUN_000476BC: low 7 bits, then high 7 bits */
        loader_send_byte(static_cast<unsigned char>(pointer & midi_data_mask));
        loader_send_byte(static_cast<unsigned char>((pointer >> midi_data_bits) & midi_data_mask));
    }
    loader_long(var::play_position) = std::uint32_t{sixteenths} * sixteenth + song::first_bar;
}

void relocate()
{
    loader_word(var::taps_left) = 0;
    if (song_ready()) {                           /* FUN_0004740C: objects 0 and 7, slot 0x42's events */
        set_loader_pointer(var::object_0_address, song::object(0).address());
        set_loader_pointer(var::object_7_address, song::object(object_7).address());
    }
    loader_long(var::earlier_take) = loader_long(var::slot_42_event).get();   /* (the record take merges up to it) */
    loader_long(var::other_time) = loader_long(var::play_position).get();     /* 0x4743E */
    if (loader_has_bits(var::relocate_flags, keep_bit)) {      /* keep the play position */
        loader_byte(var::no_chase) = low_byte;
    } else {
        /* 0x47458 FUN_0004763C: the MIDI clock counter starts from the song header word 8 (through FUN_00043DDA;
           song_word here) on every locate - without it the clocks' phase to the song depended on the timing */
        if (song_ready()) {
            loader_word(var::clock_counter) = static_cast<std::int16_t>(song_word(clock_start_offset));
        }
        const std::uint32_t position = loader_long(var::song_position);
        if (position < song::first_bar) {         /* before bar 1: the count-in runs up to it */
            start_from_song_start();
            loader_long(var::play_position) = loader_long(var::song_position).get();
            loader_word(var::clock_counter) = static_cast<std::int16_t>(
                loader_word(var::clock_counter) + static_cast<std::int16_t>(song::first_bar - position));
        } else if ((position & without_bit_0) == song::first_bar && !loader_has_bits(var::relocate_flags, pre_roll_bit)) {
            start_from_song_start();
        } else {
            relocate_to_sixteenth(position);
        }
    }
    if (!loader_has_bits(var::relocate_flags, preview_bit)) {   /* 0x47550: bit 5 clear = no preview track */
        loader_word(var::preview_track) = 0;
    }
    loader_clear_bits(var::relocate_flags, preview_bit);
    slots_reset();                                /* FUN_000467C4 (track_slots.c) */
    if (loader_has_bits(var::locate_flags, 1)) {         /* 0x47562: a locate puts the song position on the play
                                                     position (unless counting in or following a sync) */
        loader_clear_bits(var::locate_flags, 1);
        if (!loader_has_bits(var::relocate_flags, pre_roll_bit) && !loader_has_bits(var::clock_flags, tempo_follow_bit)) {
            loader_long(var::song_position) = loader_long(var::play_position).get();
        }
    }
    slots_catch_up();                             /* FUN_00046E36 (track_slots.c) */
    loader_word(var::no_chase) = 0;
    if (loader_has_bits(var::relocate_flags, pre_roll_bit)) {   /* pre-roll */
        loader_word(var::other_time_on) = 1;
        loader_long(var::song_position) = loader_long(var::song_position) - loader_long(var::pre_roll);
    }
    loader_word(var::slots_changed) = 1;
}

/* ---- the program's requests (0x46114-0x462BC) ---- */

/* a big-endian word of the program's table at a byte offset */
std::uint16_t table_word(const unsigned char *table, std::ptrdiff_t offset)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the caller checked the table lies in song memory
    return be_read16(table + offset);
}

/* 0x4617A (request bit 2): four words of object 1's header (0x16-0x1C) from a word table the program sets up
   (its address = long table_base + long table_offset, read through FUN_00046E16), looked up with byte 6 and
   word 0x12 of the current track's object (FUN_00043FB4: object (pattern + 1) * 16 + track, as in svc_16) */
void header_words_from_table()
{
    constexpr std::ptrdiff_t table_before = 0x10000;   /* a second table lies this far below the first */
    constexpr std::ptrdiff_t table_size = 0x200;
    constexpr unsigned low_entry_mask = 0x3F;
    constexpr std::size_t word_16 = 0x16;
    constexpr std::size_t word_18 = 0x18;
    constexpr std::size_t word_1a = 0x1A;
    constexpr std::size_t word_1c = 0x1C;
    constexpr std::size_t first_key_offset = 6;

    const std::uint32_t base = loader_long(var::table_base);
    if (!song_ready() || base == 0) {
        return;                                   /* (no table set up) */
    }
    const std::uint32_t address = base + loader_long(var::table_offset).get();
    /* The program sets 0x800000 + 0x7B0000: the "table" is the cartridge port at 0xFB0000 (and 0xFA0000 below
       it) - reading $FB0000 + n puts n on the address lines, so these are four more questions to the dongle.
       As with the main program's other direct cartridge reads, nothing depends on the answers
       (the header words were never written before either), so they are left out. */
    if (address >= cartridge_start && address < cartridge_end) {
        return;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): an address the program set
    const auto *table = st_pointer(address);
    const auto *end = static_cast<const unsigned char *>(static_cast<void *>(loader_variables()->mem_end));
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the range check itself
    if (table - table_before < song::base() || table + table_size > end) {
        return;                                   /* (any other address: not in song memory either) */
    }
    const unsigned object = ((static_cast<unsigned>(loader_word(var::current_pattern)) + 1) << pattern_shift) +
                            (static_cast<unsigned>(loader_word(var::current_track)) & tracks_mask);
    if (object > object_limit) {
        return;
    }
    const song::ObjectHeader track = song::object(object);
    const song::ObjectHeader target = song::object(record_object);
    const auto first = static_cast<std::ptrdiff_t>(((static_cast<unsigned>(track.byte(first_key_offset)) + 1) & low_byte) * 2);
    const auto second = static_cast<std::ptrdiff_t>(((track.loop() + 1) & low_byte) * 2);
    const std::uint16_t word = table_word(table, first);
    be_write16(target.data(word_1a), word);
    be_write16(target.data(word_18), static_cast<std::uint16_t>(word | table_word(table, second)));
    be_write16(target.data(word_16), table_word(table, second));
    const std::ptrdiff_t low_entry = static_cast<std::ptrdiff_t>(static_cast<unsigned>(second) & low_entry_mask);
    be_write16(target.data(word_1c), static_cast<std::uint16_t>(table_word(table, low_entry - table_before) & low_byte));
}

void handle_requests()
{
    if (!loader_has_bits(var::request_flags, request_bit)) {
        return;
    }
    if (loader_has_bits(var::request_flags, refresh_bit) && loader_word(var::port_a_byte_count) == 1 &&
        loader_word(var::last_length) == 0) {
        loader_clear_bits(var::request_flags, refresh_bit);
        song_memory_refresh_end();                /* 0x465BC */
    }
    if (!loader_has_bits(var::request_flags, refresh_bit)) {
        loader_clear_bits(var::request_flags, request_bit);
        slots_play_object(record_slot, record_object);   /* 0x46156: the record slot to object 1 */
        if (loader_has_bits(var::request_flags, table_bit)) {   /* 0x4617A */
            loader_clear_bits(var::request_flags, table_bit);
            header_words_from_table();
        }
    }
}

/* ---- 0x462F6-0x463B4: a request of the program in 0x4A05C ---- */

void drop_unitor_bits()                           /* (FUN_00040F72: Unitor/Export port bits - dropped) */
{
    if (loader_word(var::unitor_port_bits) != 0) {
        loader_word(var::unitor_port_bits) = 0;
    }
}

enum class LoaderRequest : std::int16_t {
    none = 0,
    protection = 1,                               /* FUN_0004513C: vectors re-set for the protection - left out */
    nothing = 2,                                  /* FUN_000451CA */
    try_metronome = 3,
    reset_channels = 4,
    omni_off = 5,
    omni_on = 6,
    full_volume = 7,
    key_repeat_on = 8,
    key_repeat_off = 9,
    send_list = 10,
};

void handle_loader_request()
{
    drop_unitor_bits();
    const auto request = static_cast<LoaderRequest>(loader_word(var::loader_request).get());
    if (request == LoaderRequest::none) {
        return;
    }
    loader_word(var::loader_request) = 0;
    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic)
    switch (request) {                            /* (conterm: a TOS system variable in the ST's low memory) */
    case LoaderRequest::try_metronome:
        sound_chip_setup();
        if (loader_word(var::midi_click_on) != 0) {
            midi_click();
        }
        break;
    case LoaderRequest::reset_channels:
        midi_reset_channels();                    /* FUN_00048930 */
        break;
    case LoaderRequest::omni_off:
        midi_send_list(var::omni_off_list);       /* FUN_0004891E: omni off, poly */
        break;
    case LoaderRequest::omni_on:
        midi_send_list(var::omni_on_list);        /* FUN_00048924 */
        break;
    case LoaderRequest::full_volume:
        midi_send_list(var::full_volume_list);    /* FUN_0004892A: volume 127 */
        break;
    case LoaderRequest::key_repeat_on:
        atari_sysvars[conterm] = static_cast<unsigned char>(atari_sysvars[conterm] | conterm_repeat);
        break;
    case LoaderRequest::key_repeat_off:
        atari_sysvars[conterm] = static_cast<unsigned char>(atari_sysvars[conterm] & ~conterm_repeat);
        break;
    case LoaderRequest::send_list:                /* the list the program put at 0x4A2B8, once */
        midi_send_list_at(loader_pointer(var::send_list));
        break;
    default:
        break;
    }
    // NOLINTEND(cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-pointer-arithmetic)
}

/* a tempo the program (or svc 0x27 at bar 1 with the song's tempo, header 0x3F0) asked for (0x462BC) */
void take_tempo_override()
{
    int tempo = loader_word(var::tempo_override);
    if (tempo == 0) {
        return;
    }
    if (tempo < 0) {                              /* high byte = BPM, bit 2 keeps bit 15 */
        unsigned value = static_cast<std::uint16_t>(tempo);
        if ((value & tempo_keeps_sign) == 0) {
            value &= tempo_positive;
        }
        tempo = static_cast<std::int16_t>(((value >> bpm_shift) & low_byte) * bpm_scale);
    }
    clock_set_tempo(static_cast<short>(tempo));   /* 0x49F88, FUN_00047266 */
    loader_word(var::tempo_override) = 0;
    loader_byte(var::tempo_source) = 0;
    loader_set_bits(var::start_sent, 1);
}

void handle_preview()                             /* 0x461D4 */
{
    const int preview = loader_word(var::request_preview);
    if (preview != 0) {                           /* 0x461DC: the event at the cursor is played */
        loader_word(var::request_preview) = 0;
        /* (0x461E2 skips it while port_speed < 0x28 - the speed of the MIDI ACIA measured at the stop; here
           the ports are always fast enough) */
        /* Request 0xF0 (0x46202, FUN_000443B4) is not a preview. The program sets it when an object is opened
           in the editor (FUN_0010E384) and waits until the word is 0 again. The loader then copies 16 bytes of
           hidden code into the vector area and runs them with four cartridge-port addresses made from the
           cursor event's bytes ($FB0000 + 2 * byte, FUN_0004649E) - a question to the dongle, whose answer
           byte it stores at 0x49F9F. Like the loader's other dongle touches it is left out: the request is
           only cleared (above). */
        if ((static_cast<unsigned>(preview) & low_byte) != midi_sysex_start) {
            slots_preview_cursor();               /* 0x4621A (track_slots.c) */
        }
    }
    loader_word(var::preview_marker) = -2;        /* 0x4629C */
    slots_preview_tick();                         /* 0x462A4 */
    take_tempo_override();                        /* 0x462BC */
    handle_loader_request();                      /* 0x462F6 */
}

/* 0x46066: the program's request in 0x4A03A to end sounding notes (it mutes, hides or changes what a slot
   plays): bit 15 everything, bit 14 the 16 tracks of the arrange column in bits 0-1, bit 13 the slot in bits
   0-6; otherwise the word is an object number and the notes of every slot that plays it end. */
void end_notes_request(unsigned request)
{
    constexpr unsigned end_all = 0x8000;
    constexpr unsigned end_column = 0x4000;
    constexpr unsigned end_slot = 0x2000;
    constexpr unsigned column_mask = 3;
    constexpr unsigned slot_mask = 0x7F;
    constexpr int tracks_per_column = 16;
    constexpr int last_slot = 0x43;
    constexpr int take_slot = 0x42;
    constexpr int no_slot = 0xFF;

    loader_byte(var::running_status) = 0;
    if ((request & end_all) != 0) {               /* FUN_00044B8C, 0x48952 */
        slots_end_all_notes();
        midi_all_notes_off();
    } else if ((request & end_column) != 0) {     /* 0x4608A, FUN_00044BD8 */
        const int first = static_cast<int>(request & column_mask) * tracks_per_column + 1;
        for (int slot = first; slot < first + tracks_per_column; slot++) {
            slots_notes_off(slot);
        }
    } else if ((request & end_slot) != 0) {       /* 0x460A6 */
        const int slot = static_cast<int>(request & slot_mask);
        if (slot <= last_slot) {
            slots_notes_off(slot);
        }
    } else if (request <= object_limit && song_ready() &&
               song::object(request).address() == song::object(0).address()) {   /* FUN_00045004: the edited object */
        slots_notes_off(last_slot);               /* 0x460CE: the record slot and the takes before */
        slots_notes_off(take_slot);
    } else {                                      /* 0x460E2, FUN_00044B92: the slots that play the object */
        loader_word(var::notes_off_slot) = no_slot;
        for (int slot = last_slot; slot >= 0; slot--) {
            if (loader_long(var::slot_object + std::uint32_t{4} * static_cast<std::uint32_t>(slot)) == request) {
                loader_word(var::notes_off_slot) = static_cast<std::int16_t>(slot);
                slots_notes_off(slot);
            }
        }
        if (loader_word(var::notes_off_slot) != no_slot && loader_word(var::object_restart) != 0) {
            slots_restart_slot(loader_word(var::notes_off_slot));   /* 0x460FE: FUN_00046C98, FUN_00046F16 */
        }
    }
    loader_word(var::preview_track) = 0;
}

/* 0x46044 and 0x43E00. A request indexes two big-endian object tables
   a bank apart. D7.w wraps before the signed displacement is added.
   The first result replaces the input pointer, so read both longs first. */
void read_object_pointers(unsigned request)
{
    constexpr unsigned bank_size = 0x10000;
    const auto displacement = static_cast<std::int16_t>(song::object_table_offset + request * 4U);
    const auto base = loader_long(var::pointer_source).get();
    if (base == 0)
        return;
    const auto address = base + static_cast<std::uint32_t>(displacement);
    const auto read_pointer = [](std::uint32_t source, be<std::uint32_t> &result) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): a loader address
        const auto *pointer = st_pointer(source);
        return ReadProcessMemory(GetCurrentProcess(), pointer, &result, sizeof(result), nullptr) != 0;
    };
    be<std::uint32_t> first{}, second{};
    if (read_pointer(address, first) && read_pointer(address + bank_size, second)) {
        loader_long(var::pointer_source) = first;
        loader_long(var::pointer_second) = second;
    }
}

/* 0x4602E: after the ticks - a slot whose notes the recorder wants ended, the program's requests to end notes */
void after_ticks()
{
    const int slot = loader_word(var::buffer_slot);
    if (slot != 0) {
        loader_word(var::buffer_slot) = 0;
        slots_notes_off(slot);                    /* FUN_00044C3A */
    }
    const unsigned object = loader_uword(var::pointer_request);
    if (object != 0) {
        loader_word(var::pointer_request) = 0;
        read_object_pointers(object);
    }
    const unsigned request = loader_uword(var::preview_track);
    if (request != 0) {                           /* 0x46066 */
        end_notes_request(request);
    }
    if (loader_has_bits(var::ghost_request, 1)) {
        loader_clear_bits(var::ghost_request, 1);
        slots_find_ghosts();                      /* FUN_00046D6A */
    }
}

/* ---- the parts of one pass of the play routine ---- */

/* how a pass (or a part of it) ends */
enum class Pass {
    play,                                         /* go on with this pass */
    again,                                        /* from the top (0x45C10) */
    stop,                                         /* not running (0x45FD8) */
    leave,                                        /* done: the requests follow (0x4602E) */
    held,                                         /* the program holds the play routine: only 0x461D4 */
    waiting,                                      /* a data request waits: nothing more (0x463B6) */
};

/* 0x45C2E: a locate request is taken */
void take_locate(unsigned relocation)
{
    loader_byte(var::relocate_flags) =
        static_cast<unsigned char>((relocation | busy_bit) & ~(relocate_bit | locate_bit));
    if (record_state() == 0 && !loader_has_bits(var::relocate_flags, keep_bit)) {   /* 0x45C46 */
        song_memory_refresh_end();                /* 0x465BC: the record buffer starts empty again */
        slots_play_object(record_slot, record_object);   /* FUN_000468CA */
    }
    relocate();                                   /* FUN_00047436 */
    slots_record_take();                          /* FUN_0004664E: while recording, the take so far */
    loader_word(var::correct_countdown) = correct_first;
    if (!loader_has_bits(var::relocate_flags, keep_bit) && loader_long(var::locate_seen) == 0) {
        loader_long(var::locate_seen) = 1;
    }
    loader_byte(var::relocate_flags) = static_cast<unsigned char>(loader_byte(var::relocate_flags) & after_locate_mask);
    /* (0x409D2: changed objects to the slots - track_slots.c does it at the tick) */
}

/* 0x45C9A: a data request (data_request > 0: the RMG/SysEx receive set-up of svc 0x3C-0x3E, 0x40A64 sends the
   request list at 0x409F8) is answered within 500 ticks; meanwhile no tick plays (-> 0x463B6, also without the
   requests). True while it waits. */
bool data_request_waits()
{
    const int request = loader_word(var::data_request);
    if (request == 0) {
        return false;
    }
    if (request > 0) {
        if (!slots_send_request(request)) {
            loader_word(var::data_request_ticks) = 0;
            loader_word(var::data_request) = 0;
            return false;
        }
        loader_word(var::data_request_ticks) = data_request_wait;
        loader_word(var::data_request) = -1;
    }
    if (loader_word(var::data_request_ticks) != 0) {
        loader_word(var::data_request_ticks) = static_cast<std::int16_t>(loader_word(var::data_request_ticks) - 1);
        if (loader_word(var::data_request_ticks) != 0) {
            return true;
        }
        loader_word(var::data_request) = 0;
    }
    return false;
}

/* 0x45CBC: the run state changed - the stop or the start goes out once */
Pass run_transition()
{
    const unsigned run = loader_byte(var::run_flags);
    if (run == 0) {
        return Pass::stop;                        /* 0x45FD8 */
    }
    if (run == running) {
        return Pass::play;
    }
    if ((run & run_bit) == 0) {                   /* stopped: send the stop once */
        if ((run & started_bit) != 0) {
            loader_clear_bits(var::run_flags, started_bit);
            loader_word(var::buffer_request) = 0;
            send_stop();
        }
        return Pass::stop;                        /* -> 0x45FD8 */
    }
    if ((run & started_bit) == 0 && !loader_has_bits(var::sync_state, sync_jumped_bit)) {   /* started: start/continue once */
        loader_set_bits(var::run_flags, started_bit);
        loader_word(var::buffer_request) = 0;
        send_start();
    }
    return Pass::play;
}

/* 0x45D0E: a sync position jumped: the song follows it. `play_tick` is set when the tick plays without a look
   at the sync; Pass::again when the pass starts from the top. */
Pass sync_jumped(bool &play_tick)
{
    if (!loader_has_bits(var::sync_state, sync_jumped_bit)) {
        return Pass::play;
    }
    loader_clear_bits(var::sync_state, sync_jumped_bit);
    if (loader_byte(var::relocate_flags) != 0) {
        play_tick = true;
        return Pass::play;
    }
    const bool busy = loader_has_bits(var::sync_state, sync_busy_bit);
    loader_set_bits(var::sync_state, sync_busy_bit);
    if (busy) {
        return Pass::play;
    }
    tempo_list_locate();                          /* FUN_0004859A */
    loader_clear_bits(var::sync_state, sync_busy_bit);
    return Pass::again;                           /* -> 0x45C10 */
}

/* 0x45D40: the song follows a sync position (SMPTE / sync mode, tempo_list.c) */
Pass follow_sync()
{
    const unsigned mode = loader_uword(var::sync_mode_word);
    if ((mode & sync_wait_bit) != 0) {
        if (loader_has_bits(var::start_sent, 1)) {
            loader_clear_bits(var::start_sent, 1);
            if ((mode & low_byte) == sync_mode_smpte) {
                recorder_tempo_event(nullptr);    /* FUN_000484CA */
            }
        }
        return Pass::play;
    }
    if (loader_long(var::next_sync) <= loader_long(var::sync_position)) {
        tempo_list_pass();                        /* FUN_000486DA: a tempo point passed */
        return Pass::play;
    }
    if (loader_has_bits(var::step_scale_on, 1)) {        /* 0x45D72 */
        loader_word(var::correct_countdown) = static_cast<std::int16_t>(loader_word(var::correct_countdown) - 1);
        if (loader_word(var::correct_countdown) == 0) {
            loader_word(var::correct_countdown) = correct_every;
            if (loader_uword(var::step_scale) <= correct_scale_limit) {
                tempo_list_correct();             /* FUN_00046446 */
            }
        }
    }
    const std::uint32_t sync = loader_long(var::sync_position);   /* 0x45D9A: the sync jumped ahead? */
    if (sync >= loader_long(var::sync_high_water)) {
        loader_long(var::sync_high_water) = sync;
    } else if (sync + sync_jump < loader_long(var::sync_high_water)) {
        loader_set_bits(var::sync_state, sync_jumped_bit);
        loader_long(var::sync_high_water) = sync + sync_jump;
    }
    /* before the tempo list: nothing plays yet */
    return loader_has_bits(var::before_list, 1) ? Pass::stop : Pass::play;
}

/* 0x45E68: cycle at the right locator: back to the left one. True when the jump was set up (the pass starts
   again with the relocation); `cycle` loses its bits when a hook or the sync takes over. */
bool cycle_jump(unsigned &cycle)
{
    if ((cycle & cycle_bit) == 0 || !song_ready() ||
        song_long(right_locator_offset) != loader_long(var::play_position)) {
        return false;
    }
    if (loader_long(var::cycle_hook) != 0) {
        stub_once("play routine: cycle hook 0x4A2A8 (0x45E94)");
        cycle = 0;                                /* -> 0x45F8A */
        return false;
    }
    if (loader_has_bits(var::clock_flags, sync_follow_bit)) {
        cycle = 0;                                /* -> 0x45F8A */
        return false;
    }
    const std::uint32_t right = song_long(right_locator_offset);
    const std::uint32_t left = song_long(left_locator_offset);
    if (right - left <= shortest_cycle) {
        return false;
    }
    std::uint32_t target = left + loader_long(var::pre_roll);   /* 0x45EC0: back to the left locator */
    loader_byte(var::no_chase) = loader_byte(var::cycle_no_chase);
    if (loader_word(var::recording) != 0 && (loader_uword(var::cycle_flags) & autodrop_bit) != 0) {
        loader_word(var::punched_in) = 0;         /* autodrop: out until the left locator again */
        loader_word(var::last_punch) = 0;
        const std::int32_t pre_roll =
            static_cast<std::int32_t>(target) - static_cast<std::int16_t>(song_word(record_pre_roll_offset));
        target = pre_roll < 0 ? 0 : static_cast<std::uint32_t>(pre_roll);
    }
    slots_record_track(0);                        /* FUN_00044584 */
    loader_set_bits(var::relocate_flags, relocate_bit);
    loader_long(var::song_position) = target;
    loader_set_bits(var::relocate_flags, locate_bit | pre_roll_bit);
    return true;
}

/* 0x45F24: autodrop punches in and out at the locators. False when the punch state is not looked at this
   tick (-> 0x45FA4). */
bool autodrop_at_locators()
{
    if (song_long(left_locator_offset) == loader_long(var::play_position)) {
        if (loader_long(var::cycle_hook) != 0) {
            stub_once("play routine: punch hook 0x4A2A8 (0x45F44)");
        } else {
            loader_word(var::punched_in) = 1;
        }
    }
    if (loader_long(var::cycle_hook) == 0 && song_long(right_locator_offset) == loader_long(var::play_position)) {
        if (record_state() == 0) {                /* FUN_000465F8 */
            return false;
        }
        loader_word(var::stop_request) = 1;
        loader_word(var::punched_in) = 0;
    }
    return true;
}

/* 0x45DCE-0x45FC6: one tick (or, at the right locator of a cycle, the jump back instead) */
void play_one_tick()
{
    loader_word(var::other_time_on) = 0;
    metronome_tick();                             /* 0x45DE0: sound chip click, MIDI note 0x472FA */
    midi_clock_tick();                            /* 0x45E28 */
    unsigned cycle = loader_uword(var::cycle_flags);   /* 0x45E68: cycle (bit 0) and autodrop (bit 1) */
    if (cycle_jump(cycle)) {
        return;                                   /* -> 0x45C10: the relocation */
    }
    bool punch_check = true;
    if ((cycle & autodrop_bit) != 0 && song_ready()) {
        punch_check = autodrop_at_locators();
    }
    if (punch_check && loader_word(var::recording) != 0 &&   /* 0x45F8A: the punch state changed */
        loader_word(var::punched_in) != loader_word(var::last_punch)) {
        loader_word(var::last_punch) = loader_word(var::punched_in).get();
        slots_record_track(loader_word(var::punched_in));   /* FUN_00044584 */
    }
    slots_play_tick();                            /* 0x45FA4 FUN_0004776E: the events of this tick */
    drop_unitor_bits();
    loader_long(var::play_position) = loader_long(var::play_position) + 1;   /* 0x45FB8 */
    if (loader_long(var::tick_hook) != 0) {
        stub_once("play routine: tick hook 0x4A244 (0x45FC6)");
    }
}

/* 0x45FD8: not running */
void while_stopped()
{
    if (loader_byte(var::clock_flags) == sync_mode_smpte &&
        loader_long(var::sync_position) >= loader_long(var::sync_start_position) &&
        loader_has_bits(var::sync_state, sync_runs_bit)) {   /* the sync reached its start position */
        loader_set_bits(var::run_flags, run_bit);
        loader_long(var::sync_start_position) = UINT32_MAX;
        recorder_tempo_event(nullptr);
        loader_clear_bits(var::start_sent, 1);
    }
    slots_thru();                                 /* FUN_00047736: MIDI thru while stopped */
    if (loader_long(var::tick_hook) != 0) {
        stub_once("play routine: tick hook 0x4A244 (0x4601C)");
    }
}

/* one pass from 0x45C10 */
Pass one_pass()
{
    if (loader_word(var::play_disabled) != 0) {   /* 0x45C10 */
        return Pass::leave;
    }
    const unsigned relocation = loader_byte(var::relocate_flags);
    /* 0x45C18: bit 0 alone holds the play routine (the program writes 0x0100 to the word while it edits song
       memory, 0x0B00 when it is done); with bit 1 it is a locate request */
    if ((relocation & relocate_bit) != 0) {
        if ((relocation & locate_bit) == 0 || (relocation & busy_bit) != 0) {
            return Pass::held;
        }
        take_locate(relocation);
    }
    if (data_request_waits()) {
        return Pass::waiting;
    }
    if (run_transition() == Pass::stop) {
        return Pass::stop;
    }
    bool play_tick = false;
    if (sync_jumped(play_tick) == Pass::again) {
        return Pass::again;
    }
    if (!play_tick && (loader_uword(var::sync_mode_word) & sync_follow_bit) != 0 && follow_sync() == Pass::stop) {
        return Pass::stop;
    }
    /* 0x45DCE: one tick per pass while the play position has not passed the song position */
    if (loader_long(var::play_position) > loader_long(var::song_position)) {
        return Pass::leave;
    }
    play_one_tick();
    return Pass::again;
}

long locate_and_run(std::uint32_t position)       /* 0x470E4 */
{
    if (static_cast<std::int32_t>(position) < 0) {
        position = 0;
    }
    if (position >= last_locate) {
        return 0;
    }
    interrupt_lock();
    // Saving a track for Undo can post an edit refresh (0x0B) and
    // start Record before the timer consumes it. An explicit locate
    // from Stop must use its requested position, including count-in.
    constexpr unsigned edit_refresh = relocate_bit | locate_bit | keep_bit;
    if (loader_byte(var::run_flags) == 0 && loader_byte(var::relocate_flags) == edit_refresh)
        loader_clear_bits(var::relocate_flags, keep_bit);
    loader_set_bits(var::relocate_flags, relocate_bit);
    loader_long(var::song_position) = position;
    loader_set_bits(var::run_flags, run_bit);
    loader_set_bits(var::locate_flags, 1);
    loader_set_bits(var::relocate_flags, locate_bit);
    interrupt_unlock();
    /* 0x43D3E: a checksum of the protection - left out. On the ST it takes about 7 VBLs, in which the play
       routine takes the locate and sends the start; the program counts on that (update_screen (0x1161B2) starts
       and stops a new song so that the stop is sent and 0x4A053 is set; holding START repeats the start about
       every 10 VBLs, not every few milliseconds). Here the call waits for the play routine and as long as the
       ST. */
    const DWORD begin = timeGetTime();
    for (int wait = 0; loader_has_bits(var::relocate_flags, locate_bit) && timer_a_rate() > 0.0 && wait < locate_wait_ms;
         wait++) {
        Sleep(1);
    }
    const DWORD spent = timeGetTime() - begin;
    if (timer_a_rate() > 0.0 && spent < checksum_ms) {
        Sleep(checksum_ms - spent);
    }
    for (int wait = 0; loader_byte(var::relocate_busy) != 0 && wait < relocate_wait_ms; wait++) {
        Sleep(1);
    }
    loader_word(var::buffer_request) = 0;
    return 0;
}

}  // namespace

/* ---- the play routine (0x45BF2-0x463B6), run by the first pending tick ---- */

void play_routine()
{
    Pass pass = Pass::again;
    for (int guard = 0; guard < guard_limit && pass == Pass::again; guard++) {
        pass = one_pass();
    }
    if (pass == Pass::waiting) {
        return;
    }
    if (pass == Pass::held) {
        handle_preview();                         /* -> 0x461D4 */
        return;
    }
    if (pass == Pass::stop) {
        while_stopped();                          /* 0x45FD8 */
    }
    after_ticks();                                /* 0x4602E */
    handle_requests();                            /* 0x46114 */
    handle_preview();
}

/* ---- transport services ---- */

/* svc 0x27 (0x470B6): locate to `position` and run from there. With position 0x1E00 and song_tempo_on_start
   set the tempo comes from the song header first. The loader waits until the play routine took the request. */
long svc_27(long position)
{
    const std::uint32_t wanted = static_cast<std::uint32_t>(position) & song::position_mask;
    if (wanted == song::first_bar && loader_byte(var::song_tempo_on_start) != 0 && song_ready()) {
        loader_word(var::tempo_override) = static_cast<std::int16_t>(song_long(song_tempo_offset) / song_tempo_divisor);
    }
    return locate_and_run(wanted);
}

void st_count_down(long rounds)
{
    Sleep(static_cast<DWORD>(rounds * cycles_per_round / cycles_per_ms));
}

long svc_18()                                     /* 0x4716A: stop */
{
    loader_word(var::taps_left) = 0;
    loader_clear_bits(var::run_flags, run_bit);
    if (record_state() != 0) {                    /* FUN_000465F8 */
        slots_record_track(0);                    /* FUN_00044584: the record slot's notes end */
    }
    return 0;
}

/* Transport keys of svc 0x0C (table 0x4A320): ASCII '0' start at the left locator, '(' and ')' back and
   forward a bar of 4/4, 's' to the start, '*' record from the locator with pre-roll. */
long transport_key(unsigned char key)
{
    switch (key) {
    case '0':                                     /* 0x470A0: the left locator */
        return locate_and_run(loader_long(var::left_locator) + song::first_bar);
    case ')':                                     /* 0x4712C */
        return locate_and_run(loader_long(var::song_position) + bar_ticks);
    case '(':                                     /* 0x47138 */
        return locate_and_run(loader_long(var::song_position) - bar_ticks);
    case 's':                                     /* 0x47144: to the start (while stopped) */
        if (loader_byte(var::run_flags) != 0) {
            return svc_18();
        }
        interrupt_lock();
        loader_set_bits(var::relocate_flags, relocate_bit);
        loader_long(var::song_position) = song::first_bar;
        loader_set_bits(var::relocate_flags, locate_bit);
        interrupt_unlock();
        return svc_18();
    case '*': {                                   /* 0x4708E: from the left locator minus the pre-roll */
        /* 0x465B0 is a second entry of song_memory_refresh_end (0x465BC): it calls that and then sets bit 0
           of 0x4A042; the port does the two steps here. The record buffer is empty again, and the
           program's header work is requested. */
        song_memory_refresh_end();
        loader_set_bits(var::request_flags, request_bit);
        const std::int32_t pre_roll = song_ready() ? static_cast<std::int16_t>(song_word(record_pre_roll_offset)) : 0;
        return locate_and_run(loader_long(var::left_locator) - static_cast<std::uint32_t>(pre_roll) + song::first_bar);
    }
    default:
        return -1;
    }
}
