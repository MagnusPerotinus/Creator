/* Exercise the Windows loader's song and event services with the C17
   arrangement and track code, without starting the Windows host. */
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include "creator.h"
#include "editor_fixture.h"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"

#include "x64_loader.hpp"

namespace var = loader_var;
constexpr std::size_t entry_size = 4 * song::event_size;

static void start_loader()
{
    auto *buffer = setup_test_loader();
    auto &vars = *loader_variables();
    long song_start = static_cast<long>(st_address(buffer));
    assert(svc_0D() == 0 && svc_14(0) == song_start && svc_05(song_start, 0) == 0x103);
    assert(be_read32(song::at(0x3d8)) == var::default_header_ptr);
    auto *end = loader_pointer(var::write_pointer);
    auto *position = st_pointer(svc_15(song::object_header_size, 0));
    assert(position < end && (be_read32(position) & song::position_mask) == song::list_end);
    assert(svc_21(position, position + song::event_size) == 0);
    assert(loader_pointer(var::write_pointer) == end + song::event_size);
    be_write32(vars.mem_end.bytes, 0x7ffff);
    assert(svc_20(position, position + song::event_size) == 0);
    assert(loader_pointer(var::write_pointer) == end);
    vars.mem_end = position - 2;
    assert(svc_21(position, position + song::event_size) == 1);
    assert(loader_pointer(var::write_pointer) == end);
    be_write32(vars.mem_end.bytes, UINT32_MAX);

    set_loader_pointer(var::event_cursor, position);
    unsigned char name[10] = {0x81, 0x84, 0x8e, 0x94, 0x99, 0x9a, 0x9e, 0x8f, 0xb2, 0};
    unsigned char decoded[12]{};
    write_arrange_entry_text(name);
    read_arrange_entry_name(decoded);
    assert(!std::memcmp(name, decoded, sizeof name));
}

static void round_trip(unsigned char *record)
{
    unsigned char before[entry_size];
    std::memcpy(before, record, entry_size);
    set_loader_pointer(var::event_cursor, record);
    read_arrange_entry();
    const auto time = arrange_entry_time.get();
    const auto offset = arrange_entry_offset.get();
    const auto first = channel_mask_first.get();
    const auto second = channel_mask_second.get();
    assert(offset == static_cast<int>(be_read32(record + 6) & song::position_mask) - static_cast<int>(song::first_bar));
    assert(time == static_cast<int>(be_read32(record) & song::position_mask) - static_cast<int>(song::first_bar) - offset);
    unsigned char text[12]{}, decoded[12]{};
    read_arrange_entry_name(text);
    assert(loader_pointer(var::event_cursor) == record && text[9] == 0);
    // Name reads leave a continuation in the loader. Decode the main
    // event again before asking the loader to write its status and tick.
    read_arrange_entry();
    write_arrange_entry();
    write_arrange_entry_text(text);
    read_arrange_entry();
    read_arrange_entry_name(decoded);
    assert(loader_pointer(var::event_cursor) == record);
    assert(arrange_entry_time == time && arrange_entry_offset == offset);
    assert(channel_mask_first == first && channel_mask_second == second);
    assert(!std::memcmp(text, decoded, 10));
    // The ST writer builds a fresh position header, restores channels
    // 8 and 16 from that header and marks the second text extension.
    before[7] &= 0x7f;
    before[10] = (before[10] & 0x7f) | ((before[6] & 2) << 6);
    before[11] = (before[11] & 0x7f) | ((before[6] & 1) << 7);
    before[19] |= 0x80;
    assert(!std::memcmp(before, record, entry_size));
}

static void check_pattern_copy()
{
    auto &ui = *editor_fixture_state();
    ui = {};
    assert(svc_0D() == 0);
    // Reserve room in the settings object for the pattern names.
    assert(svc_17(7) == 0);
    const auto settings = song::object(7).events();
    assert(svc_21(settings.address(), settings.data(80 * song::event_size)) == 0);
    assert(new_track(32) && !new_track(32));
    assert(!new_ghost_track(33, 0) && !object_has_data(33));
    assert(new_ghost_track(33, 1) && new_ghost_track(34, 1));
    assert(!std::memcmp(song::object(33).data(22), "*GHOST* ", 9));
    assert(!new_ghost_track(33, 1) && ui.redraws == 3);
    track_parameter_set(20, 33, 32);
    track_parameter_set(20, 34, 48); // immediately outside the source pattern
    auto *names = settings.data(0x100);
    std::memcpy(names + 8, "Verse 1 ", 8);
    selected_pattern = 1;
    last_track_row = 15;
    ui.from = 1;
    ui.to = 3;
    ui.result = 10;
    copy_track_to_command(0, 0);
    assert(ui.rows == 16 && ui.busy == 3 && !ui.alerts);
    assert(!std::memcmp(names + 24, "Verse 1 ", 8));
    assert(song::object(65).ghost_of() == 64 && song::object(66).ghost_of() == 48);
    assert(song::object(33).ghost_of() == 32 && song::object(34).ghost_of() == 48);

    // Cancel at the first occupied destination. Never overwrite that row.
    track_parameter_set(3, 64, 13);
    ui.rows = ui.busy = 0;
    ui.choice = 2;
    copy_track_to_command(0, 0);
    assert(ui.rows == 1 && ui.alerts == 1 && !ui.busy);
    assert(track_parameter_get(3, 64) == 13 && song::object(65).ghost_of() == 64);
}

static void check_groove_strength()
{
    assert(svc_0D() == 0 && svc_17(32) == 0 && svc_17(33) == 0);
    const auto target = song::object(32).events();
    assert(svc_21(target.address(), target.data(2 * song::event_size)) == 0);
    const auto source = song::object(33).events();
    assert(svc_21(source.address(), source.data(song::event_size)) == 0);
    source.set_raw(0x40901e00); // velocity 100 at tick 7680
    source.set_tail((100 << 9) | 0x102);
    song_header_set(0x330, 0xf1);
    song_header_set(0x340, 1);
    song_header_set(0x350, 16);
    song_header_set(0x360, 50);
    preview_event_value = 0x300;
    loader_word(var::clock_ticks) = 8;
    auto reset = [&] {
        target.set_raw(0x3c901e10); // 7696, 16 ticks after the source
        target.set_tail((70 << 9) | 0x102);
        target.next().set_raw(0x3c901e40);
        target.next().set_tail(0x102);
        groove_step_index = 0;
    };
    reset();
    apply_track_quantize(32, 1, 0, 0);
    assert(target.position() == 7696 && target.next().position() == 7744);
    song_header_set(0x350, 17);
    apply_track_quantize(32, 1, 0, 0);
    assert(target.position() == 7688 && target.next().position() == 7736);
    assert(target.data2() == 70 && track_parameter_get(4, 32) == 10);
    unquantize_note(target.address());
    assert(target.position() == 7696 && target.next().position() == 7744);
    reset();
    groove_step_index = 1;
    apply_track_quantize(32, 1, 0, 0);
    assert(target.data2() == 100 && target.position() == 7696 && target.next().position() == 7744);
    assert(groove_step_index == 0 && source.data2() == 100 && source.position() == 7680);
    reset();
    groove_step_index = 1;
    apply_groove_to_track(32, 1, 17, 100, 0, 0, 0, 5);
    assert(target.data2() == 80 && target.position() == 7696 && target.next().position() == 7744);
    reset();
    apply_track_quantize(0x1020, 1, 7700, 7800);
    assert(target.position() == 7696 && target.next().position() == 7744);
}

static void check_saved_pages(std::size_t size)
{
    const auto settings = be_read32(song::at(song::object_table_offset + 7 * 4));
    constexpr std::size_t offset = song::object_header_size + 0x283c;
    constexpr std::size_t page_size = 60;
    unsigned char before[8 * page_size];
    assert(settings <= size && size - settings >= offset + sizeof before);
    auto *pages = song::at(settings + offset);
    for (short slot = 0; slot < 8; ++slot)
        assert(groove_table_address(slot) == pages + page_size * slot);
    assert(pages[page_size - 1]);
    std::memcpy(before, pages, sizeof before);
    init_quantize_tables();
    assert(!std::memcmp(before, pages, sizeof before));
}

static unsigned check_saved_hyper_maps(std::size_t size)
{
    // Use the on-disk object directory independently of the loader's
    // current map and row pointers. Some demos start partway down a map.
    constexpr std::size_t offset = song::object_header_size + 0x1e10;
    constexpr int maps = 8, rows = 16, map_bytes = 8, row_bytes = 16;
    const auto settings = be_read32(song::at(song::object_table_offset + 7 * 4));
    unsigned char before[maps * (map_bytes + rows * row_bytes)];
    assert(settings <= size && size - settings >= offset + sizeof before);
    auto *definitions = song::at(settings + offset);
    auto *tables = definitions + maps * map_bytes;
    std::memcpy(before, definitions, sizeof before);
    init_list_definitions();
    unsigned checked = 0;
    for (short map = 0; map < maps; ++map) {
        list_definition_index = map;
        locate_list_definition_and_rows();
        const auto *header = definitions + map * map_bytes;
        const auto *table = tables + map * rows * row_bytes;
        assert(list_definition.get() == header && st_pointer(list_row_table) == table);
        const int first = header[0];
        assert(first < rows);
        for (int index = first; index < rows; ++index) {
            assert(list_row_definition(static_cast<short>(index - first)) == table + index * row_bytes);
            ++checked;
        }
    }
    assert(!std::memcmp(before, definitions, sizeof before));
    return checked;
}

static unsigned check_tracks(std::size_t size, unsigned &ghosts)
{
    // Objects 0..31 are reserved. Each pattern then occupies 16 entries.
    constexpr short first_track = 32;
    const auto objects = be_read16(song::at(4));
    assert(objects >= first_track && objects <= 0x650);
    const auto directory_end = song::object_table_offset + 4U * objects;
    assert(directory_end <= size);
    const auto empty = be_read32(song::at(song::object_table_offset));
    unsigned allocated = 0;
    for (short index = first_track; index < objects; ++index) {
        const auto offset = be_read32(song::at(song::object_table_offset + 4U * index));
        assert(offset >= directory_end && offset <= size - song::object_header_size - song::event_size);
        assert(object_has_data(index) == (offset != empty));
        if (offset == empty)
            continue;
        ++allocated;
        const short pattern = index / 16 - 1;
        const short track = index % 16;
        const auto *header = song::at(offset);
        const auto link = be_read16(header + 20);
        assert(track_parameter_get(20, index) == link);
        if (link) {
            assert(link < objects);
            ++ghosts;
            const auto source = be_read32(song::at(song::object_table_offset + 4U * link));
            assert(source >= directory_end && source <= size - song::object_header_size - song::event_size);
            assert(st_pointer(object_field_address(0, link % 16, link / 16 - 1)) == song::at(source));
        }
        assert(st_pointer(object_field_address(3, track, pattern)) == header + 3);
        assert(object_header_get(3, track, pattern) == header[3]);
        assert(track_parameter_get(5, index) == static_cast<std::int8_t>(header[5]));
        const auto delay = static_cast<std::int16_t>(be_read16(header + 16));
        assert(track_parameter_get(16, index) == delay);
        const auto first = be_read32(header + song::object_header_size) & song::position_mask;
        assert(object_first_position(index) == static_cast<long>(first == song::list_end ? 0 : first));

        // Change just the delay in the in-memory copy, then restore it
        // through the other addressing mode and check the whole header.
        unsigned char before[song::object_header_size];
        std::memcpy(before, header, sizeof before);
        const short changed = delay == -193 ? 193 : -193;
        object_header_set(16, track, pattern, changed);
        assert(be_read16(header + 16) == static_cast<std::uint16_t>(changed));
        track_parameter_set(16, index, delay);
        assert(!std::memcmp(before, header, sizeof before));
    }
    return allocated;
}

static unsigned check_demo(const char *path, unsigned &tracks, unsigned &ghosts, DemoEdits &stats)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    assert(input && input.tellg() >= 0x410 && input.tellg() <= static_cast<std::streamoff>(test_song_capacity));
    const auto size = static_cast<std::size_t>(input.tellg());
    input.seekg(0);
    input.read(reinterpret_cast<char *>(song::base()), size);
    assert(input);
    const auto checked_entries = check_demo_arrange(size);
    check_saved_pages(size);
    stats.hyper_rows += check_saved_hyper_maps(size);
    tracks += check_tracks(size, ghosts);
    const auto header = be_read32(song::at(song::object_table_offset + 3 * 4));
    assert(header <= size - song::object_header_size);
    unsigned count = 0;
    for (std::size_t at = header + song::object_header_size; at + song::event_size <= size; at += song::event_size) {
        const song::Event event(song::at(at));
        if (event.is_continuation())
            continue;
        if (event.ends_list()) {
            assert(count && count == checked_entries);
            // Reload the unedited demo before the per-track copies.
            input.seekg(0);
            input.read(reinterpret_cast<char *>(song::base()), size);
            assert(input);
            check_demo_transfers(size, stats);
            return count;
        }
        if (event.status() == song::status_arrange) {
            assert(at + entry_size <= size);
            round_trip(song::at(at));
            ++count;
        }
    }
    std::abort();
}

int main(int argc, char **argv)
{
    start_loader();
    check_pattern_copy();
    check_groove_strength();
    check_track_transfers();
    check_arrange_commands();
    unsigned entries = 0, tracks = 0, ghosts = 0;
    DemoEdits stats;
    for (int index = 1; index < argc; ++index)
        entries += check_demo(argv[index], tracks, ghosts, stats);
    std::printf("x64 song and cursor services passed, %u arrangement entries and %u tracks (%u ghosts),"
                " %u records copied and %u channels split in %d demos\n",
                entries, tracks, ghosts, stats.records, stats.splits, argc - 1);
    if (argc > 1) {
        std::printf("%u saved Hyper Edit maps preserved, %u row addresses checked\n",
                    8u * (argc - 1), stats.hyper_rows);
        std::printf("%u distinct track ticks, %u filtered forward steps and %u note-row hits checked\n",
                    stats.ticks, stats.steps, stats.attacks);
        std::printf("%u visible events checked in reverse and %u matching controllers deleted from copies\n",
                    stats.visible, stats.removed);
        std::printf("%u demo pairs checked in the event list and matrix, quantized, repitched and marked for deletion\n", stats.pairs);
    }
}
