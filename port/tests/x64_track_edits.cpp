/* Hand-calculated track edits on the same x64 song and cursor services
   used by the port. The editor fixture answers dialogs without a window. */
#include <algorithm>
#include <array>
#include <string>
#include <cassert>
#include <cstring>
#include <vector>
#include "creator.h"
#include "app_layout.hpp"
#include "editor_fixture.h"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"
#include "x64_loader.hpp"

namespace {
namespace var = loader_var;
constexpr short source = 32;
constexpr short target = 33;
constexpr unsigned start = 7680;

song::Event allocate(short object, unsigned count, const char *name)
{
    assert(svc_17(object) == 0);
    const auto header = song::object(object);
    const auto list = header.events();
    if (count)
        assert(svc_21(list.address(), list.data(count * song::event_size)) == 0);
    assert(std::strlen(name) == 8);
    std::memcpy(header.data(22), name, 9);
    return list;
}

void put(song::Event event, unsigned tick, unsigned pitch, unsigned velocity, unsigned channel = 2)
{
    event.set_raw((pitch << 24) | (song::status_note_on << 16) | tick);
    event.set_tail(static_cast<unsigned short>((velocity << 9) | 0x100 | channel));
}

void select_first(short object)
{
    assert(!seek_first_event_and_test_empty(object));
    current_object_events = song::object(object).events().address();
}

void reset()
{
    *editor_fixture_state() = {};
    assert(svc_0D() == 0);
    assert(svc_17(3) == 0);
    loader_word(var::current_pattern) = 1;
    loader_word(var::current_track) = 0;
    selected_pattern = 1;
    selected_track = 0;
    song_header_set(0x1e, 0); // 192 ticks per loop unit
    const auto list = allocate(source, 2, "*Source ");
    put(list, start, 60, 75);
    put(list.next(), start + 48, 60, 0);
    select_first(source);
}

void check_copy()
{
    reset();
    auto &ui = *editor_fixture_state();
    track_parameter_set(3, source, 0xe7);
    track_parameter_set(5, source, -6);
    track_parameter_set(6, source, -3);
    track_parameter_set(18, source, 7);
    assert(copy_track_command(source, target) == 1);
    auto original = song::object(source);
    auto copy = song::object(target);
    assert(original != copy && copy.velocity() == -3 && copy.loop() == 7);
    assert(!std::memcmp(original.data(0), copy.data(0), song::object_header_size + 2 * song::event_size));
    assert(copy.events().next().next().ends_list());
    assert(loader_word(var::not_recording) == 0 && loader_uword(var::relocate_flags) == 0xb00);

    // Independent event lists. A swap must also update the selected object.
    put(copy.events(), start, 67, 45);
    assert(original.events().data1() == 60);
    song_header_set(0x24, source);
    ui.choice = 2;
    assert(copy_track_command(source, target) == 1);
    assert(song_header_get(0x24) == target && song::object(target) == original);
    assert(song::object(source) == copy);
    track_parameter_set(20, target, 45);
    assert(copy_track_command(source, target) == 0 && song::object(target) == original);
    assert(song::object(target).ghost_of() == 45);
    assert(copy_track_command(99, target) == 0 && ui.alerts == 3);

    reset();
    assert(copy_track_for_undo(source) == 1);
    assert(song::object(2) != song::object(source));
    assert(!std::memcmp(song::object(2).data(22), "*Undo", 5));
    put(song::object(source).events(), start, 74, 81);
    assert(svc_0C(0x6100) == source);
    assert(song::object(source).events().data1() == 60);
    assert(song::object(2).events().data1() == 74);
}

void check_loop()
{
    reset();
    auto *cursor = loader_pointer(var::event_cursor);
    auto *end = loader_pointer(var::write_pointer);
    auto *list = current_object_events.get();
    filter_event_attributes = 6;
    filter_event_extensions = 7;
    filter_special_events = 11;
    apply_loop_length_to_object(source, 2);
    assert(loader_pointer(var::event_cursor) == cursor && current_object_events.get() == list);
    assert(filter_event_attributes == 6 && filter_event_extensions == 7 && filter_special_events == 11);
    assert(loader_pointer(var::write_pointer) == end + 6);
    auto marker = song::object(source).events().next().next();
    assert(marker.raw() == 0x401f80 && !marker.tail() && marker.next().ends_list());
    recompute_track_loop_parameter(source);
    assert(track_parameter_get(18, source) == 2);
    marker.set_raw(0x401f81);
    recompute_track_loop_parameter(source);
    assert(track_parameter_get(18, source) == -1);
    song_header_set(0x1e, 2);
    apply_loop_length_to_object(source, 3);
    assert(marker.position() == start + 288 && marker.next().ends_list());
    assert(loader_pointer(var::write_pointer) == end + 6);
    apply_loop_length_to_object(source, 0);
    assert(loader_pointer(var::write_pointer) == end && marker.ends_list());
    recompute_track_loop_parameter(source);
    assert(!song::object(source).loop());
    assert(song::object(source).events().data1() == 60);

    // Deny the six-byte insertion. A note must never turn into a marker
    // when the loader refuses to open a gap.
    auto &vars = *loader_variables();
    auto *limit = vars.mem_limit.get();
    vars.mem_limit = end + 6;
    std::array<unsigned char, 18> before{};
    std::memcpy(before.data(), cursor, before.size());
    apply_loop_length_to_object(source, 4);
    vars.mem_limit = limit;
    assert(loader_pointer(var::write_pointer) == end);
    assert(!std::memcmp(before.data(), cursor, before.size()));
    filter_event_attributes = 0;
    filter_event_extensions = 0;
    filter_special_events = 0;
}

void check_segments()
{
    reset();
    const auto list = song::object(source).events();
    assert(svc_21(list.next().address(), list.next().next().address()) == 0);
    list.next().set_raw(0x81234567);
    list.next().set_tail(0x890a);
    // Copy twice. Each release lies beyond the segment end and is
    // shortened to 24 ticks. Both copies retain the attack extension.
    segment_copy(source, target, start, start + 24, start + 96, 2, 0);
    auto out = song::object(target).events();
    for (unsigned repeat = 0; repeat < 2; ++repeat) {
        const unsigned tick = start + 96 + repeat * 24;
        assert(out.position() == tick && out.data1() == 60 && out.data2() == 75);
        assert(out.next().raw() == 0x81234567 && out.next().tail() == 0x890a);
        const auto release = out.next().next();
        assert(release.position() == tick + 24 && release.data1() == 60 && !release.data2());
        out = release.next();
    }
    assert(out.ends_list() && loader_word(var::not_recording) == 0);
    assert(!std::memcmp(song::object(target).data(22), "*SEGCOPY", 9));
    assert(song::object(source).events().next_event().position() == start + 48);

    reset();
    auto old = allocate(target, 4, "Bass    ");
    put(old, start + 10, 52, 50);
    put(old.next(), start + 64, 53, 65);
    put(old.next().next(), start + 86, 52, 0); // off outside the erase window
    put(old.next().next().next(), start + 92, 53, 0);
    segment_copy(source, target, start, start + 64, start, 1, 1);
    out = song::object(target).events();
    assert(out.position() == start && out.data1() == 60);
    assert(out.next().position() == start + 48 && !out.next().data2());
    assert(out.next().next().data1() == 53 && out.next().next().position() == start + 64);
    assert(out.next().next().next().position() == start + 92 && out.next().next().next().next().ends_list());
    assert(!std::memcmp(song::object(target).data(22), "Bass    ", 9));
    assert(song::object(2).events().data1() == 52);

    reset();
    allocate(target, 0, "Empty   ");
    segment_copy(target, source, start, start + 64, start, 1, 0);
    assert(loader_word(var::not_recording) == 0 && loader_uword(var::relocate_flags) == 0xb00);
    assert(song::object(source).events().data1() == 60);
}

void check_merge()
{
    reset();
    auto other = allocate(target, 2, "*Second ");
    put(other, start + 24, 67, 55);
    put(other.next(), start + 72, 67, 0);
    track_parameter_set(3, source, 5);
    track_parameter_set(3, target, 9);
    track_parameter_set(5, source, 5);
    track_parameter_set(6, source, -10);
    track_parameter_set(16, source, 6);
    assert(merge_tracks(source, target, 0x81) == 1);
    assert(!object_has_data(source) && object_has_data(target));
    auto header = song::object(target);
    assert(!header.track_channel() && !header.transpose() && !header.delay());
    assert(!std::memcmp(header.data(22), "*MERGED*", 9));
    auto first = header.events();
    auto second = first.next();
    assert(first.position() == start + 6 && first.data1() == 65 && first.channel() == 4 && first.data2() == 65);
    assert(second.position() == start + 24 && second.data1() == 67 && second.channel() == 8 && second.data2() == 55);
    auto off = second.next();
    assert(off.position() == start + 54 && off.data1() == 65 && off.channel() == 4 && off.data2() == 0);
    off = off.next();
    assert(off.position() == start + 72 && off.data1() == 67 && off.channel() == 8 && off.next().ends_list());

    // Deny the space warning. Neither list may be committed.
    reset();
    other = allocate(target, 1, "Bass    ");
    put(other, start + 50, 64, 48);
    auto &vars = *loader_variables();
    auto *limit = vars.mem_limit.get();
    vars.mem_limit = loader_pointer(var::write_pointer) + 1024;
    editor_fixture_state()->choice = 1;
    assert(!merge_tracks(source, target, 0));
    vars.mem_limit = limit;
    assert(editor_fixture_state()->alerts == 1 && !loader_word(var::not_recording));
    assert(song::object(source).events().data1() == 60 && song::object(target).events().data1() == 64);
}

void check_channel_split()
{
    reset();
    auto &ui = *editor_fixture_state();
    auto list = song::object(source).events();
    assert(svc_21(list.next().address(), list.data(6 * song::event_size)) == 0);
    list.next().set_raw(0x81234567);
    list.next().set_tail(0x890a);
    auto other = list.next().next();
    put(other, start + 12, 72, 81, 3);
    put(other.next(), start + 24, 72, 0, 3);
    auto system = other.next().next();
    system.set_raw(0x01f00000 + start + 25);
    system.set_tail(0x0102); // same low nibble, outside the channel-message range
    system.next().set_raw(0x82834455);
    system.next().set_tail(0x8090);
    track_parameter_set(3, source, 0xe7);
    track_parameter_set(5, source, -4);
    std::array<unsigned char, 8 * song::event_size> original{};
    std::memcpy(original.data(), list.address(), original.size());

    // There is room for the first attack only. No part of the group may move.
    auto &vars = *loader_variables();
    auto *limit = vars.mem_limit.get();
    auto *end = loader_pointer(var::write_pointer);
    vars.mem_limit = end + song::event_size;
    split_channel_to_track(source, target, 2);
    vars.mem_limit = limit;
    assert(!object_has_data(target) && ui.alerts == 1 && !loader_word(var::not_recording));
    assert(loader_pointer(var::write_pointer) == end && !std::memcmp(original.data(), list.address(), original.size()));

    split_channel_to_track(source, target, 2);
    auto header = song::object(target);
    auto out = header.events();
    assert(header.port_channel() == 0xe3 && header.transpose() == -4);
    assert(!std::memcmp(header.data(22), "*EXTRACT", 9));
    assert(!std::memcmp(out.address(), original.data(), 2 * song::event_size));
    assert(out.next().next().position() == start + 48 && !out.next().next().data2());
    assert(out.next().next().next().ends_list());
    list = song::object(source).events();
    assert(!std::memcmp(list.address(), original.data() + 2 * song::event_size, 4 * song::event_size));
    assert(song::Event(list.data(4 * song::event_size)).ends_list());
    split_channel_to_track(source, target, 3);
    assert(ui.alerts == 2 && song::object(target).events().data1() == 60);
    split_channel_to_track(source, 34, 15);
    assert(!object_has_data(34) && !loader_word(var::not_recording));
    delete_events_of_channel(source, 0x93, 1);
    assert(song::object(source).events().raw() == 0x01f00000 + start + 25);
    assert(song::object(source).events().next().next().ends_list());
    assert(loader_word(var::preview_track) == source);
    allocate(34, 0, "Empty   ");
    split_channel_to_track(34, 35, 3);
    assert(!object_has_data(35) && !loader_word(var::not_recording));
}

void check_split_commands()
{
    auto &ui = *editor_fixture_state();
    for (short bank : {0, 16}) {
        reset();
        selected_track = bank;
        last_track_row = bank ? 31 : 15;
        if (bank)
            swap_pattern_entries(source, source + bank);
        ui.choice = 1;
        split_channel_command();
        assert(ui.rows == 15 && ui.alerts == 1);
        assert(song::object(source + bank).events().ends_list());
        const auto moved = song::object(source + bank + 2);
        assert(moved.track_channel() == 3 && moved.events().data1() == 60);
        assert(moved.events().next().position() == start + 48);
        assert(!object_has_data(source + (bank ? 0 : 16) + 2));
    }
    reset();
    last_track_row = 31;
    track_parameter_set(3, source, 0xff);
    ui.result = -99;
    ui.to = 17;
    ui.target_pattern = 2;
    ui.target_channel = 3;
    split_channels_to_tracks_command();
    assert(ui.initial_channel == 1 && ui.rows == 1 && selected_pattern == 2);
    assert(split_target_pattern_limit == 98 && split_target_track_limit == 32);
    assert(song::object(64).events().data1() == 60);
    reset();
    track_parameter_set(3, source, 0xe7);
    last_track_row = 15;
    ui.result = 6;
    ui.to = ui.target_pattern = 1;
    ui.target_channel = 3;
    split_channels_to_tracks_command();
    assert(ui.initial_channel == 7 && ui.alerts == 1 && !ui.rows);
    assert(split_target_pattern_limit == 99 && split_target_track_limit == 16);
    assert(song::object(source).events().data1() == 60);
}

void check_embedded_track()
{
    for (unsigned count : {10U, 13U}) {
        reset();
        const auto list = song::object(source).events();
        assert(svc_21(list.address(), list.data((count - 2) * song::event_size)) == 0);
        std::memset(list.address(), 0, count * song::event_size);
        list.set_raw(0x45000000 + start);
        list.set_tail(4 << 9); // pattern 1, track 5
        auto *header = list.data(2 * song::event_size);
        header[3] = 9;
        std::memcpy(header + 22, "Embedded", 8);
        header[30] = 0xff;
        if (count > 10) {
            const song::Event first(list.data(10 * song::event_size));
            put(first, start, 62, 92);
            put(first.next(), start + 96, 62, 0);
            first.next().next().set_raw(0x45000000 + start + 97);
        }
        select_first(source);
        assert(extract_embedded_track(source, -1) == 36);
        const auto result = song::object(36);
        assert(!std::memcmp(result.data(22), "Embedded", 9));
        if (count == 10) {
            assert(result.events().ends_list());
        } else {
            assert(result.track_channel() == 9 && result.data(2)[0] == 44);
            assert(result.events().data1() == 62 && result.events().data2() == 92);
            assert(result.events().next().position() == start + 96);
            assert(result.events().next().next().ends_list());
            assert(song::Event(list.data(12 * song::event_size)).data1() == 0x45);
        }
    }
}

void check_lines()
{
    for (short mode : {2, 3}) {
        reset();
        const auto list = song::object(source).events();
        assert(svc_21(list.address(), list.data(2 * song::event_size)) == 0);
        put(list, start, 60, 75, 0);
        put(list.next(), start, 72, 81, 0);
        put(list.next().next(), start + 48, 60, 0, 0);
        put(list.next().next().next(), start + 60, 72, 0, 0);
        loader_word(var::sort_descending) = mode == 2;
        assert(extract_lines(source, mode, 0) == 0);
        const auto out = song::object(target).events();
        assert(out.data1() == (mode == 2 ? 60 : 72) && out.position() == start);
        assert(out.next().position() == start + (mode == 2 ? 48 : 60) && out.next().data1() == out.data1());
        assert(!out.next().data2() && out.next().next().ends_list());
        assert(!std::memcmp(song::object(target).data(22), "*Ex Line", 9));
        assert(song::object(source).events().data1() == (mode == 2 ? 72 : 60));
        // At 0x12ABE6 set_note_length restores the attack address only.
        // 0x1095D0 sees the decoded release, so both releases remain.
        const auto first_off = song::object(source).events().next();
        assert(first_off.position() == start + 48 && first_off.data1() == 60 && !first_off.data2());
        assert(first_off.next().position() == start + 60 && first_off.next().data1() == 72);
        assert(!first_off.next().data2() && first_off.next().next().ends_list());
        assert(loader_word(var::sort_descending) == (mode == 2));
    }
    loader_word(var::sort_descending) = 0;
    for (unsigned gap : {47U, 48U}) {
        reset();
        const auto list = song::object(source).events();
        assert(svc_21(list.address(), list.data(2 * song::event_size)) == 0);
        put(list, start, 60, 75, 0);
        put(list.next(), start + gap, 72, 81, 0);
        put(list.next().next(), start + 48, 60, 0, 0);
        put(list.next().next().next(), start + 60, 72, 0, 0);
        // A release at the next attack tick leaves both notes on channel 1.
        assert(extract_lines(source, 2, 5) == (gap == 48));
        assert(!object_has_data(target));
        assert(list.channel() == (gap == 48 ? 0U : 4U));
        assert(list.next().channel() == 0 && list.next().next().channel() == list.channel());
        assert(!list.next().next().next().channel());
    }
}

void check_transform_dialog()
{
    reset();
    auto &ui = *editor_fixture_state();
    editor_open = 0;
    for (short object : {33, 34, 48, 64}) {
        auto list = allocate(object, 2, "*Source ");
        put(list, start, 60, 75);
        put(list.next(), start + 48, 60, 0);
    }
    for (short object : {32, 33, 34, 48, 64})
        track_parameter_set(3, object, object == 33 ? 8 : 3);
    track_parameter_set(0, 34, 1); // muted track
    auto *page = allocate(7, 540, "Settings").data(0x5e8);
    std::memset(page, 0, 80);
    init_transform_from_event(99, page);
    page[42] = 2;
    page[2] = 1;
    be_write16(page + 44, 12);
    transform_page_index = 0;
    event_mouse_buttons = 0;
    CHAR_01h_00131ca2 = CHAR_01h_00131ca3 = 0;
    ui.result = 73; // open the pattern-range subdialog
    ui.range_result = 8;
    ui.from = 1;
    ui.to = 2;
    run_transform_dialog(source, 0);
    assert(ui.dialog == 2 && ui.drawn == 2 && ui.object == 48);
    assert(!dialog_depth && !_transform_dialog_active);
    assert(hook_138180.get() == initialize_transform_dialog && hook_138170.get() == refresh_transform_dialog);
    assert(hook_138190.get() == update_transform_field_visibility);
    for (short object : {32, 33, 34, 48, 64}) {
        auto list = song::object(object).events();
        unsigned expected = object == 32 || object == 48 ? 72 : 60;
        assert(list.data1() == expected && list.next().data1() == expected && list.next().next().ends_list());
    }
    CHAR_01h_00131ca2 = CHAR_01h_00131ca3 = 1;
    ui.result = 73;
    ui.range_result = 0;
    run_transform_dialog(source, 0);
    assert(ui.drawn == 2 && song::object(source).events().data1() == 72);
    ui.result = 73;
    ui.range_result = -99;
    ui.to = 1;
    run_transform_dialog(source, 0);
    assert(ui.drawn == 5 && song::object(source).events().data1() == 84);
    assert(song::object(33).events().data1() == 72 && song::object(34).events().data1() == 72);
    assert(song::object(48).events().data1() == 72 && song::object(64).events().data1() == 60);

    // Use the real Transform descriptor table and its packed condition bytes.
    field_page_table = static_cast<int>(st_address(atari_mem + 0x31cbc));
    field_page_data = static_cast<int>(st_address(page));
    page_field_data_offset = 0;
    page[58] = 1;
    hook_138190.get()();
    assert(ui.hidden[27] && ui.hidden[31] && ui.hidden[32] && ui.hidden[39]);
    page[58] = 0;
    page[42] = 2;
    page[0] = 1 * 4 + 2 * 16;
    page[2] = 1 + 16;
    hook_138190.get()();
    assert(!ui.hidden[20] && ui.hidden[21] && !ui.hidden[22] && !ui.hidden[23]);
    assert(!ui.hidden[32] && ui.hidden[33] && ui.hidden[34] && ui.hidden[35] && !ui.hidden[39]);
    field_page_data = static_cast<int>(st_address(page));
    assert(hook_138180.get()(72) == -101 && page[58] == 1);
    assert(hook_138180.get()(68) == -101 && page[58] == 0);
}

void check_transform_arithmetic()
{
    reset();
    auto list = song::object(source).events();
    auto *settings = allocate(7, 540, "Settings").address();
    auto *page = settings + 0x5e8;
    std::memset(page, 0, 80);
    init_transform_from_event(99, page);
    page[42] = 2;
    page[2] = 0x10;
    page[53] = 3;
    settings[0x958 + 3 * 128 + 60] = 79;
    transform_events(source, 0, page);
    assert(list.data1() == 79 && list.next().data1() == 79);

    page[42] = 3;
    page[2] = 8; // fixed fixture value samples the upper endpoint of the random range
    editor_fixture_state()->random_value = 127;
    be_write16(page + 48, 10);
    be_write16(page + 50, 23);
    transform_events(source, 0, page);
    assert(list.data2() == 98 && list.next().data2() == 0);

    // Keep originals and merge an independently transposed pair.
    page[42] = 2;
    page[2] = 1;
    page[58] = 2;
    be_write16(page + 44, 5);
    transform_events(source, 0, page);
    list = song::object(source).events();
    assert(list.position() == start && list.next().position() == start);
    assert(list.data1() == 79 && list.next().data1() == 84);
    auto off = list.next().next();
    assert(off.position() == start + 48 && off.next().position() == start + 48);
    assert(!off.data2() && !off.next().data2() && off.next().next().ends_list());

    reset();
    list = song::object(source).events();
    list.set_raw(0x01700000 + start);
    list.set_tail(25 << 9);
    list.next().set_raw(0xff800000);
    list.next().set_tail(120);
    select_first(source);
    assert(read_hundredths_extension() == 12025);
    std::array<unsigned char, 80> rule{};
    init_transform_from_event(99, rule.data());
    rule[24] = rule[31] = 0x70;
    rule[42] = 3;
    rule[2] = 1;
    be_write16(&rule[44], 185);
    transform_events(source, 0, rule.data());
    assert(list.next().tail() == 122 && list.data2() == 10);
    assert(list.next().is_continuation() && list.next().next().ends_list());
}

void check_transform_cursor()
{
    reset();
    editor_open = 1;
    working_object = source;
    event_column = 3;
    auto list = song::object(source).events();
    assert(svc_21(list.address(), list.data(4 * song::event_size)) == 0);
    for (unsigned index = 0; index < 3; ++index) {
        auto head = song::Event(list.data(index * 2 * song::event_size));
        put(head, start + 96 * index, 60 + index, 75);
        put(head.next(), start + 96 * index + 48, 60 + index, 0);
    }
    select_first(source);
    transform_from_cursor(0);
    assert(list.next().next().data1() == 60 && song::Event(list.data(4 * song::event_size)).data1() == 62);
    select_first(source);
    transform_from_cursor(1);
    assert(loader_pointer(var::event_cursor) == list.address());
    for (unsigned index = 0; index < 6; ++index)
        assert(song::Event(list.data(index * song::event_size)).data1() == 60);
    transform_matching_cursor_events(0);
    assert(song::object(source).events().ends_list());
    editor_open = 0;
}

void check_transform_signature()
{
    reset();
    auto first = allocate(15, 4, "Meter   ");
    auto change = first.next().next();
    first.set_raw(0x37700000 + start);
    first.set_tail(4 << 9);
    first.next().set_raw(0xff800000);
    first.next().set_tail(0);
    change.set_raw(0x37700000 + start + 768);
    change.set_tail(3 << 9);
    change.next().set_raw(0xff800000);
    change.next().set_tail(1);
    signature_changes_enabled = 1;
    position_to_bar(start + 767);
    assert(ticks_per_bar == 768 && ticks_into_bar == 767 && !signature_bar_offset);
    position_to_bar(start + 768);
    assert(ticks_per_bar == 576 && !ticks_into_bar && signature_bar_offset == 1);
    position_to_bar(start + 768 + 595);
    assert(current_bar_number == 1 && ticks_into_bar == 19);
    signature_changes_enabled = 0;
}

void check_track_timing()
{
    auto &ui = *editor_fixture_state();
    struct Timing {
        short operation;
        short grid;
        unsigned attack;
        unsigned expected;
    };
    constexpr std::array cases{
        Timing{0, 48, 23, 0}, Timing{0, 48, 24, 48}, Timing{0, 384, 96, 192},
        Timing{2, 48, 8, 2}, Timing{2, 48, 9, 9}, Timing{2, 48, 40, 46},
        Timing{9, 48, 30, 54}
    };
    for (auto item : cases) {
        reset();
        auto list = song::object(source).events();
        put(list, start + item.attack, 60, 75);
        put(list.next(), start + item.attack + 36, 60, 0);
        ui.random_value = 0x7fff;
        preview_event_value = 0x300;
        quantize_residual_percent = 25;
        quantize_capture_window = 8;
        filter_event_attributes = 7;
        filter_note_on = 1;
        filter_event_extensions = 0;
        const auto cursor = loader_pointer(var::event_cursor);
        quantize_events(source, 0, item.grid, item.operation);
        assert(list.position() == start + item.expected && list.next().position() == start + item.expected + 36);
        assert(list.next().next().ends_list() && list.channel() == 2 && list.data2() == 75);
        assert(loader_pointer(var::event_cursor) == cursor && ui.busy == 1);
        assert(filter_event_attributes == 7 && filter_note_on == 1 && !filter_event_extensions);
    }
    filter_event_attributes = 0;
    filter_note_on = 0;
    reset();
    auto list = song::object(source).events();
    quantize_events(target, 0, 48, 0);
    assert(!ui.busy && !object_has_data(target));
    auto take = allocate(1, 2, "Take    ");
    put(take, start + 17, 64, 87);
    put(take.next(), start + 50, 64, 0);
    loader_word(var::external_sync) = 1;
    select_first(source);
    quantize_events(target, 0, 48, 0);
    loader_word(var::external_sync) = 0;
    assert(take.position() == start && take.next().position() == start + 33);
    assert(!object_has_data(target) && ui.busy == 1);

    // Independent length edit with a missing release. The deferred form
    // writes the new event and clips the preview, without sorting yet.
    reset();
    list = song::object(source).events();
    put(list.next(), start + 48, 70, 88);
    song_header_set(0x20, 4);
    event_column = 0;
    signature_changes_enabled = 0;
    select_first(source);
    edit_note_length(0x7a8, 40000);
    assert(list.position() == start && list.next().position() == start + 40000);
    assert(list.next().data1() == 60 && !list.next().data2() && list.next().next().data1() == 70);
    assert(loader_pointer(var::event_cursor) == list.address());
    assert(be_read16(ldr_preview_length_ptr.get()) == 0x7fff && !ui.redraws);
}

void check_cleanup()
{
    // Same pitch on different channels. A merged retrigger at +8 closes
    // channel 2 at +7, just below the minimum. Channel 3 closes at +30.
    for (short merge : {0, 1}) {
        reset();
        auto list = song::object(source).events();
        assert(svc_21(list.address(), list.data(2 * song::event_size)) == 0);
        put(list, start, 60, 80);
        put(list.next(), start + 8, 60, 72, 3);
        put(list.next().next(), start + 30, 60, 0);
        put(list.next().next().next(), start + 40, 60, 0, 3);
        select_first(source);
        delete_short_notes_in_track(source, merge, 8);
        const auto out = song::object(source).events();
        const auto undo = song::object(2).events();
        assert(undo.position() == start && undo.next().position() == start + 8);
        assert(undo.next().next().next().position() == start + 40);
        assert(!loader_word(var::not_recording) && loader_uword(var::relocate_flags) == 0xb00);
        if (merge) {
            assert(out.position() == start + 8 && out.channel() == 3 && out.data2() == 72);
            assert(out.next().position() == start + 30 && out.next().channel() == 3 && !out.next().data2());
            assert(out.next().next().ends_list());
        } else {
            assert(out.channel() == 2 && out.next().channel() == 3);
            assert(out.next().next().position() == start + 30 && out.next().next().next().position() == start + 40);
        }
    }

    reset();
    auto list = song::object(source).events();
    list.next().set_raw(0x81000001);
    list.next().set_tail(0xfefe);
    select_first(source);
    delete_short_notes_in_track(source, 0, 24);
    list = song::object(source).events();
    assert(list.next().raw() == 0x81000001 && list.next().tail() == 0xfefe);
    assert(list.next().next().position() == start + 24 && !list.next().next().data2());
    assert(list.next().next().next().ends_list());

    for (unsigned gap : {95U, 96U}) {
        reset();
        list = song::object(source).events();
        put(list.next(), start + gap, 60, 86);
        duplicate_note_option = 1;
        delete_double_events(source);
        assert(list.data2() == (gap == 95 ? 86 : 75));
        assert(list.next().ends_list() == (gap == 95));
    }
}

void check_slot_commands()
{
    reset();
    auto &ui = *editor_fixture_state();
    auto list = song::object(source).events();
    put(list, start + 8, 60, 75);
    put(list.next(), start + 56, 60, 0);
    select_first(source);
    // Reserve room for the eight pages after the settings header.
    assert(svc_17(7) == 0);
    auto settings = song::object(7).events();
    assert(svc_21(settings.address(), settings.data(0x2a30)) == 0);
    list = song::object(source).events();
    select_first(source);
    auto *page = static_cast<unsigned char *>(groove_table_address(0));
    std::memset(page, 0, 60);
    std::memset(page, 10, 8);
    page[0] = 4;
    page[40] = 10;
    page[8] = 0xff; // repaired to 48 ticks per segment
    page[16] = 0xff;
    // The real list origin is snapped to a bar. Supply a four-beat
    // meter and clear the offset inherited from the earlier track.
    song_header_set(0x1c, 4);
    bar_length_remainder = 0;
    be_write32(ldr_vars_fld_90_ptr.get(), 0);
    list_header_width = 37;
    quantize_in_slots(source, 1, 0);
    assert(page[8] == 4 && page[16] == 5 && ui.alerts == 1);
    assert(list.position() == start && list.next().position() == start + 48);
    assert(list_start_position == start && list_end_position == start + 2400);
    assert(list_header_width == 37 && !quantize_slot_index);
    // Inspect the actual drawing calls for both slot-quantization rows.
    assert(ui.bar_count >= 2 && ui.first_bar_bottom == event_list_y);
    assert(ui.last_bar[1] == event_list_y + 40);
    assert(ui.edits == 2 && loader_pointer(var::event_cursor) == list.address());

    // Disable every candidate after the successful pass. Undo the
    // previous move, reject the empty page and never replay its stale path.
    page[0] = 10;
    quantize_in_slots(source, 0, 0);
    assert(list.position() == start + 8 && list.next().position() == start + 56);
    assert(ui.alerts == 2 && ui.edits == 4 && quantize_segment_count == 0);
    assert(quantize_segment_start == INT32_MAX && list.next().next().ends_list());
    track_parameter_set(4, source, 11);
    edit_slot_quantize(source);
    assert(ui.dialog == 27 && page_has_refresh_hook && _slot_quantize_setting);
    assert(hook_13817c.get() == apply_slot_quantize_settings);
    (*hook_13817c)();
    assert(!_slot_quantize_setting && ui.edits == 6);
    (*hook_13817c)();
    assert(ui.edits == 6);
    set_quantize_command();
    assert(ui.dialog == 26 && page_has_change_hook && hook_138170.get() == redraw_groove_grid_page);
    assert(groove_selection_index == 0);
}

void check_editor_rows()
{
    reset();
    auto &ui = *editor_fixture_state();
    auto list = song::object(source).events();
    assert(!svc_21(list.address(), list.data(10 * song::event_size)));
    auto event = [&](int index) { return list.data(index * song::event_size); };
    for (unsigned index = 0; index < 12; ++index)
        put(song::Event(event(index)), start + 24 * index, 60 + index, 75);
    std::array<unsigned char, 13 * song::event_size> before{};
    std::memcpy(before.data(), list.address(), before.size());
    save_restore_filter_flags(1, 0);
    select_first(source);
    editor_open = 0;
    arrange_view_active = 0;
    previous_follow_position = 0;
    event_line_state = 0;
    editor_cursor_motion = 0;
    arrange_list_x = 3;
    arrange_list_y = 32;
    scr_font_height = 8;
    arrange_visible_rows = 4;
    editor_half_rows = 2;
    arrange_cursor_row = 2;
    edit_interrupt_state = 0;
    assert(count_events() == 12);
    previous_slider_position = previous_slider_size = -999;
    auto expect = [&](int center) {
        assert(arrange_cursor_row == 2 && loader_pointer(var::event_cursor) == event(center));
        for (int row = 0; row <= 4; ++row) {
            int index = center - 2 + row;
            auto address = index < 0 || index >= 12 ? 0U : st_address(event(index));
            assert(be_read32(atari_mem + 0x383e6 + row * 4) == address);
        }
    };
    set_loader_pointer(var::event_cursor, event(2));
    redraw_editor();
    expect(2);
    assert(ui.row_inverts == 1 && !ui.column_inverts && ui.sliders == 1);
    assert(ui.slider == 0 && ui.thumb == 1000);
    editor_open = 1;
    draw_editor_view(0);
    expect(2);
    assert(ui.row_inverts == 1 && ui.column_inverts == 1 && ui.sliders == 2);
    assert(ui.slider == 181 && ui.thumb == 363);

    for (int index = 3; index < 12; ++index) {
        editor_cursor_down();
        expect(index);
        assert(ui.scroll == 8 * (index - 2) && ui.baseline == 64);
    }
    editor_cursor_down();
    expect(11);
    assert(ui.scroll == 72 && ui.blanks == 2 && ui.labels == 1);
    for (int index = 10; index >= 0; --index) {
        editor_cursor_up();
        expect(index);
        assert(ui.scroll == 8 * (index - 2) && ui.baseline == 32);
    }
    editor_cursor_up();
    expect(0);
    assert(ui.scroll == -16 && ui.blanks == 4 && editor_cursor_motion == 20);
    page_editor_cursor(1);
    expect(4);
    page_editor_cursor(0);
    expect(0);
    assert(!select_event_row(1, -3)); // blank first row
    assert(select_event_row(3, 10)); // last visible row
    assert(arrange_cursor_row == 4 && event_column == 3 && editor_cursor_position == start + 48);
    assert(step_input_pending == 1 && loader_pointer(var::event_cursor) == event(2));
    page_editor_cursor(2);
    assert(arrange_cursor_row == 3 && loader_pointer(var::event_cursor) == event(1));

    working_object = source;
    count_events();
    assert(goto_event_position(static_cast<long>(st_address(event(5))), 1));
    expect(5);
    assert(!goto_event_position(static_cast<long>(st_address(event(5)) + 1), 0));
    assert(loader_uword(var::status_word) == 0x25 && ui.alerts == 1);
    loader_uword(var::status_word) = 0;
    expect(5);
    previous_follow_position = start + 9 * 24;
    editor_cursor_down();
    expect(8);
    previous_follow_position = 0;
    event_mouse_y = 100;
    ui.drag_samples = 2;
    ui.drag_y = 96;
    drag_editor_cursor();
    expect(6);
    assert(!editor_cursor_motion && !event_mouse_buttons);
    assert(!std::memcmp(before.data(), list.address(), before.size()));

    // Cancel a long traversal, then continue with the same cursor.
    edit_interrupt_state = 30001;
    ui.key_ready = 1;
    ui.choice = 2;
    assert(check_panic_key() && ui.polls == 1 && ui.alerts == 2);
    assert(edit_interrupt_state == -20000 && loader_pointer(var::event_cursor) == event(6));
    ui.choice = 1;
    edit_interrupt_state = 30001;
    assert(!check_panic_key() && ui.polls == 2 && ui.busy == 1);
    assert(loader_pointer(var::event_cursor) == event(7));
    edit_interrupt_state = 30001;
    ui.key_ready = 0;
    assert(!check_panic_key() && !edit_interrupt_state && ui.polls == 3);
    assert(loader_pointer(var::event_cursor) == event(8));

    // An empty editor clears every address and does not invert a row.
    set_loader_pointer(var::event_cursor, event(12));
    short inversions = ui.row_inverts;
    editor_open = 0;
    redraw_editor();
    assert(ui.row_inverts == inversions);
    for (int row = 0; row <= 4; ++row)
        assert(!be_read32(atari_mem + 0x383e6 + row * 4));
    assert(!std::memcmp(before.data(), list.address(), before.size()));
    save_restore_filter_flags(0, 0);
}

void check_event_order()
{
    for (short descending : {0, 1}) {
        reset();
        auto list = song::object(source).events();
        auto slot = [list](unsigned index) { return song::Event(list.data(index * song::event_size)); };
        assert(!svc_21(slot(1).address(), slot(2).address()));
        slot(1).set_raw(0x81234567);
        slot(1).set_tail(0x89ab);
        select_first(source);
        loader_word(var::sort_descending) = descending;
        loader_word(var::external_sync + 4) = 0;
        editor_cursor_position = start;
        step_note_length = 96;
        editor_event_total = 3;
        edited_event_count = 0;
        arrange_cursor_row = 0;
        editor_half_rows = 2;
        working_object = source;
        assert(!insert_step_note(start + 12, 0x94, 72, 0));
        assert(insert_step_note(start + 12, 0x94, 72, 83));
        assert(editor_event_total == 5 && edited_event_count == 2 && arrange_cursor_row == 1);
        // Same tick, opposite note order. The extension stays on pitch 60.
        const unsigned old = descending ? 1 : 0;
        const unsigned added = descending ? 0 : 2;
        assert(slot(old).raw() == (0x3c900000U | start) && slot(old).tail() == 0x9702);
        assert(slot(old + 1).raw() == 0x81234567 && slot(old + 1).tail() == 0x89ab);
        assert(slot(added).raw() == (0x48900000U | start) && slot(added).tail() == 0xa704);
        assert(slot(3).raw() == (0x3c900000U | (start + 48)) && slot(3).tail() == 0x102);
        assert(slot(4).raw() == (0x48900000U | (start + 96)) && slot(4).tail() == 0x104);
        assert(slot(5).ends_list() && loader_pointer(var::event_cursor) == slot(added).address());
        note_off_cached = 0;
        event_position_edit_mode = 0;
        matrix_redraw_inhibit = 0;
        edit_event_position(0x7a7, start + 24);
        assert(slot(0).data1() == 60 && slot(1).raw() == 0x81234567);
        assert(slot(2).position() == start + 24 && slot(2).data1() == 72);
        assert(slot(3).position() == start + 48 && slot(4).position() == start + 120);
        assert(loader_pointer(var::event_cursor) == slot(2).address());

        // While running, step input uses the supplied tick.
        loader_word(var::external_sync + 4) = 1;
        step_note_length = 6;
        assert(insert_step_note(start + 36, 0x91, 56, 76));
        assert(slot(3).position() == start + 36 && slot(3).data1() == 56 && slot(3).channel() == 1);
        assert(slot(4).position() == start + 42 && !slot(4).data2() && slot(4).channel() == 1);
        assert(slot(7).ends_list() && loader_pointer(var::event_cursor) == slot(3).address());
        loader_word(var::external_sync + 4) = 0;
        note_off_cached = 0;
    }
    loader_word(var::sort_descending) = 0;
}

void check_full_editor()
{
    reset();
    auto &vars = *loader_variables();
    auto *limit = vars.mem_limit.get();
    auto *end = loader_pointer(var::write_pointer);
    auto list = song::object(source).events();
    std::array<unsigned char, 3 * song::event_size> before{};
    std::memcpy(before.data(), list.address(), before.size());
    auto unchanged = [&] {
        assert(loader_pointer(var::write_pointer) == end);
        assert(loader_pointer(var::event_cursor) == list.address());
        assert(editor_event_total == 2 && edited_event_count == 0 && !arrange_cursor_row);
        assert(!std::memcmp(before.data(), list.address(), before.size()));
        assert(loader_uword(var::status_word) == 0x100);
        loader_uword(var::status_word) = 0;
    };
    editor_event_total = 2;
    edited_event_count = 0;
    arrange_cursor_row = 0;
    editor_half_rows = 2;
    editor_cursor_position = start;
    list_start_position = start;
    list_ticks_per_pixel = 4;
    list_quantize_enabled = 0;
    default_event_pending = 0;
    loader_word(var::external_sync) = 0;
    loader_word(var::external_sync + 4) = 0;
    loader_word(var::external_sync + 14) = 0;
    // Enough space for one record. Refuse a pair, including a split
    // reservation that has already copied the matching release.
    vars.mem_limit = end + 2 * song::event_size;
    assert(!insert_step_note(start, 0x95, 55, 85));
    unchanged();
    assert(!insert_list_grid_event(0x90, 72, start, list.address(), 36));
    unchanged();
    std::array<unsigned char, 16> from{0x92, 60}, to{0x94, 72};
    remap_list_row_events(1, from.data(), to.data());
    assert(editor_fixture_state()->alerts == 1);
    unchanged();
    update_default_event_preview();
    assert(!default_event_pending);
    unchanged();
    vars.mem_limit = end + song::event_size;
    duplicate_cursor_event();
    unchanged();
    assert(insert_event(0xb0, 0));
    unchanged();
    vars.mem_limit = limit;
    remap_list_row_events(1, from.data(), to.data());
    assert(loader_pointer(var::write_pointer) == end + 12);
    assert(list.data1() == 72 && list.channel() == 4 && list.data2() == 75);
    assert(list.next().data1() == 60 && list.next().channel() == 2);
    auto release = list.next().next();
    assert(release.data1() == 72 && release.channel() == 4 && !release.data2());
    assert(release.next().data1() == 60 && release.next().channel() == 2 && release.next().next().ends_list());
}

void check_editor_undo()
{
    reset();
    midi_panel_active = 0;
    const auto original = song::object(source);
    auto list = original.events();
    std::array<unsigned char, 3 * song::event_size> before{};
    std::memcpy(before.data(), list.address(), before.size());
    save_track_for_undo();
    assert(!object_has_data(source) && song::object(2) == original);
    assert(song_header_get(0x24) == source && saved_track_number == source);
    assert(!std::memcmp(&recorded_track_data, "*Source ", 9));
    assert(!std::memcmp(original.data(22), "*UNDO", 5));
    assert(!std::memcmp(original.events().address(), before.data(), before.size()));
    assert(loader_uword(var::relocate_flags) == 0xb00);
    // Saving an empty track must leave the previous undo entry alone.
    save_track_for_undo();
    assert(!object_has_data(source) && song::object(2) == original);
    auto replacement = allocate(source, 1, "New take");
    put(replacement, start + 1, 49, 98);
    assert(svc_0C(0x6100) == source);
    assert(song::object(source) == original && song::object(2).events().address() == replacement.address());
    assert(!std::memcmp(song::object(source).events().address(), before.data(), before.size()));
    assert(svc_0C(0x6100) == source);
    assert(song::object(source).events().data1() == 49 && song::object(2) == original);
    // Replacing a populated undo slot can relocate the new take.
    save_track_for_undo();
    assert(!object_has_data(source));
    assert(svc_0C(0x6100) == source && !object_has_data(2));
    assert(song::object(source).events().data1() == 49 && song::object(source).events().next().ends_list());
}

void check_editor_controls()
{
    reset();
    auto &ui = *editor_fixture_state();
    auto *tree = song::base() + 0x6000;
    std::memset(tree, 0, 48 * 24);
    editor_page_tree = tree;
    editor_open = 1;
    screen_rez = 2;
    work_x = 4;
    work_y = 10;
    work_width = 620;
    work_height = 388;
    scr_width = 640;
    arrange_list_x = 150;
    arrange_list_y = 64;
    arrange_visible_rows = 8;
    arrange_cursor_row = 0;
    scr_font_height = 16;
    text_baseline = 13;
    event_preview_enabled = 1;
    hyper_display_enabled = score_task_active = matrix_display_enabled = 0;
    compute_editor_layout();
    auto state = [tree](unsigned item) { return be_read16(tree + item * 24 + 10); };
    assert(handle_editor_filter_click(8) == 999);
    assert(filter_note_on == 1 && state(8) == 8);
    assert(ui.drawn == 8 && ui.clip[0] == 4 && ui.clip[1] == 10 && ui.clip[2] == 620 && ui.clip[3] == 391);
    assert(handle_editor_filter_click(8) == 999 && !filter_note_on && !state(8));
    set_editor_filter_button(8, 1);
    set_editor_filter_button(9, 1);
    assert(filter_special_events && filter_event_extensions && !editor_filter_nine_off);
    assert(state(18) == 8 && state(17) == 8);
    set_editor_filter_button(10, 0);
    assert(filter_event_extensions && state(17) == 8);
    set_editor_filter_button(8, 0);
    set_editor_filter_button(9, 0);
    set_editor_filter_button(10, 0);
    assert(!filter_special_events && !filter_event_extensions && editor_filter_nine_off);

    // Every column boundary belongs to its left neighbor. Use a fresh
    // target row on each click so a second click cannot edit the field.
    constexpr std::array<int, 5> edges{104, 168, 184, 224, 256};
    auto first = song::object(source).events();
    be_write32(atari_mem + 0x383e6, st_address(first.address()));
    be_write32(atari_mem + 0x383ea, st_address(first.next().address()));
    event_mouse_buttons = 1;
    for (unsigned index = 0; index < edges.size(); ++index) {
        for (int delta = 0; delta <= 1; ++delta) {
            event_mouse_x = static_cast<short>(150 + edges.at(index) + delta);
            event_mouse_y = static_cast<short>(delta ? 60 : 76);
            event_editor_click();
            assert(event_column == static_cast<short>(index + delta));
            assert(arrange_cursor_row == 1 - delta);
            assert(loader_pointer(var::event_cursor) == (delta ? first.address() : first.next().address()));
            assert(loader_word(var::request_preview) == 1);
        }
    }

    // A held separator updates the visible rows. A quick release does not.
    event_mouse_x = 200;
    event_mouse_y = 192;
    ui.drag_samples = 2;
    ui.drag_y = 192;
    ui.drop_y = 160;
    score_task_active = 1;
    event_editor_click();
    assert(arrange_visible_rows == 8);
    ui.drag_samples = 501;
    event_mouse_buttons = 1;
    event_editor_click();
    assert(arrange_visible_rows == 6 && editor_list_bottom == 160 && arrange_cursor_row == 3);
    assert(ui.divider[0] == 208 && ui.divider[1] == 64 && ui.divider[2] == 256 && ui.divider[3] == 496);
    assert(ui.layout_calls == 1 && ui.update_mode == 2);
    score_task_active = 0;
    event_mouse_buttons = 0;

    // A toolbar-only Hyper Edit pane has no space for a full row.
    be_write32(song::base() + song::object_table_offset + 7 * 4, 0x4000);
    list_definition_index = 0;
    locate_list_definition_and_rows();
    std::memset(list_definition.get(), 0, 8);
    event_list_height = 31;
    compute_list_layout();
    assert(list_toolbar_height == 31 && list_visible_rows == 1 && list_row_height == 1);
    event_list_height = 32;
    compute_list_layout();
    assert(list_visible_rows == 1 && list_row_height == 1);
}

// The song header stores eight 8-byte definitions followed by eight sets
// of sixteen 16-byte rows. Use the actual allocator for both objects.
void prepare_hyper_edit()
{
    reset();
    assert(!svc_17(7));
    const auto settings = song::object(7).events();
    assert(!svc_21(settings.address(), settings.data(0x2a30)));
    auto *maps = st_pointer(svc_15(44, 7)) + 0x1e10;
    auto *rows = maps + 64;
    std::memset(maps, 0, 0x840);
    init_list_definitions();
    assert(list_definition_index == -1);
    for (int map = 0; map < 8; ++map) {
        const auto *header = maps + map * 8;
        assert(!header[0] && header[1] == 3 && header[2] == (map == 1 ? 16 : 8));
        assert(header[4] == (map == 1 ? 0x0c : 0x4c));
        for (int index = 0; index < 16; ++index) {
            const auto *row = rows + map * 256 + index * 16;
            if (!map)
                assert(row[0] == 0x90 && row[1] == 36 + index);
            else if (map == 1 && index < 4) {
                constexpr unsigned status[] = {0xb0, 0xb0, 0xd0, 0xe0};
                constexpr unsigned selector[] = {7, 1, 0, 0};
                assert(row[0] == status[index] && row[1] == selector[index]);
            } else
                assert(row[0] == 0x60);
            assert(row[2] == 4 && be_read16(row + 6) == 16);
            assert(!std::memcmp(row + 8, atari_mem + 0x32e72, 8));
        }
    }
    // A second initialization must preserve a custom map.
    maps[4] = 8;
    rows[0] = 0x92;
    rows[1] = 60;
    init_list_definitions();
    assert(list_definition_index == 7 && maps[4] == 8 && rows[0] == 0x92 && rows[1] == 60);
    list_definition_index = 0;
    save_restore_filter_flags(1, 0);
    select_first(source);
    be_write16(ldr_click_ticks_ptr.get(), 192);
    be_write16(ldr_preview_object_ptr.get(), source);
    be_write16(ldr_preview_request_ptr.get(), 0);
    be_write32(ldr_vars_fld_90_ptr.get(), 0);
    be_write32(ldr_vars_fld_E8_ptr.get(), 0);
    song_header_set(0x1c, 4);
    signature_changes_enabled = bar_length_remainder = 0;
    ticks_per_bar = 768;
    screen_rez = 2;
    scr_font_height = 16;
    text_baseline = 13;
    event_list_x = 20;
    event_list_y = 32;
    event_list_width = 520;
    event_list_height = 163;
    list_header_width = 80;
    list_start_position = start;
    list_marker_visible = list_header_redraw = list_redraw_state = 0;
    list_drag_active = score_task_active = matrix_display_enabled = 0;
    hyper_display_enabled = event_preview_enabled = 1;
    editor_open = arrange_view_active = previous_follow_position = 0;
    event_line_state = editor_cursor_motion = edit_interrupt_state = 0;
    arrange_visible_rows = 4;
    arrange_cursor_row = editor_half_rows = 2;
    event_key_state = event_mouse_buttons = 0;
    editor_tick_offset = 0;
    update_event_list_bounds();
    compute_list_layout();
    compute_list_end_position();
    count_events();
    assert(list_definition.get() == maps && st_pointer(list_row_table) == rows);
    assert(list_visible_rows == 4 && list_row_height == 33 && list_bar_height == 31);
    assert(list_ticks_per_pixel == 4 && list_bar_pixel_width == 4 && list_end_position == start + 1760);
}

void check_hyper_view()
{
    prepare_hyper_edit();
    auto &ui = *editor_fixture_state();
    // Row 0 ends at y = 32 + 30 + 33. Only the 31-pixel bar is inverted.
    toggle_list_marker(3);
    const short bounds[] = {100, 65, 103, 95};
    assert(list_marker_visible && ui.column_inverts == 1 && ui.write_mode == 1);
    assert(std::equal(std::begin(bounds), std::end(bounds), ui.rectangle));
    assert(list_marker_offset.get() == st_pointer(list_row_table));
    auto bars = ui.bar_count;
    toggle_list_marker(4);
    assert(!list_marker_visible && ui.bar_count > bars && ui.column_inverts == 1);
    toggle_list_marker(2);
    assert(list_marker_visible);
    toggle_list_marker(0);
    assert(!list_marker_visible);
    toggle_list_marker(3);
    bars = ui.bar_count;
    for (int code = 20; code <= 24; ++code)
        dispatch_list_editor_update(code);
    assert(list_marker_visible && ui.column_inverts == 2 && ui.bar_count == bars);
    toggle_list_marker(1);
    assert(!list_marker_visible && ui.bar_count == bars);

    // At the right edge, only the last two available pixels may invert.
    event_list_width = 82;
    update_event_list_bounds();
    compute_list_end_position();
    toggle_list_marker(3);
    assert(list_marker_visible && ui.rectangle[0] == 100 && ui.rectangle[2] == 101);
    toggle_list_marker(1);
    event_list_width = 520;
    update_event_list_bounds();
    compute_list_end_position();
    bars = ui.bar_count;
    assert(draw_vertical_grid_lines(15, 30, 95, 4, 0, 31, 2) == 4 && ui.bar_count == bars);
    assert(draw_vertical_grid_lines(15, 30, 95, 4, 5, 31, 2) == 34);
    assert(ui.bar_count == bars + 3 && ui.last_bar[0] == 29 && ui.last_bar[3] == 31);

    list_page_scroll(0x6400);
    assert(list_start_position == start + 768);
    toggle_list_marker(3);
    assert(!list_marker_visible && ui.column_inverts == 3);
    list_page_scroll(0x6300);
    assert(list_start_position == start);
    draw_list_scrollbar();
    assert(list_scroll_thumb_height == 32 && !list_scroll_thumb_offset);
    event_mouse_y = event_list_bottom;
    for (int first : {4, 8, 12, 12}) {
        drag_list_scrollbar();
        assert(list_definition[0] == first && list_scroll_thumb_offset == 8 * first);
    }
    event_mouse_y = event_list_y;
    for (int first : {8, 4, 0, 0}) {
        drag_list_scrollbar();
        assert(list_definition[0] == first && list_scroll_thumb_offset == 8 * first);
    }
    // The toolbar hit uses a sentinel row outside the definition table.
    list_editor_click(12, 9999, 1);
    assert(be_read32(ldr_song_position_ptr.get()) == static_cast<unsigned>(start + 48) && !ui.transport);
}

void click_hyper_cell(short column, short row, short y, short button)
{
    auto &ui = *editor_fixture_state();
    ui.drag_samples = 1;
    ui.drag_button = button;
    ui.drag_y = y;
    event_mouse_x = 100 + column;
    event_mouse_y = y;
    event_mouse_buttons = button;
    list_editor_click(column, row, 1);
    assert(!ui.drag_samples && !event_mouse_buttons);
}

void check_hyper_grid()
{
    prepare_hyper_edit();
    auto &ui = *editor_fixture_state();
    // Read the object afresh after every insertion or compaction.
    auto first = [] { return song::object(source).events(); };
    auto expect_note = [](song::Event event, unsigned tick, unsigned pitch, int velocity) {
        assert(event.position() == tick && event.channel() == 2);
        assert(event.data1() == pitch && event.data2() == velocity);
    };
    // A click 15 pixels above the baseline gives (15 + 2) * 128 / 31.
    click_hyper_cell(0, 0, 80, 1);
    expect_note(first(), start, 60, 70);
    expect_note(first().next(), start + 48, 60, 0);
    assert(first().next().next().ends_list());
    assert(ui.preview_status == 0x90 && ui.preview_channel == 2);
    assert(ui.preview_note == 60 && ui.preview_velocity == 70);

    // Empty cells can be protected without blocking an existing note.
    list_definition[5] = 1;
    click_hyper_cell(25, 0, 77, 1);
    assert(first().next().next().ends_list());
    click_hyper_cell(0, 0, 77, 1);
    expect_note(first(), start, 60, 82);
    list_definition[5] = 0;
    // At four ticks per pixel, column 25 snaps from tick 100 to tick 96.
    click_hyper_cell(25, 0, 80, 1);
    auto added = first().next().next();
    assert(!list_grid_action && loader_pointer(var::event_cursor) == added.address());
    expect_note(added, start + 96, 60, 70);
    expect_note(added.next(), start + 112, 60, 0);
    assert(added.next().next().ends_list());
    assert(list_definition.get() == st_pointer(svc_15(44, 7)) + 0x1e10);
    assert(list_row_definition(0) == st_pointer(svc_15(44, 7)) + 0x1e50);
    click_hyper_cell(24, 0, 80, 2);
    expect_note(first(), start, 60, 82);
    expect_note(first().next(), start + 48, 60, 0);
    assert(first().next().next().ends_list());

    // An exclusive second drum replaces the first and its release.
    auto *rows = st_pointer(list_row_table);
    rows[3] = 1;
    rows[16] = 0x92;
    rows[17] = 62;
    rows[19] = 1;
    click_hyper_cell(0, 1, 113, 1);
    expect_note(first(), start, 62, 70);
    expect_note(first().next(), start + 16, 62, 0);
    assert(first().next().next().ends_list());
    assert(ui.preview_note == 62 && ui.preview_velocity == 70);
}

void check_hyper_exclusion()
{
    prepare_hyper_edit();
    // Row 1 (pitch 61) owns [72,120). Linked rows on either side lose
    // competing notes. Row 3 breaks the link before pitch 64.
    struct Sample {
        unsigned offset, pitch, velocity;
    };
    constexpr Sample events[] = {
        {72, 60, 75}, {84, 60, 0}, {96, 61, 76}, {96, 64, 77}, {108, 61, 0},
        {108, 64, 0}, {119, 62, 78}, {120, 60, 79}, {131, 62, 0}, {132, 60, 0}
    };
    const auto list = song::object(source).events();
    // The setup already allocated two records.
    assert(!svc_21(list.address(), list.data((std::size(events) - 2) * song::event_size)));
    const auto first = song::object(source).events();
    auto cursor = first;
    for (const auto &event : events) {
        put(cursor, start + event.offset, event.pitch, event.velocity);
        cursor = cursor.next();
    }
    assert(cursor.ends_list());
    constexpr int keep[] = {2, 3, 4, 5, 7, 9};
    std::array<unsigned char, std::size(keep) * song::event_size> kept{};
    auto *out = kept.data();
    for (int index : keep) {
        std::memcpy(out, first.data(index * song::event_size), song::event_size);
        out += song::event_size;
    }
    select_first(source);
    count_events();
    locate_list_definition_and_rows();
    auto *rows = st_pointer(list_row_table);
    for (int index = 0; index < 5; ++index) {
        auto *row = rows + index * 16;
        row[0] = 0x92;
        row[1] = 60 + index;
        row[3] = index != 3;
    }
    enforce_linked_row_exclusion(rows + 16, 0);
    const auto remaining = song::object(source).events();
    assert(!std::memcmp(remaining.address(), kept.data(), kept.size()));
    assert(song::Event(remaining.data(kept.size())).ends_list());
    assert(st_pointer(list_row_table) == st_pointer(svc_15(44, 7)) + 0x1e50);
}

void prepare_matrix()
{
    reset();
    auto *screen = test_screen();
    screen_base = screen;
    std::memset(screen, 0, 32000);
    editor_page_tree = atari_mem + 0x20000;
    be_write32(ldr_vars_fld_44_ptr.get(), st_address(atari_mem + 0x22000));
    screen_rez = 2;
    work_x = 0;
    work_y = 0;
    work_width = scr_width = 640;
    work_height = 400;
    scr_font_height = 16;
    text_baseline = 13;
    arrange_list_x = 160;
    arrange_list_y = 32;
    arrange_visible_rows = 4;
    arrange_cursor_row = editor_half_rows = 2;
    arrange_view_active = editor_open = editor_cursor_motion = 0;
    event_line_state = edit_interrupt_state = event_position_edit_mode = 0;
    event_key_state = event_mouse_buttons = event_column = 0;
    note_off_cached = editor_tick_offset = 0;
    be_write16(ldr_click_ticks_ptr.get(), 192);
    be_write16(ldr_preview_object_ptr.get(), source);
    be_write16(ldr_preview_request_ptr.get(), 0);
    be_write16(ldr_svc12_24_ptr.get(), 0);
    be_write32(ldr_vars_fld_90_ptr.get(), 0);
    be_write32(ldr_vars_fld_E8_ptr.get(), 0);
    song_header_set(0x1c, 4);
    signature_changes_enabled = bar_length_remainder = 0;
    ticks_per_bar = 768;
    hyper_display_enabled = score_task_active = 0;
    matrix_display_enabled = 1;
    matrix_cursor_line_visible = matrix_scroll_inhibit = matrix_redraw_inhibit = 0;
    matrix_redraw_flags = matrix_edit_option = _editor_exit_state = 0;
    matrix_grid_ticks = 48;
    matrix_snap_enabled = 1;
    matrix_zoom_index = 3;
    editor_grid_left = 48;
    editor_grid_top = 64;
    editor_grid_bottom = 256;
    editor_area_right = 304;
    note_column_count = editor_width_chars = 32;
    first_note_column = 48;
    matrix_top_left_address = (long)st_address(screen + 64 * 80 + 6);
    matrix_top_right_address = matrix_top_left_address + 32;
    matrix_bottom_address = (long)st_address(screen + 240 * 80 + 6);
    event_mouse_x = 147;
    event_mouse_y = 68;
    save_restore_filter_flags(1, 0);
    select_first(source);
    count_events();
    compute_matrix_time_range(start);
    assert(matrix_start_position == start && matrix_end_position == start + 768);
    assert(matrix_ticks_per_pixel == 4);
}

void prepare_event_line(short rate = 0)
{
    prepare_matrix();
    be_write16(ldr_svc12_74_ptr.get(), rate);
    be_write16(ldr_svc12_C8_ptr.get(), 0);
    matrix_display_enabled = editor_filter_nine_off = event_edit_mode = 0;
    event_position_edit_mode = field_drag_enabled = 0;
    display_position_ms = display_position_frames = 0;
    boxed_field_text = 0;
    working_object = source;
    editor_open = graphic_display_enabled = 1;
    editor_width_chars = 62;
    ticks_into_bar = 0;
    *editor_fixture_state() = {};
}

void check_event_labels()
{
    prepare_event_line();
    auto &ui = *editor_fixture_state();
    auto label = [&](const char *expected) {
        assert(!std::strcmp(ui.last_text, expected));
        assert(ui.text_left == 417 && ui.text_top == 64);
    };
    for (short value : {0, 1, 63, 64, 127}) {
        draw_controller_name(64, value, 417, 64);
        label(value ? " Sustain ON  " : " Sustain off ");
        draw_controller_name(123, value, 417, 64);
        label(value ? "             " : " All Not. off");
        draw_controller_name(126, value, 417, 64);
        label(value ? " Mono ON     " : " Omni off    ");
    }
    draw_manufacturer_name(0x41, 417, 64);
    label(" Roland      ");
    draw_manufacturer_name(0x51, 417, 64);
    label("   Fostex    ");
    for (short maker : {0, 0x31, 0x3f, 0x4d, 0x7f}) {
        draw_manufacturer_name(maker, 417, 64);
        label("             ");
    }
    ST_EVENT_STATUS = 0x70;
    ST_EVENT_NOTE = 1;
    draw_event_value_name(160, 64);
    label(" abs. Tempo  ");

    ST_EVENT_STATUS = 0xb2;
    ST_EVENT_NOTE = 64;
    ST_EVENT_VELOCITY = 1;
    for (short column : {3, 4, 5}) {
        event_column = column;
        ui.boxed_left = 0;
        draw_cursor_event_value(1);
        assert(ui.boxed_left == (column == 3 ? 352 : column == 4 ? 384 : 417));
        assert(!boxed_field_text && ui.last_number == 1 && ui.last_format == 3);
        label(" Sustain ON  ");
    }

    unsigned char escaped[] = {'A', 10, 'B', 'C', 0, 0x55};
    assert(decode_text_codes(4, escaped) == 3);
    assert(escaped[0] == 'A' && escaped[1] == 0xc2 && escaped[2] == 'C' && escaped[5] == 0x55);
}

void check_event_lines()
{
    prepare_event_line();
    auto &ui = *editor_fixture_state();
    auto note = song::object(source).events();
    std::array<unsigned char, 18> before{};
    std::memcpy(before.data(), note.address(), before.size());
    draw_editor_row_with_background(160, 64);
    assert(ui.field_count == 7 && ui.last_format == 0x28 && ui.last_context == 48);
    assert(ui.field_left == 32 && ui.field_top == 64 && ui.last_number == 0);
    assert(ST_CURSOR_BITS == st_address(note.address()));
    assert(ST_EVENT_TICK == start + 48 && !ST_EVENT_VELOCITY);
    refresh_event_graphic();
    assert(ST_EVENT_TICK == start && ST_EVENT_VELOCITY == 75 && ui.last_context == 48);
    graphic_display_enabled = 0;
    draw_event_line(160, 64);
    assert(ui.last_format == 0x46 && ui.last_number == 48 && ui.field_left == 416);
    assert(!std::memcmp(before.data(), note.address(), before.size()));

    graphic_display_enabled = 1;
    put(note.next(), start + 3, 60, 0);
    select_first(source);
    draw_event_line(160, 64);
    assert(ui.last_context == 24 && note.next().position() == start + 3);
    put(note.next(), start + 3, 61, 0);
    select_first(source);
    draw_event_line(160, 64);
    assert(ui.last_context == 1000 && note.next().next().ends_list());

    // A name spans two six-byte extensions. A "pattern:" placeholder
    // uses the eight-byte pattern name followed by a single space.
    prepare_event_line();
    note = song::object(source).events();
    assert(!svc_21(note.next().address(), note.next().data(18)));
    std::memcpy(pattern_name_address(1), "Drum Kit", 8);
    char placeholder[] = "pattern: ";
    write_arrange_entry_text(placeholder);
    draw_pattern_name(1, 1, 160, 64);
    assert(!std::strcmp(ui.last_text, "Drum Kit ") && !boxed_field_text);
    assert(ui.text_left == 200 && ui.boxed_left == 200);
    char custom[] = "Verse  02";
    write_arrange_entry_text(custom);
    draw_pattern_name(0, 1, 160, 64);
    assert(!std::strcmp(ui.last_text, "Verse  02") && ST_CURSOR_BITS == st_address(note.address()));
}

void check_horizontal_edits()
{
    auto &ui = *editor_fixture_state();
    auto drag = [&](short samples, short x, short y, short drop, short width) {
        ui.drag_samples = samples;
        ui.drag_x = x;
        ui.drag_y = y;
        ui.drop_x = drop;
        ui.resize_width = width;
        drag_note_bar();
    };
    auto expect = [](unsigned tick, unsigned duration) {
        const auto note = song::object(source).events();
        auto off = note.next();
        assert(note.position() == tick && off.position() == tick + duration);
        assert(note.data1() == 60 && off.data1() == 60 && note.data2() == 75 && !off.data2());
        assert(note.channel() == 2 && off.channel() == 2 && off.next().ends_list());
    };

    // x = 32..38, y = 53. Releasing early or leaving the hit area
    // cancels before either GEM box operation.
    for (auto [x, y] : {std::pair{24, 58}, {55, 58}, {32, 21}, {32, 66}}) {
        prepare_event_line();
        drag(501, (short)x, (short)y, 48, 10);
        assert(!ui.drag_kind && ui.drag_samples == 500);
        expect(start, 48);
    }
    prepare_event_line();
    drag(500, 33, 55, 48, 10);
    assert(!ui.drag_kind);
    expect(start, 48);

    // With a 48-tick grid the first positive snap occurs at tick 36.
    // The end grip still moves the note above the vertical threshold.
    for (short rate : {0, 1}) {
        for (short pixels : {2, 3, 4, 5, 6, 11}) {
            prepare_event_line(rate);
            drag(501, 36, 58, 32 + pixels, 10);
            assert(ui.drag_kind == 4 && ui.clip[0] == 32 && ui.clip[1] == 53);
            assert(ui.clip[2] == (rate ? 4 : 7) && ui.clip[3] == 13);
            unsigned delta = pixels * (rate ? 16 : 8);
            expect(start + (delta + 12) / 48 * 48, 48);
        }
        for (short width : {2, 3, 8, 14}) {
            prepare_event_line(rate);
            event_column = 3;
            field_drag_enabled = 1;
            drag(501, 37, 59, 32, width);
            assert(ui.drag_kind == 3 && ui.clip[2] == 2 && ui.clip[3] == 8);
            assert(event_column == 3 && field_drag_enabled == 1);
            expect(start, std::max(1, width - 2) * (rate ? 16 : 8));
        }
    }
}

void check_matrix_display()
{
    prepare_matrix();
    auto &ui = *editor_fixture_state();
    const auto list = song::object(source).events();
    // Pitch 60 occupies x = 144..151. The note spans twelve scanlines.
    for (short x = 144; x < 152; ++x) {
        event_mouse_x = x;
        assert(note_bar_column_at_mouse() == 60);
    }
    event_mouse_x = 47;
    assert(note_bar_column_at_mouse() == -1 && matrix_note_at_mouse() == 2);
    event_mouse_x = 304;
    assert(note_bar_column_at_mouse() == -1);
    event_mouse_x = 147;
    event_mouse_y = 63;
    assert(matrix_note_at_mouse() == 2);
    event_mouse_y = 68;
    draw_note_bar_area(1);
    const short bounds[] = {146, 271, 151, 277};
    assert(_editor_exit_state && note_bar_state == 60 && ui.column_inverts == 1);
    assert(std::equal(std::begin(bounds), std::end(bounds), ui.rectangle));
    draw_note_bar_area(1);
    assert(ui.column_inverts == 1);
    draw_note_bar_area(0);
    assert(!_editor_exit_state && ui.column_inverts == 2 && ui.write_mode == 1);

    // Keep the release selected while rendering and searching the attack.
    set_loader_pointer(var::event_cursor, list.next().address());
    (*ldr_direct_0)();
    redraw_matrix_note_view();
    const short bar[] = {145, 75, 12, 12, 6, 0};
    assert(ui.bar_count == 1 && std::equal(std::begin(bar), std::end(bar), ui.last_bar));
    assert(loader_pointer(var::event_cursor) == list.next().address());
    assert(ST_EVENT_TICK == start + 48 && !ST_EVENT_VELOCITY);
    for (int y = 64; y < 79; ++y) {
        event_mouse_y = y;
        assert(matrix_note_at_mouse() == 0);
        assert(st_pointer(matrix_hit_tick) == list.address() && matrix_hit_event == start);
        assert(matrix_selected_note == 0x92 && matrix_selected_value == 75 && step_note_length == 48);
        assert(matrix_click_mode == (y >= 74));
        assert(editor_cursor_position == static_cast<int>(start) + 4 * (y - 64));
        assert(loader_pointer(var::event_cursor) == list.next().address() && ST_EVENT_TICK == start + 48);
    }
    event_mouse_y = 79;
    assert(matrix_note_at_mouse() == 1);

    // Crossing a 16-bit boundary checks both halves of the playhead tick.
    matrix_start_position = 65520;
    auto lines = ui.lines;
    update_matrix_cursor_line(1, 1, 16, 0);
    assert(matrix_cursor_line_visible && ui.lines == lines + 1);
    assert(matrix_cursor_line_points == 49 && matrix_cursor_line_x2 == 304);
    assert(matrix_cursor_line_y1 == 72 && matrix_cursor_line_y2 == 72);
    update_matrix_cursor_line(1, 1, 16, 0);
    assert(ui.lines == lines + 1);
    update_matrix_cursor_line(0x80, 0, 0, -4);
    assert(matrix_cursor_line_y1 == 68 && matrix_cursor_line_y2 == 68);
    update_matrix_cursor_line(0, 0, 0, 0);
    assert(!matrix_cursor_line_visible && ui.lines == lines + 2 && ui.write_mode == 1);
}

void check_matrix_controls()
{
    prepare_matrix();
    auto &ui = *editor_fixture_state();
    auto key = [](short code, short modifiers = 0) {
        key_scan_word = code;
        event_key_state = modifiers;
        matrix_editor_click(12);
    };
    key(0x6400);
    assert(matrix_start_position == start + 768);
    key(0x6300);
    assert(matrix_start_position == start);
    key(0x6400, 1);
    assert(matrix_start_position == start + 64 && ui.scroll == 16);
    key(0x6300, 1);
    assert(matrix_start_position == start && !ui.scroll);
    assert(ui.key_delay == 11 && ui.key_repeat == 6);
    key(0x6000);
    assert(matrix_zoom_index == 4 && matrix_ticks_per_pixel == 6 && matrix_end_position == start + 1152);
    key(0x6000, 1);
    assert(matrix_zoom_index == 3 && matrix_ticks_per_pixel == 4);
    key(0x1e00);
    assert(first_note_column == 36 && !matrix_redraw_flags);
    key(0x1e00, 1);
    assert(first_note_column == 48);

    for (int delta : {0, 24, 35, 36, 47, 48, 83, 84}) {
        editor_cursor_position = start + delta;
        snap_matrix_cursor_position();
        const int snapped = delta < 36 ? 0 : delta < 84 ? 48 : 96;
        assert(editor_cursor_position == static_cast<int>(start) + snapped);
    }
    matrix_snap_enabled = 0;
    editor_cursor_position = start + 37;
    snap_matrix_cursor_position();
    assert(editor_cursor_position == start + 37);

    // One beat per screen. First snap to the bar, then step in beats.
    editor_grid_bottom = 112;
    compute_matrix_time_range(start + 577);
    assert(matrix_start_position == start + 576 && matrix_end_position == start + 768);
    compute_matrix_time_range(0xfffff);
    assert(matrix_start_position == start);
    compute_matrix_time_range(-1);
    assert(!matrix_start_position);
    scroll_matrix_note_view(0);
    assert(!matrix_start_position && !ui.scroll);
    matrix_start_position = 0xffeff;
    scroll_matrix_note_view(1);
    assert(matrix_start_position == 0xffeff && !ui.scroll);
}

void check_matrix_edits()
{
    auto drag = [](short x, short y, short new_x, short new_y) {
        auto &ui = *editor_fixture_state();
        event_mouse_x = x;
        event_mouse_y = y;
        event_mouse_buttons = ui.drag_button = 1;
        ui.drag_samples = 501;
        ui.drag_x = new_x;
        ui.drag_y = new_y;
        matrix_editor_click(11);
        assert(!event_mouse_buttons && !matrix_scroll_inhibit && !matrix_redraw_inhibit);
    };
    auto expect = [](unsigned tick, unsigned pitch, unsigned length) {
        const auto note = song::object(source).events();
        assert(note.position() == tick && note.data1() == pitch && note.data2() == 75);
        auto off = note.next();
        assert(off.position() == tick + length && off.data1() == pitch && !off.data2());
        assert(note.channel() == 2 && off.channel() == 2 && off.next().ends_list());
    };

    prepare_matrix();
    // Horizontal movement wins over the simultaneous vertical movement.
    drag(147, 68, 171, 82);
    expect(start, 63, 48);
    prepare_matrix();
    // A one-pixel horizontal wobble leaves the drag on the time axis.
    drag(147, 68, 148, 79);
    expect(start + 48, 60, 48);
    prepare_matrix();
    drag(147, 76, 147, 82);
    expect(start, 60, 72);

    // A right click in an empty cell inserts a snapped pair. Clicking
    // that bar with the same button removes both records.
    prepare_matrix();
    working_object = source;
    matrix_selected_note = 0x94;
    matrix_selected_value = 81;
    step_note_length = 36;
    event_mouse_x = 163; // pitch 62
    event_mouse_y = 89;  // 100 ticks, snapped to 96
    event_mouse_buttons = 2;
    matrix_editor_click(11);
    auto added = song::object(source).events().next().next();
    assert(added.position() == start + 96 && added.data1() == 62 && added.channel() == 4 && added.data2() == 81);
    assert(added.next().position() == start + 132 && added.next().data1() == 62);
    assert(!added.next().data2() && added.next().channel() == 4 && added.next().next().ends_list());
    assert(!matrix_scroll_inhibit);
    event_mouse_buttons = 2;
    matrix_editor_click(11);
    expect(start, 60, 48);
}

void check_step_entry()
{
    reset();
    save_restore_filter_flags(1, 0);
    editor_open = 1;
    working_object = source;
    arrange_visible_rows = 4;
    arrange_cursor_row = 0;
    editor_half_rows = 2;
    editor_cursor_position = start + 6;
    step_input_count = 6;
    step_input_pending = 1;
    step_input_mode = 1;
    step_input_enabled = 1;
    step_note_length = 6;
    matrix_grid_ticks = 24;
    event_column = 0;
    note_off_cached = 0;
    loader_word(var::double_rate) = 0;
    loader_word(var::external_sync) = 0;
    loader_word(var::external_sync + 4) = 0;
    loader_word(var::external_sync + 14) = 0;
    song_header_set(0x325, 0);
    select_first(source);
    remember_events_end();
    auto *input = loader_pointer(var::write_pointer);
    auto append = [](short pitch, short velocity) {
        loader_word(var::decoded_flags) = 0;
        loader_word(var::decoded) = 0x94;
        loader_byte(var::decoded_note) = static_cast<unsigned char>(pitch);
        loader_word(var::decoded_velocity) = velocity;
        loader_word(var::decoded_port) = 16;
        loader_long(var::event_position) = start + 100;
        assert(!svc_2B());
    };
    append(65, 81);
    append(69, 82);
    append(65, 0);
    append(69, 0);
    append(72, 83);
    append(72, 0);
    std::array<unsigned char, 6 * song::event_size> recorder{};
    std::memcpy(recorder.data(), input, recorder.size());
    loader_word(var::external_sync) = 1;
    step_input_poll();
    assert(st_pointer(step_input_target_tick) == input);
    loader_word(var::external_sync) = 0;
    loader_word(var::external_sync + 14) = 1;
    step_input_poll();
    assert(st_pointer(step_input_target_tick) == input);
    loader_word(var::external_sync + 14) = 0;
    step_input_poll();
    assert(!step_input_pending && !step_input_count && !saved_end_state);
    assert(st_pointer(step_input_target_tick) == loader_pointer(var::write_pointer));
    assert(st_pointer(step_input_target_tick) == input + 12 * song::event_size);
    assert(!std::memcmp(input + 6 * song::event_size, recorder.data(), recorder.size()));
    const auto list = song::object(source).events();
    auto expect = [list] {
        constexpr std::array<unsigned, 8> pitch{60, 65, 69, 65, 69, 72, 72, 60};
        constexpr std::array<unsigned, 8> tick{0, 12, 12, 18, 18, 36, 42, 48};
        constexpr std::array<unsigned, 8> velocity{75, 81, 82, 0, 0, 83, 0, 0};
        for (unsigned index = 0; index < pitch.size(); ++index) {
            song::Event event(list.data(index * song::event_size));
            unsigned channel = index == 0 || index == 7 ? 2 : 4;
            assert(event.raw() == ((pitch.at(index) << 24) | 0x900000U | (start + tick.at(index))));
            assert(event.tail() == ((velocity.at(index) << 9) | 0x100U | channel));
        }
        assert(song::Event(list.data(pitch.size() * song::event_size)).ends_list());
    };
    expect();
    step_input_poll();
    expect();
    matrix_grid_ticks = 0;
    assert(step_input_grid_ticks(20) == 21);
    matrix_grid_ticks = 48;
    assert(step_input_grid_ticks(15) == 17 && step_input_grid_ticks(23) == 24);
    assert(step_input_grid_ticks(48) == 96 && step_input_grid_ticks(63) == 64);
    step_input_mode = step_input_enabled = 0;
    save_restore_filter_flags(0, 0);
}

// Pair attacks and releases directly from the demo bytes by pitch and
// channel. Run each complete pair in isolation, independent of the loader's
// matching code. A retrigger replaces the prior, still unmatched attack.
unsigned check_demo_timing(const unsigned char *records, std::size_t bytes)
{
    std::array<const unsigned char *, 128 * 16> attacks{};
    assert(svc_0D() == 0);
    const auto list = allocate(source, 2, "Timing  ");
    preview_event_value = 0x300;
    unsigned tested = 0;
    for (std::size_t offset = 0; offset < bytes; offset += song::event_size) {
        const auto *event = records + offset;
        if (event[0] & 0x80)
            continue;
        const auto status = event[1] & 0xf0;
        if (status != 0x90 && status != 0x80)
            continue;
        auto &attack = attacks.at(16 * event[0] + (event[5] & 15));
        if (status == 0x90 && (event[4] >> 1)) {
            attack = event;
            continue;
        }
        const auto *head = attack;
        attack = nullptr;
        if (!head)
            continue;
        unsigned tick = be_read32(head) & 0xfffff;
        unsigned end = be_read32(event) & 0xfffff;
        const unsigned snapped = ((tick + 24) / 48) * 48;
        if (end <= tick || snapped + (end - tick) >= 0xfffff)
            continue;

        std::memcpy(list.address(), head, song::event_size);
        std::memcpy(list.next().address(), event, song::event_size);
        select_first(source);
        quantize_events(source, 0, 48, 0);
        const auto biased = 128 + snapped - tick;
        assert(list.raw() == ((be_read32(head) & 0xfff00000U) | snapped));
        assert(list.tail() == ((be_read16(head + 4) & 0xfe0fU) | ((biased / 8) << 4)));
        assert(list.next().raw() == ((be_read32(event) & 0xfff00000U) | (snapped + end - tick)));
        assert(list.next().tail() == ((be_read16(event + 4) & 0xfe0fU) | ((16 + biased % 8) << 4)));
        assert(list.next().next().ends_list());
        // Re-read the original records before editing. The expected
        // change is exactly two pitch bytes, including explicit note-offs.
        std::array<unsigned char, 2 * song::event_size> expected{};
        std::memcpy(expected.data(), head, song::event_size);
        std::memcpy(&expected.at(song::event_size), event, song::event_size);
        std::memcpy(list.address(), expected.data(), expected.size());
        select_first(source);
        note_off_cached = 0;
        // Use the untouched disk bytes as the expected pitch, tick,
        // channel and length. Start from the release so that a scan
        // which forgets to restore the loader cursor also fails.
        editor_grid_left = 48;
        editor_grid_top = 64;
        first_note_column = head[0] > 12 ? head[0] - 12 : 0;
        note_column_count = 32;
        matrix_ticks_per_pixel = 4;
        matrix_start_position = tick;
        matrix_end_position = tick + 768;
        event_mouse_x = 48 + 8 * (head[0] - first_note_column) + 4;
        event_mouse_y = 64;
        set_loader_pointer(var::event_cursor, list.next().address());
        (*ldr_direct_0)();
        assert(matrix_note_at_mouse() == 0);
        assert(st_pointer(matrix_hit_tick) == list.address() && static_cast<unsigned>(matrix_hit_event) == tick);
        assert(prior_editor_note == head[0] && matrix_selected_note == (0x90 | (head[5] & 15)));
        assert(matrix_selected_value == (head[4] >> 1) && static_cast<unsigned>(step_note_length) == end - tick);
        assert(loader_pointer(var::event_cursor) == list.next().address() && static_cast<unsigned>(ST_EVENT_TICK) == end);
        assert(!std::memcmp(list.address(), expected.data(), expected.size()));
        // Check the horizontal row against the original tick difference.
        // Drawing a duration restores the attack address only. Refreshing
        // its bar decodes the attack again and clamps short notes visually.
        select_first(source);
        editor_open = 1;
        graphic_display_enabled = editor_filter_nine_off = event_edit_mode = 0;
        arrange_list_x = 160;
        arrange_list_y = 32;
        arrange_cursor_row = 2;
        scr_font_height = 16;
        auto &ui = *editor_fixture_state();
        draw_event_line(160, 64);
        assert(ui.last_format == 0x46 && ui.last_number == static_cast<long>(end - tick));
        assert(ui.field_left == 416 && ui.field_top == 64);
        assert(loader_pointer(var::event_cursor) == list.address() && static_cast<unsigned>(ST_EVENT_TICK) == end);
        graphic_display_enabled = 1;
        refresh_event_graphic();
        assert(ui.last_format == 0x28 && ui.last_context == static_cast<long>(std::max(24u, end - tick)));
        assert(ui.field_left == 32 && ui.field_top == 64);
        assert(loader_pointer(var::event_cursor) == list.address() && static_cast<unsigned>(ST_EVENT_TICK) == tick);
        assert(!std::memcmp(list.address(), expected.data(), expected.size()));
        graphic_display_enabled = editor_open = 0;
        const auto pitch = static_cast<unsigned char>((head[0] + 7) & 127);
        change_note_and_matching_off(pitch);
        expected.front() = expected.at(song::event_size) = pitch;
        assert(!std::memcmp(list.address(), expected.data(), expected.size()));
        assert(loader_pointer(var::event_cursor) == list.address());
        assert(note_off_cached && st_pointer(cached_note_off_event) == list.next().address());
        note_off_cached = 0;
        mark_list_event_and_note_off_deleted(list.address());
        assert(!list.status() && !list.next().status());
        assert(list.data1() == 127 && list.next().data1() == 127);
        assert(list.next().next().ends_list());
        ++tested;
    }
    return tested;
}

/* Build the expected channel lists from the raw .SON bytes, without
   using the loader's decode, selection or event-group helpers. */
unsigned check_demo_channels(const unsigned char *records, std::size_t bytes)
{
    using List = std::vector<unsigned char>;
    std::array<List, 16> channels;
    List kept;
    for (std::size_t offset = 0; offset < bytes;) {
        const auto *head = records + offset;
        assert(!(head[0] & 0x80));
        do {
            offset += song::event_size;
        } while (offset < bytes && (records[offset] & 0x80));
        const auto type = head[1] & 0xf0;
        if (type == 0 && head[0] == 127)
            continue; // the first compaction also removes existing deletion marks
        auto &list = type >= 0x80 && type < 0xf0 ? channels[head[5] & 15] : kept;
        list.insert(list.end(), head, records + offset);
    }
    auto verify = [](short object, const List &expected) {
        const auto first = song::object(object).events();
        if (!expected.empty())
            assert(!std::memcmp(first.address(), expected.data(), expected.size()));
        assert(song::Event(first.data(expected.size())).ends_list());
    };
    // Test the partition independently of the loop command, which would
    // otherwise insert a new loop marker in each extracted track.
    track_parameter_set(18, source, 0);
    const auto port = song::object(source).port_channel() & 0xe0;
    unsigned split_count = 0;
    for (short channel = 0; channel < 16; ++channel) {
        if (channels[channel].empty())
            continue;
        const short object = static_cast<short>(target + 1 + channel);
        split_channel_to_track(source, object, channel);
        assert(object_has_data(object));
        assert(song::object(object).port_channel() == port + channel + 1);
        verify(object, channels[channel]);
        ++split_count;
    }
    if (split_count)
        verify(source, kept);
    return split_count;
}
/* Start on the terminator of the copy, skip attacks and extensions,
   and independently walk the raw source bytes in the opposite direction. */
// Derive all positions and expected hits from untouched disk records.
// Each forward step starts *after* the cursor. The first record is
// therefore the anchor even if the filter would hide it.
void check_demo_navigation(const unsigned char *records, std::size_t bytes, DemoEdits &stats)
{
    const auto list = song::object(target).events();
    current_object_events = list.address();
    save_restore_filter_flags(1, 0);
    filter_event_extensions = 1;
    filter_note_on = 1;
    edit_interrupt_state = 0;
    set_loader_pointer(var::event_cursor, list.address());
    std::array<std::vector<std::size_t>, 16> channels;
    unsigned previous = 0;
    std::size_t last = 0;
    std::size_t visible = 0;
    for (std::size_t offset = 0; offset < bytes; offset += song::event_size) {
        const auto *event = records + offset;
        if (event[0] & 0x80)
            continue;
        unsigned tick = be_read32(event) & 0xfffff;
        assert(tick >= previous);
        if (!offset || tick != previous) {
            assert(find_event_at_or_after(tick, list.address()) == list.data(offset));
            assert(find_event_at_position(tick, list.address()) == list.data(offset));
            if (offset && previous + 1 < tick)
                assert(find_event_at_or_after(previous + 1, list.address()) == list.data(offset));
            ++stats.ticks;
        }
        previous = tick;
        last = offset;
        if ((event[1] & 0xf0) == 0x90 && (event[4] >> 1)) {
            if (tick < 0xffff0)
                channels.at(event[5] & 15).push_back(offset);
        } else if (offset) {
            assert(!check_panic_key());
            assert(loader_pointer(var::event_cursor) == list.data(offset));
            assert(loader_long(var::event_position) == tick);
            visible = offset;
            ++stats.steps;
        }
    }
    assert(!find_event_at_or_after(0xfffff, list.address()));
    assert(find_event_at_position(0xfffff, list.address()) == list.data(last));
    if (bytes) {
        assert(check_panic_key());
        assert(loader_pointer(var::event_cursor) == list.data(visible));
    }
    save_restore_filter_flags(0, 0);

    // Every note-on row scans the track independently with a zero
    // selector. Releases encoded as zero velocity must stay hidden.
    list_start_position = 0;
    list_header_width = 28;
    event_list_x = 12;
    list_ticks_per_pixel = 4;
    list_quantize_enabled = 0;
    for (unsigned channel = 0; channel < channels.size(); ++channel) {
        std::array<unsigned char, 16> row{};
        row[0] = static_cast<unsigned char>(0x90 | channel);
        auto *cursor = list.address();
        for (auto offset : channels.at(channel)) {
            const auto *record = records + offset;
            assert(next_event_for_list_row(0xfffff, cursor, row.data()) == list.data(offset));
            assert(list_event_value == (record[4] >> 1));
            const auto pixel = static_cast<short>(40 + (be_read32(record) & 0xfffff) / 4);
            assert(list_event_x == pixel);
            cursor = list.data(offset + song::event_size);
            ++stats.attacks;
        }
        assert(!next_event_for_list_row(0xfffff, cursor, row.data()));
    }
    assert(!std::memcmp(list.address(), records, bytes) && song::Event(list.data(bytes)).ends_list());
}

void check_demo_filter(const unsigned char *records, std::size_t bytes, DemoEdits &stats)
{
    const auto list = song::object(target).events();
    current_object_events = list.address();
    set_loader_pointer(var::event_cursor, list.data(bytes));
    save_restore_filter_flags(1, 0);
    filter_event_extensions = 1;
    filter_note_on = 1;
    for (auto offset = bytes; offset != 0;) {
        offset -= song::event_size;
        const auto *event = records + offset;
        if ((event[0] & 0x80) || ((event[1] & 0xf0) == 0x90 && (event[4] >> 1)))
            continue;
        assert(!previous_filtered_event());
        assert(loader_pointer(var::event_cursor) == list.data(offset));
        ++stats.visible;
    }
    assert(previous_filtered_event() && loader_pointer(var::event_cursor) == list.address());
    save_restore_filter_flags(0, 0);

    // Delete the first controller number on its own channel. Compare
    // complete six-byte event groups, including any extension bytes.
    // Sorting the groups tolerates the editor reordering simultaneous notes.
    using Groups = std::vector<std::string>;
    Groups expected;
    short channel = -1;
    short number = -1;
    std::size_t retained = 0;
    for (std::size_t offset = 0; offset < bytes;) {
        const auto *head = records + offset;
        do {
            offset += song::event_size;
        } while (offset < bytes && (records[offset] & 0x80));
        if ((head[1] & 0xf0) == 0xb0) {
            if (channel < 0) {
                channel = head[5] & 15;
                number = head[0];
            }
            if ((head[5] & 15) == channel && head[0] == number) {
                ++stats.removed;
                continue;
            }
        }
        if (head[0] == 127 && head[1] < 16)
            continue;
        expected.emplace_back(head, records + offset);
        retained += expected.back().size();
    }
    if (channel < 0)
        return;
    selected_pattern = 1;
    selected_track = 1;
    transform_events_in_tick_range(0xb0, channel, number, 0, 0);
    selected_track = 0;
    const auto result = song::object(target).events();
    Groups actual;
    unsigned previous = 0;
    for (auto event = result; !event.ends_list(); event = event.next_event()) {
        assert(!event.is_continuation() && event.position() >= previous);
        previous = event.position();
        assert(event.next_event().address() <= result.data(retained));
        actual.emplace_back(event.address(), event.next_event().address());
    }
    assert(song::Event(result.data(retained)).ends_list());
    std::sort(expected.begin(), expected.end());
    std::sort(actual.begin(), actual.end());
    assert(actual == expected);
    assert(!std::memcmp(song::object(source).events().address(), records, bytes));
}
void prepare_editor_session()
{
    prepare_event_line();
    editor_open = editor_key_pending = editor_key_mode = 0;
    editor_exit_pending = step_input_mode = editor_object_state = 0;
    active_main_field = 2;
    graphic_display_enabled = saved_page_state = list_definition_index = 0;
    update_shift_state = main_button_note = midi_import_value = 0;
    global_position_enabled = editor_relative_position = editor_open_mode = 0;
    arrange_view_active = 1;
    work_x = 4;
    work_y = 10;
    work_width = 620;
    work_height = 388;
    previous_slider_position = previous_slider_size = -999;
    be_write16(&visible_rows_by_display_mode, 4);
    be_write16(ldr_solo_slot_ptr.get(), 0);
    be_write16(ldr_svc12.get(), 0);
    be_write16(ldr_run_flags_ptr.get(), 0);
    track_parameter_set(12, source, 3);
    song_header_set(0x324, 0);
    reset_editor_trees();

    auto *editor = static_cast<unsigned char *>(editor_page_tree.get());
    auto *main_tree = reinterpret_cast<unsigned char *>(main_page_tree.get());
    // GEM objects 6 and 84 contain the editor and Arrange list origins.
    be_write16(editor + 6 * 24 + 16, 161);
    be_write16(editor + 6 * 24 + 18, 51);
    be_write16(main_tree + 84 * 24 + 16, 164);
    be_write16(main_tree + 84 * 24 + 18, 30);
    saved_screen_buffer = test_screen();
    page_screen_base = test_screen() + st_page_bytes;
    screen_base = page_screen_base;
    current_object_events = song::object(3).events().address();
    set_loader_pointer(var::event_cursor, current_object_events.get());
    count_events();
}

void check_editor_pages()
{
    prepare_editor_session();
    auto &ui = *editor_fixture_state();
    auto *editor = test_screen();
    auto *main_page = editor + st_page_bytes;
    std::memset(editor, 0x55, st_page_bytes);
    std::memset(main_page, 0x33, st_page_bytes);
    open_event_editor(source);
    assert(editor_open == 1 && working_object == source && !arrange_view_active);
    assert(ui.entries == 1 && !loader_word(var::request_preview));
    assert(ui.page == editor && ui.physical_page == editor && screen_base.get() == editor);
    assert(ui.page_loads == 1 && !ui.driver_reads && ui.signatures == 1);
    assert(saved_page_state && list_definition_index == 3 && arrange_visible_rows == 4);
    assert(edited_event_count == 2 && current_object_events.get() == song::object(source).events().address());
    assert(ui.thumb == 1000 && !ui.slider);
    assert(editor[32395] == 0x33 && editor[32396] == 0x55);
    // The mono header spans (51 + 13 - 30) lines, each 80 bytes.
    // The last longword is excluded by the pre-decrement in the ST loop.
    assert(arrange_list_x == 160 && arrange_list_y == 64 && page_screen_longwords == 680);
    constexpr int copied = 34 * 80 - 4;
    std::memset(editor, 0x66, st_page_bytes);
    editor_key_pending = 1;
    leave_editor();
    assert(editor_open && ui.page == editor && !ui.locator_draws && main_page[0] == 0x33);
    editor_key_pending = 0;
    leave_editor();
    assert(!editor_open && arrange_view_active && !arrange_visible_rows);
    assert(ui.page == main_page && ui.physical_page == main_page && screen_base.get() == main_page);
    assert(ui.locator_draws == 1 && current_object_events.get() == song::object(3).events().address());
    assert(main_page[0] == 0x66 && main_page[copied - 1] == 0x66 && main_page[copied] == 0x33);

    std::memset(main_page, 0x77, st_page_bytes);
    open_event_editor(source);
    assert(editor_open && ui.entries == 2 && ui.page_loads == 1 && ui.driver_reads == 1);
    assert(editor[0] == 0x77 && editor[copied - 1] == 0x77 && editor[copied] == 0x66);
    leave_editor();
    assert(!editor_open && ui.locator_draws == 2);
}

void check_editor_relocation()
{
    prepare_editor_session();
    auto &ui = *editor_fixture_state();
    auto second = allocate(target, 1, "Next    ");
    put(second, start + 96, 68, 87);
    open_event_editor(source);
    auto *first = song::object(source).events().address();
    auto *arrange = song::object(3).events().address();
    const unsigned original = st_address(first);
    auto *rows = reinterpret_cast<unsigned char *>(&arrange_row_entries);
    be_write32(rows, original);
    be_write32(rows + 4, original + 6);
    be_write32(rows + 8, 0);
    be_write32(rows + 12, UINT32_MAX);
    be_write32(rows + 16, original + 12);
    be_write32(rows + 20, original);
    arrange_cursor_row = 1;
    set_loader_pointer(var::event_cursor, first + 6);
    cached_note_off_event = (long)original + 6;
    auto *mode = static_cast<unsigned char *>(ldr_svc2D_70_ptr.get()) + 2;
    be_write16(mode, 0x3513);
    be_write32(ldr_svc2D_44_ptr.get(), 0x201000);
    // External sync blocks the first edit without touching the undo slot.
    be_write16(ldr_svc12.get(), 1);
    assert(!open_object_in_editor(-1) && editor_object_state == 2 && !ui.undo_checks);
    be_write16(ldr_svc12.get(), 0);
    score_task_active = 1;
    auto check_move = [&](unsigned shift) {
        assert(song::object(source).events().address() == first + shift);
        assert(!open_object_in_editor(-2));
        assert(editor_object_state == 1 && ui.operation == 14 && !ui.undo_checks);
        assert(current_object_events.get() == first + shift && edited_event_count == 2);
        assert(loader_pointer(var::event_cursor) == first + shift + 6);
        assert((unsigned)cached_note_off_event == original + shift + 6);
        assert((unsigned)editor_event_total == original + shift + 12);
        assert(be_read32(rows) == original + shift && be_read32(rows + 4) == original + shift + 6);
        assert(!be_read32(rows + 8) && be_read32(rows + 12) == UINT32_MAX);
        assert(be_read32(rows + 16) == original + shift + 12 && be_read32(rows + 20) == original);
        assert(be_read32(ldr_svc2D_44_ptr.get()) == 0x201000 + shift && be_read16(mode) == 0x3513);
    };
    // Grow and shrink the preceding object using the real song allocator.
    assert(!svc_21(arrange, arrange + 12));
    check_move(12);
    assert(!svc_20(arrange, arrange + 12));
    check_move(0);

    be_write16(ldr_solo_slot_ptr.get(), 0x8004);
    song_header_set(0x324, 1);
    active_arrange_column = 2;
    refresh_working_object_in_editor(target, 0);
    assert(working_object == target && loader_word(var::preview_object) == target);
    assert(current_object_events.get() == second.address() && edited_event_count == 1);
    assert(loader_uword(var::solo_slot) == 0x8088); // (column 2 * 16 + track 2) * 4
    assert(!editor_object_state && ui.operation == 19);
    score_task_active = 0;
    leave_editor();
}

void check_editor_data()
{
    auto &ui = *editor_fixture_state();
    for (unsigned extra : {1U, 2U}) {
        prepare_editor_session();
        const auto second = allocate(target, 1, "Next    ");
        put(second, start + 96, 68, 87);
        const auto first = song::object(source).events();
        const auto end = first.next().next();
        // Insert trailing records in the test song and put the terminator
        // back at its original position. The next track must survive repair.
        assert(svc_3A(source) == 62);
        assert(!svc_21(end.address(), end.data(extra * song::event_size)));
        end.set_raw(song::list_end);
        assert(svc_3A(source) == (long)(62 + extra * song::event_size));
        if (extra == 2) {
            ui.choice = 1;
            check_track_data(source, 1);
            assert(ui.alerts == 1 && svc_3A(source) == 74);
            assert(song::object(target).events().address() == second.data(12));
            ui.choice = 2;
        }
        check_track_data(source, 1);
        assert(ui.alerts == (extra == 1 ? 0 : 3));
        assert(svc_3A(source) == 62 && first.data1() == 60 && first.next().data1() == 60);
        assert(end.ends_list() && song::object(target).events() == second && second.data1() == 68);
    }
}

void check_editor_slider()
{
    prepare_editor_session();
    auto &ui = *editor_fixture_state();
    editor_open = 1;
    select_first(source);
    // One visible row in 64 intervals gives 15 thousandths, in 62 it gives 16.
    arrange_visible_rows = 1;
    edited_event_count = 65;
    update_list_slider(0);
    assert(ui.slider_sizes == 1 && ui.thumb == -1 && ui.sliders == 1 && ui.slider == 1);
    edited_event_count = 63;
    update_list_slider(0);
    assert(ui.slider_sizes == 2 && ui.thumb == 16 && ui.sliders == 1);
    update_list_slider(1);
    assert(ui.slider_sizes == 2 && ui.sliders == 2 && ui.slider == 1);
    set_window_slider(777, 1001, 0);
    assert(ui.slider_sizes == 3 && ui.thumb == 1000 && ui.sliders == 3 && ui.slider == 0);
    set_window_slider(234, 1000, 0);
    assert(ui.slider_sizes == 3 && ui.sliders == 3);
    editor_open = 0;
}

} // namespace

void check_track_transfers()
{
    check_copy();
    check_loop();
    check_segments();
    check_merge();
    check_channel_split();
    check_split_commands();
    check_embedded_track();
    check_lines();
    check_transform_dialog();
    check_transform_arithmetic();
    check_transform_cursor();
    check_transform_signature();
    check_track_timing();
    check_cleanup();
    check_slot_commands();
    check_editor_rows();
    check_event_order();
    check_full_editor();
    check_editor_undo();
    check_editor_controls();
    check_step_entry();
    check_hyper_view();
    check_hyper_grid();
    check_hyper_exclusion();
    check_matrix_display();
    check_matrix_controls();
    check_matrix_edits();
    check_event_labels();
    check_event_lines();
    check_horizontal_edits();
    check_editor_data();
    check_editor_slider();
    check_editor_relocation();
    check_editor_pages();
}

/* Replay each track in a fresh directory. This exercises the recorder's
   empty-track path as well as copying extensions and linked headers. */
void check_demo_transfers(std::size_t size, DemoEdits &stats)
{
    const std::vector<unsigned char> original(song::base(), song::base() + size);
    const auto *directory = original.data() + song::object_table_offset;
    const auto empty = be_read32(directory);
    const auto count = be_read16(original.data() + 4);
    assert(count <= 0x650 && song::object_table_offset + count * 4U <= size);
    for (unsigned index = 32; index < count; ++index) {
        const auto offset = be_read32(directory + 4 * index);
        if (offset == empty)
            continue;
        assert(offset <= size - song::object_header_size);
        const auto *header = original.data() + offset;
        const auto *records = header + song::object_header_size;
        std::size_t bytes = 0;
        for (;;) {
            assert(offset + song::object_header_size + bytes + song::event_size <= size);
            auto head = be_read32(records + bytes);
            if (!(head & 0x80000000U) && (head & song::position_mask) == song::list_end)
                break;
            bytes += song::event_size;
        }
        assert(std::memchr(header + 22, 0, 9));
        assert(svc_0D() == 0 && svc_17(source) == 0);
        const auto list = song::object(source).events();
        if (bytes)
            assert(svc_21(list.address(), list.data(bytes)) == 0);
        std::memcpy(song::object(source).data(0), header, song::object_header_size + bytes);
        assert(copy_track_command(source, target) == 1);
        const auto copied = song::object(target);
        assert(!std::memcmp(copied.data(0), header, 22));
        assert(!std::strcmp(reinterpret_cast<const char *>(copied.data(22)),
                            reinterpret_cast<const char *>(header + 22)));
        assert(!std::memcmp(copied.data(31), header + 31, song::object_header_size - 31 + bytes));
        assert(song::Event(copied.events().data(bytes)).ends_list());
        assert(!std::memcmp(song::object(source).data(0), header, song::object_header_size + bytes));
        check_demo_navigation(records, bytes, stats);
        check_demo_filter(records, bytes, stats);
        stats.splits += check_demo_channels(records, bytes);
        stats.pairs += check_demo_timing(records, bytes);
        stats.records += static_cast<unsigned>(bytes / song::event_size);
    }
}
