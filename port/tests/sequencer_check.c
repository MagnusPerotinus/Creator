/* Synthetic songs for the loader's 0x44996 event dispatcher. The tests
   step the sequencer without a timer or an external MIDI device. */
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <vector>
#include "check_midi.hpp"
#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

void midi_in_test_bytes(int port, const unsigned char *bytes, int length);
void loader_send_on_port(int index, unsigned char byte);
void slots_reset();
void slots_catch_up();
void slots_play_tick();
void slots_notes_off(int slot);
void slots_find_ghosts();
void slots_thru();
void play_routine();

namespace {

namespace var = loader_var;
constexpr short first_track = 16;
constexpr short settings = 7;

song::Event new_list(short object_number, std::size_t count)
{
    svc_17(object_number);
    const auto list = song::object(static_cast<unsigned>(object_number)).events();
    check(svc_21(list.address(), list.data(count * song::event_size)) == 0);
    return list;
}

void put(song::Event event, unsigned status, unsigned number, unsigned value, unsigned channel = 0)
{
    event.set_raw((number << 24) | (status << 16) | song::first_bar);
    event.set_tail(static_cast<unsigned short>((value << 9) | channel));
}

void first_tick()
{
    loader_word(var::current_pattern) = 0;
    loader_long(var::play_position) = song::first_bar;
    slots_reset();
    slots_play_tick();
}

void user_messages(const char *log_path)
{
    svc_0D();
    new_list(settings, 1200);                     /* space for all eight banks */
    const auto bank = song::object(settings);
    constexpr std::size_t first = 0x133C;
    constexpr std::size_t last = 0x1B2C;
    *bank.data(first) = 0xB1;
    *bank.data(first + 1) = 9;                    /* literal 7 */
    *bank.data(first + 3) = 1;                    /* the event value after a gap */
    *bank.data(last) = 0xF0;
    *bank.data(last + 1) = 0x43;                  /* literal 0x41 */
    *bank.data(last + 2) = 1;
    *bank.data(last + 14) = 0x83;                 /* substitute 3 for zero */
    *bank.data(last + 15) = 0x29;                 /* substitute 0x29 for a nonzero value */

    const auto list = new_list(first_track, 4);
    put(list, song::status_pseudo, 5, 0x43);
    put(list.next(), song::status_pseudo, 12, 0, 15);
    put(list.next().next(), song::status_pseudo, 12, 62, 15);
    put(list.next().next().next(), song::status_pseudo, 8, 1);   /* undefined */
    first_tick();
    const auto log = test::read_midi_log(log_path);
    check(log.find("out A B1 07 43\n") != std::string::npos);
    check(log.find("out A F0 41 03 F7\nout A F0 41 29 F7\n") != std::string::npos);
    check(loader_byte(var::user_values) == 0xC3);
    check(loader_byte(var::user_values + 7 * 96 + 15) == 0xBE);
    check(loader_word(var::status_word) == 0x3E);
}

void next_tick()
{
    ++loader_long(var::play_position);
    slots_play_tick();
}

// 0x47BD6 tests the next event. A program change yields to the next
// track, but a chord following that program change stays together.
void play_algorithm(const char *log_path)
{
    static_assert(var::play_algorithm == 0x47BD8 + 0x245C);  // PC-relative word at svc_12 + 6
    svc_0D();
    new_list(first_track, 6);
    new_list(first_track + 1, 2);
    const auto first = song::object(first_track);
    const auto second = song::object(first_track + 1);
    first.byte(3) = 1;
    second.byte(3) = 2;
    auto event = first.events();
    put(event, song::status_controller, 7, 100);
    event = event.next();
    put(event, song::status_program, 12, 0);
    event = event.next();
    put(event, song::status_note_on, 60, 80);
    event = event.next();
    put(event, song::status_note_on, 64, 81);
    event = event.next();
    put(event, song::status_note_on, 60, 0);
    event.byte(4) = 1;    // the packed low bit is not part of velocity
    put(event.next(), song::status_note_off, 64, 71);
    put(second.events(), song::status_controller, 7, 90);
    put(second.events().next(), song::status_controller, 10, 64);

    const short saved = loader_word(var::play_algorithm);
    auto start = test::read_midi_log(log_path).size();
    const auto output = [log_path, &start] {
        const auto log = test::read_midi_log(log_path);
        auto added = log.substr(start);
        start = log.size();
        return added;
    };
    for (short mode : {1, -1}) {   // initial loader value and enabled by menu
        loader_word(var::play_algorithm) = mode;
        first_tick();
        check(output() == "out A B0 07 64\nout A B1 07 5A\n");
        check(loader_long(var::next_due) == song::first_bar);
        next_tick();
        check(output() == "out A C0 0C\nout A 90 3C 50\nout A 90 40 51\nout A B1 0A 40\n");
        next_tick();
        check(output() == "out A 90 3C 00\n");
        next_tick();
        check(output() == "out A 80 40 47\n");
        check(loader_long(var::next_due) > song::first_bar + 3);
    }

    loader_word(var::play_algorithm) = 0;
    first_tick();
    check(output() == "out A B0 07 64\nout A C0 0C\nout A 90 3C 50\nout A 90 40 51\n"
                      "out A 90 3C 00\nout A 80 40 47\nout A B1 07 5A\nout A B1 0A 40\n");
    loader_word(var::play_algorithm) = saved;
}

void mute_and_release_order(const char *log_path)
{
    svc_0D();
    new_list(first_track, 4);
    new_list(first_track + 1, 1);
    const auto list = song::object(first_track).events();
    song::object(first_track).byte(3) = 5;  // channel index 4 adds 64 to the bit position
    put(list, song::status_note_on, 62, 85);
    put(list.next(), song::status_note_on, 64, 86);
    put(list.next().next(), song::status_note_on, 60, 87);
    put(list.next().next().next(), song::status_note_on, 61, 88);
    put(song::object(first_track + 1).events(), song::status_pseudo, 4, 1);
    const short saved = loader_word(var::pattern_mutes);
    loader_word(var::pattern_mutes) = 1;
    const auto before = test::read_midi_log(log_path).size();
    first_tick();    // skip 62, then the second track unmutes the first
    check(test::read_midi_log(log_path).size() == before);
    next_tick();
    check(test::read_midi_log(log_path).substr(before) ==
          "out A 94 40 56\nout A 94 3C 57\nout A 94 3D 58\n");
    const auto held = test::read_midi_log(log_path).size();
    slots_notes_off(1);
    check(test::read_midi_log(log_path).substr(held) ==
          "out A 94 3D 00\nout A 94 3C 00\nout A 94 40 00\n"); // bitmap indexes 125, 124, 0
    loader_word(var::pattern_mutes) = saved;
}

void pattern_change(const char *log_path)
{
    svc_0D();
    const auto list = new_list(first_track, 1);
    put(list, song::status_pseudo, 31, 3, 8);      /* column 2, pattern 3 */
    first_tick();
    check(loader_word(var::requested_pattern) == 3);
    check(loader_long(var::slot_object + 4 * 33) == 64);
    check(loader_long(var::slot_object + 4 * 48) == 79);
    check(loader_long(var::slot_object + 4) == first_track);
    check(loader_word(var::arrange_depth) == 0);
    put(list, song::status_pseudo, 32, 100);
    first_tick();
    check(loader_word(var::requested_pattern) == 3);  /* invalid number ignored */
    put(list, song::status_pseudo, 32, 7);
    loader_word(var::arrange_depth) = 3;
    first_tick();
    check(loader_word(var::status_word) == 0x24);
    loader_word(var::arrange_depth) = 0;
    put(list, song::status_pseudo, 33, 1);
    const auto replacement = new_list(32, 2);
    song::object(32).byte(3) = 4;                 /* replacement track uses channel 4 */
    put(replacement, song::status_pseudo, 101, 1);
    put(replacement.next(), song::status_controller, 12, 72);
    loader_word(var::control_port_on) = 0;
    first_tick();
    check(loader_long(var::slot_object + 4) == 32);
    check(loader_word(var::control_port_on) == 1);  /* first event of the new list */
    next_tick();                                   /* the controller follows the P_USER event */
    check(test::read_midi_log(log_path).find("out A B3 0C 48\n") != std::string::npos);
}

// 0x46A9C reads the transpose word relative to the extension word.
// A pending keyboard request at the next address must not change pitch.
void arrange_transpose(const char *log_path)
{
    svc_0D();
    new_list(3, 2);
    put(new_list(32, 1), song::status_note_on, 60, 93);
    *song::at(0x324) = 1;
    be_write16(song::at(0x42), 0);
    constexpr unsigned base = 0x46A9E + 0x35BC;
    constexpr unsigned request = 0x46308 + 0x3D54;
    auto play = [log_path](short shift, unsigned value, short pending, short expected, const char *note) {
        const auto entries = song::object(3).events();
        put(entries, song::status_arrange, 1, value);
        put(entries.next(), song::status_arrange, 2, 63, 1);
        loader_word(base) = shift;
        loader_word(request) = pending;
        const auto before = test::read_midi_log(log_path).size();
        first_tick();
        check(loader_word(var::column_transpose) == expected);
        check(loader_long(var::slot_object + 4 * 17) == 48);  // both columns load on the first tick
        check(loader_word(request) == pending);
        const auto messages = test::read_midi_log(log_path).substr(before);
        check(messages.find(note) != std::string::npos);
    };
    play(0, 63, 8, 0, "out A 90 3C 5D\n");
    play(-3, 65, 9, -1, "out A 90 3B 5D\n");
    play(4, 62, 0, 3, "out A 90 3F 5D\n");
    loader_word(base) = 0;
    *song::at(0x324) = 0;
}

void shared_ghost_source(const char *log_path)
{
    svc_0D();
    // Two ghosts in the active pattern point into the next pattern.
    // They must use the source's events and their own output channels.
    svc_17(first_track);
    svc_17(first_track + 1);
    const auto source = new_list(32, 1);
    const auto first = song::object(first_track);
    const auto second = song::object(first_track + 1);
    be_write16(&first.byte(0x14), 32);
    be_write16(&second.byte(0x14), 32);
    first.byte(3) = 5;
    second.byte(3) = 7;
    put(source, song::status_controller, 11, 72);
    auto previous = test::read_midi_log(log_path);
    first_tick();
    auto added = test::read_midi_log(log_path).substr(previous.size());
    check(added.find("out A B4 0B 48\n") != std::string::npos);
    check(added.find("out A B6 0B 48\n") != std::string::npos);

    // Updating the source changes both ghosts on the next pass.
    put(source, song::status_controller, 11, 73);
    previous = test::read_midi_log(log_path);
    first_tick();
    added = test::read_midi_log(log_path).substr(previous.size());
    check(added.find("out A B4 0B 49\n") != std::string::npos);
    check(added.find("out A B6 0B 49\n") != std::string::npos);
    check(first.events().ends_list() && second.events().ends_list());

    // Clearing one link must leave the other live.
    be_write16(&first.byte(0x14), 0);
    put(source, song::status_controller, 11, 74);
    previous = test::read_midi_log(log_path);
    first_tick();
    added = test::read_midi_log(log_path).substr(previous.size());
    check(added.find("out A B4 0B 4A\n") == std::string::npos);
    check(added.find("out A B6 0B 4A\n") != std::string::npos);
}

void stopped_ghost(const char *log_path)
{
    svc_0D();
    svc_17(first_track);
    auto header = song::object(first_track);
    be_write16(&header.byte(0x14), 99);            /* object 99 is empty, the ghost follows the record list */
    header.byte(3) = 3;                           /* MIDI channel 3 */
    slots_reset();
    slots_find_ghosts();
    check(loader_byte(var::ghost_slots) == 1);
    const auto recorded = song::object(1).events();
    put(recorded, song::status_note_on, 61, 93);
    recorded.next().set_raw(song::list_end);
    loader_byte(var::run_flags) = 0;
    loader_word(var::last_length) = 3;
    slots_thru();
    const auto log = test::read_midi_log(log_path);
    check(log.find("out A 92 3D 5D\n") != std::string::npos);
    check(loader_long(var::next_due) != 0);
    slots_thru();
    check(test::read_midi_log(log_path) == log);
}

void live_transform(const char *log_path)
{
    svc_0D();
    new_list(settings, 1200);
    const auto bank = song::object(settings);
    constexpr unsigned first = 0x664;
    constexpr unsigned second = 0x6B4;
    loader_long(var::transform_offsets + 4) = first;
    loader_long(var::transform_offsets + 8) = second;
    be_write16(bank.data(0x2E), 0x0804);
    for (const unsigned base : {first, second}) {
        std::fill_n(bank.data(base), 0x50, 0);
        be_write16(bank.data(base + 0x22), 0xFFFF);
        be_write16(bank.data(base + 0x24), 0xFFFF);
        be_write16(bank.data(base + 0x26), 0xFFFF);
    }
    const auto saved_limit = loader_pointer(var::write_limit);
    const auto thru = [&](unsigned status, unsigned number, unsigned value) {
        slots_reset();
        slots_find_ghosts();
        const auto received = song::object(1).events();
        put(received, status, number, value, 0x10);
        received.next().set_raw(song::list_end);
        set_loader_pointer(var::write_pointer, received.next().address());
        set_loader_pointer(var::write_limit, received.data(3 * song::event_size));
        loader_word(var::last_length) = 3;
        loader_byte(var::run_flags) = 0;
        slots_thru();
        return received;
    };

    /* Rule 1 adds a semitone. Rule 2 matches the new note, then scales
       velocity to 50% and uses the result as an index in map 1. */
    *bank.data(first + 2) = 1;
    *bank.data(first + 0x2A) = 2;
    be_write16(bank.data(first + 0x2C), 1);
    be_write16(bank.data(first + 0x24), 0xFFFD);
    *bank.data(second) = 0x10;
    *bank.data(second + 0x1B) = 64;
    *bank.data(second + 2) = 0x12;
    *bank.data(second + 0x2A) = 3;
    *bank.data(second + 0x35) = 1;
    be_write32(bank.data(second + 0x36), 5000);
    be_write16(bank.data(second + 0x26), 0xFFFC);
    *bank.data(0x984 + 128 + 50) = 74;
    const auto changed = thru(song::status_note_on, 63, 100);
    check(changed.data1() == 64 && changed.data2() == 74 && changed.flags() == 0);
    check(test::read_midi_log(log_path).find("out A 90 40 4A\n") != std::string::npos);
    check(thru(song::status_note_on, 63, 0).data2() == 0);
    check(thru(song::status_note_on, 64, 81).data2() == 81);
    *bank.data(second + 0x3A) = 1;
    const auto removed = thru(song::status_note_on, 63, 70);
    check(removed.status() == 0 && removed.data1() == 127 && removed.data2() == 0);

    /* A controller copied as a note produces a matching release in the
       record list. Neither appended event re-enters the input rules. */
    be_write16(bank.data(0x2E), 4);
    *bank.data(first) = 1;
    *bank.data(first + 0x18) = song::status_controller;
    *bank.data(first + 0x1F) = song::status_note_on;
    *bank.data(first + 0x3A) = 2;
    loader_word(var::not_recording) = 1;
    check(thru(song::status_controller, 70, 90).next().ends_list());
    loader_word(var::not_recording) = 0;
    const auto original = thru(song::status_controller, 70, 90);
    check(loader_word(var::not_recording) == 0);
    const auto copy = original.next();
    check(original.status() == song::status_controller && original.data1() == 70);
    check(copy.status() == song::status_note_on && copy.data1() == 71 && copy.data2() == 90);
    check(copy.next().status() == song::status_note_on && copy.next().data2() == 0);
    check(copy.next().position() == original.position() && copy.next().next().ends_list());
    check(loader_pointer(var::write_pointer) == copy.next().next().address());
    set_loader_pointer(var::write_limit, saved_limit);
}

void chase(const char *log_path)
{
    svc_0D();
    new_list(settings, 1200);
    const auto bank = song::object(settings);
    std::fill_n(bank.data(0x133C), 16, 0);
    *bank.data(0x133C) = 0xB6;
    *bank.data(0x133D) = 9;
    *bank.data(0x133E) = 1;
    const auto list = new_list(first_track, 4);
    put(list, song::status_pseudo, 5, 57);
    put(list.next(), song::status_pseudo, 5, 58);
    put(list.next().next(), song::status_hardware, 12, 16, 1);
    put(list.next().next().next(), song::status_pseudo, 1, 125);
    std::array<unsigned char, 130> table{};
    auto *variables = loader_variables();
    void *saved = variables->midi_filter_table;
    variables->midi_filter_table = table.data();
    svc_38(1, 0);
    svc_38(1, 1);
    loader_byte(var::control_chase_on) = 1;
    loader_byte(var::relocate_flags) = 0;
    loader_word(var::no_chase) = 0;
    loader_long(var::play_position) = song::first_bar + 1;
    slots_reset();
    slots_catch_up();
    const auto log = test::read_midi_log(log_path);
    check(log.find("out A B6 07 39\n") == std::string::npos);
    check(log.find("out A B6 07 3A\n") != std::string::npos);
    check(log.find("out A EB 40 10\n") != std::string::npos);
    check(loader_byte(var::user_values) == 0xBA);
    check(table.at(24) == 2 && table.at(25) == 33);
    check(loader_uword(var::tempo_override) == 0xFD00);
    loader_word(var::tempo_override) = 0;
    variables->midi_filter_table = saved;
}

void control_messages(const char *log_path)
{
    svc_0D();
    const auto list = new_list(first_track, 4);
    std::array<unsigned char, 130> table{};
    auto *variables = loader_variables();
    void *saved = variables->midi_filter_table;
    variables->midi_filter_table = table.data();
    loader_word(var::external_sync) = 0;
    put(list, song::status_hardware, 17, 50, 1);          /* fader 17 = 101 */
    put(list.next(), song::status_marker, 17, 6, 1);    /* switch on */
    put(list.next().next(), song::status_hardware, 17, 70);
    put(list.next().next().next(), song::status_marker, 17, 6);  /* switch off, restore 140 */
    first_tick();
    for (int tick = 1; tick < 4; ++tick)  // one hardware or switch event per tick
        next_tick();
    const auto log = test::read_midi_log(log_path);
    check(log.find("out A E0 41 32\nout A E0 21 00\nout A E0 11 46\nout A E0 01 46\n") != std::string::npos);
    check(table.at(34) == 0 && table.at(35) == 140);
    loader_word(var::external_sync) = 1;
    loader_word(var::control_mode) = 2;
    loader_word(var::control_deltas + 34) = 200;
    first_tick();
    check(table.at(35) == 255);
    check(list.data2() == 127 && list.channel() == 1);
    loader_word(var::control_mode) = 1;
    svc_38(1, 2);
    first_tick();
    check(list.status() == 0 && list.data1() == 127);
    put(list, song::status_hardware, 65, 77);
    first_tick();
    check(loader_word(var::status_word) == 0x2B);
    loader_word(var::external_sync) = 0;
    loader_word(var::control_mode) = 0;
    variables->midi_filter_table = saved;
}

void special_commands()
{
    svc_0D();
    const auto list = new_list(first_track, 3);
    put(list, song::status_notation, 25, 0, 15);
    put(list.next(), song::status_pseudo, 21, 5);
    put(list.next().next(), song::status_pseudo, 125, 64);
    loader_word(var::unitor_port_bits) = 0;
    loader_word(var::sysex_state) = 0;
    first_tick();
    check(list.byte(0) == 0 && list.byte(4) == 0);
    check(loader_word(var::unitor_port_bits) == 0xA0);
    check(loader_word(var::sysex_state) == 1 && loader_word(var::status_word) == 0x26);

    /* With bit 3 set, a fresh F7 on an input port completes the wait. */
    put(list.next().next(), song::status_pseudo, 125, 0, 8);
    loader_word(var::status_word) = 0;
    // A reply from the previous request must not satisfy this wait.
    constexpr unsigned char stale_end = 0xF7;
    midi_in_test_bytes(0, &stale_end, 1);
    const auto started = std::chrono::steady_clock::now();
    first_tick();
    const auto elapsed = std::chrono::steady_clock::now() - started;
    check(elapsed >= std::chrono::milliseconds(980));
    check(loader_word(var::sysex_state) == 1 && loader_word(var::status_word) == 0x26);

    // A valid reply can arrive beyond the previous 885 ms estimate.
    for (const int delay : {30, 920}) {
        loader_word(var::status_word) = 0;
        std::jthread reply([delay] {
            constexpr unsigned char prefix[] = {0xF0, 0x7D, 1};
            midi_in_test_bytes(0, prefix, sizeof prefix);
            const unsigned char end = 0xF7;
            std::this_thread::sleep_for(std::chrono::milliseconds(delay));
            midi_in_test_bytes(0, &end, 1);
        });
        first_tick();
        reply.join();
        check(loader_word(var::sysex_state) == 0 && loader_word(var::status_word) == 0);
    }
}

void record_after_edit()
{
    svc_0D();
    loader_word(var::play_disabled) = 0;
    loader_byte(var::run_flags) = 0;
    loader_long(var::play_position) = song::first_bar;
    // Saving a populated track for Undo leaves an edit refresh pending.
    // Record requests a bar of count-in before the next timer tick.
    loader_byte(var::relocate_flags) = 0x0B;
    constexpr long start = song::first_bar - 768;
    svc_27(start);
    play_routine();
    check(loader_long(var::song_position) == start);
    check(loader_long(var::play_position) == start + 1);
    loader_byte(var::run_flags) = 0;
}

void requests(const char *log_path)
{
    svc_0D();
    slots_reset();
    loader_byte(var::relocate_flags) = 0;
    loader_word(var::play_disabled) = 0;
    loader_byte(var::run_flags) = 0;
    std::vector<unsigned char> tables(0x10500);
    be_write32(&tables.at(0x408), 0x12345678);
    be_write32(&tables.at(0x10408), 0xFEDCBA98);
    set_loader_pointer(var::pointer_source, tables.data());
    loader_word(var::pointer_request) = 2;
    play_routine();
    check(loader_word(var::pointer_request) == 0);
    check(loader_long(var::pointer_source) == 0x12345678);
    check(loader_long(var::pointer_second) == 0xFEDCBA98);
    /* A negative displacement is sign extended from the ST word. */
    set_loader_pointer(var::pointer_source, &tables.at(0x40C));
    loader_word(var::pointer_request) = -257;
    play_routine();
    check(loader_long(var::pointer_source) == 0x12345678);
    check(loader_long(var::pointer_second) == 0xFEDCBA98);
    loader_long(var::pointer_source) = 0;

    const song::Event request(loader_address(var::request_event));
    put(request, song::status_controller, 10, 87, 2);
    loader_word(var::data_request) = 1;
    play_routine();
    check(loader_word(var::data_request) == 0);
    check(test::read_midi_log(log_path).find("out A B2 0A 57\n") != std::string::npos);

    put(request, song::status_sysex, 0x41, 0x12);
    request.next().set_raw(song::list_end);
    loader_word(var::data_request) = 1;
    play_routine();
    check(loader_word(var::data_request) == -1 && loader_word(var::data_request_ticks) == 499);
    check(test::read_midi_log(log_path).find("out A F0 41 12 F7\n") != std::string::npos);
    loader_word(var::data_request_ticks) = 1;
    play_routine();
    check(loader_word(var::data_request) == 0 && loader_word(var::data_request_ticks) == 0);
    /* Three bytes encoded in one continuation. Request 7 adds the
       terminator, request 8 sends the terminator alone. */
    loader_send_on_port(0, 0xF0);
    request.set_raw(0xC1010200);
    request.set_tail(0x8080);
    loader_word(var::data_request) = 7;
    play_routine();
    check(loader_word(var::data_request) == 0);
    check(test::read_midi_log(log_path).find("out A F0 41 01 02 F7\n") != std::string::npos);
    loader_send_on_port(0, 0xF0);
    loader_word(var::data_request) = 8;
    play_routine();
    check(test::read_midi_log(log_path).find("out A F0 F7\n") != std::string::npos);
    check(loader_word(var::data_request) == 0);
}

}  // namespace

int main()
{
    const char *path = std::getenv("CREATOR_MIDI_LOG");   // NOLINT(concurrency-mt-unsafe): single-threaded test
    if (path == nullptr)
        return 1;
    svc_0E();
    user_messages(path);
    play_algorithm(path);
    mute_and_release_order(path);
    pattern_change(path);
    arrange_transpose(path);
    shared_ghost_source(path);
    stopped_ghost(path);
    live_transform(path);
    chase(path);
    control_messages(path);
    special_commands();
    requests(path);
    record_after_edit();
    return check_result("sequencer_check");
}
