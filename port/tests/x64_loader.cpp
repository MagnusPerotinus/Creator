/* Memory for the real loader and cursor services, shared by the x64
   demo probe and the archived implementation comparison. */
#include <array>
#include <cassert>
#include <cstdlib>
#include <string_view>
#include "creator.h"
#include "x64_loader.hpp"
#include "loader_addresses.hpp"
#include "loader_entries.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"
#include "stubs.h"

long loader_decode_cursor();
long loader_encode_cursor();

namespace {
namespace var = loader_var;
std::array<unsigned char, 0x4000> trees{}; // fake GEM trees, mapped at ST 0x410000
constexpr std::uint32_t variables = 0x4a154;   // LOADER_VARS (what svc_0E returns)
constexpr std::uint32_t loader_data = 0x49000; // start of the loader range mapped for the tests
constexpr std::uint32_t song_start = 0x200000; // ST address of the song buffer
// ST addresses of the loader's decode and encode cursor entries (ldr_direct_0 and _2).
constexpr std::uint32_t decode_address = 0x48e9a;
constexpr std::uint32_t encode_address = 0x48df2;
}

// Supply storage and a log sink. Fail if a test enters real-time playback.
long transport_key(unsigned char) { std::abort(); }
void log_line(std::string_view) {}

std::array<unsigned char, loader_size> &loader_memory()
{
    static std::array<unsigned char, loader_size> memory{};
    return memory;
}

LOADER_VARS *loader_variables()
{
    return reinterpret_cast<LOADER_VARS *>(loader_address(variables));
}

// Reserve two ST screens outside the archived image. Its code area also
// holds the key, controller and event dispatch tables used by the reference.
unsigned char *test_screen()
{
    static unsigned char pages[2 * st_page_bytes]{};
    return pages;
}

// The tests use the in-memory column words without starting a playback thread.
long svc_29(short column, short first, short second)
{
    const unsigned index = column & 3;
    loader_word(var::column_mutes + 4 * index) = first;
    loader_word(var::column_mutes + 4 * (index + 1)) = second;
    loader_word(var::pattern_mutes) = first;
    if (static_cast<unsigned short>(column) <= 8)
        loader_word(var::pattern_mutes_high) = second;
    return 0;
}

long svc_2F(short column)
{
    return loader_uword(var::column_mutes + 4 * (column & 3));
}

// Only the call with count 20 and challenge 30 is expected; answer 4.
short dongle_low_byte(short count, short challenge, short)
{
    assert(count == 20 && challenge == 30);
    return 4;
}

void reset_editor_trees()
{
    trees.fill(0);
    editor_page_tree = trees.data();
    main_page_tree = reinterpret_cast<OBJECT *>(trees.data() + 0x1000);
    menu_bar_tree = trees.data() + 0x2000;
    // The Transform page draws its progress in item 73 of a separate tree.
    field_page_tree = reinterpret_cast<OBJECT *>(trees.data() + 0x3800);
    // The editor signature and the parameter labels each use a TEDINFO. Objects are
    // 24 bytes with ob_spec at +12; each TEDINFO points at text 28 bytes further on.
    // Main tree item 0x1e is the meter, items 0x6b..0x85 the parameter labels.
    auto *signature = trees.data() + 0x3000;
    be_write32(trees.data() + 4 * 24 + 12, st_address(signature));
    be_write32(signature, st_address(signature + 28));
    auto *main = trees.data() + 0x1000;
    auto *meter = signature + 0x600;
    be_write32(main + 0x1e * 24 + 12, st_address(meter));
    be_write32(meter, st_address(meter + 28));
    for (int item = 0x6b; item <= 0x85; ++item) {
        auto *descriptor = signature + 64 + (item - 0x6b) * 40;
        be_write32(main + item * 24 + 12, st_address(descriptor));
        be_write32(descriptor, st_address(descriptor + 28));
    }
}

unsigned char *setup_test_loader()
{
    // One extra byte represents the exclusive limit without admitting an
    // out-of-range address to the map.
    static std::array<unsigned char, test_song_capacity + 1> buffer{};
    assert(reinterpret_cast<uintptr_t>(buffer.data()) > UINT32_MAX);
    assert(st_map_data(ATARI_BASE, atari_mem, ATARI_MEM_SIZE));
    assert(st_map_data(loader_data, loader_address(loader_data), loader_base + loader_size - loader_data));
    assert(st_map_data(song_start, buffer.data(), buffer.size()));
    assert(st_map_cursor(decode_address, loader_decode_cursor));
    assert(st_map_cursor(encode_address, loader_encode_cursor));

    auto &vars = *loader_variables();
    vars.song_base = buffer.data();
    vars.mem_limit = buffer.data() + test_song_capacity;
    be_write32(vars.mem_end.bytes, UINT32_MAX);
    LoaderEntries entries{};
    entries.decode = loader_decode_cursor;
    entries.encode = loader_encode_cursor;
    ldr_svc0E = &vars;
    ldr_mem_limit_ptr = &vars.mem_limit;
    ldr_mem_end_ptr = &vars.mem_end;
    ldr_song_position_ptr = &vars.song_position;
    ldr_events_end_ptr = &vars.events_end;
    ldr_current_track_ptr = loader_address(var::current_track);
    ldr_current_pattern_ptr = loader_address(var::current_pattern);
    ldr_move_depth_ptr = loader_address(var::not_recording);
    ldr_request_flags_ptr = loader_address(var::request_flags);
    ldr_svc12_54_ptr = loader_address(var::buffer_request);
    ldr_svc11 = loader_address(var::status_word);
    ldr_svc11_0A_ptr = loader_address(var::status_word + 10);
    ldr_svc12_62_ptr = loader_address(var::external_sync + 0x62);
    ldr_preview_object_ptr = loader_address(var::status_word + 0x20);
    ldr_preview_length_ptr = loader_address(var::status_word + 0x22);
    ldr_svc12 = loader_address(var::external_sync);
    ldr_recording_ptr = loader_address(var::external_sync + 14);
    ldr_punched_in_ptr = loader_address(var::punched_in);
    ldr_svc12_30_ptr = loader_address(var::external_sync + 0x30);
    ldr_run_flags_ptr = loader_address(var::external_sync + 4);
    ldr_preview_request_ptr = loader_address(var::external_sync + 0x16);
    ldr_svc12_20_ptr = loader_address(var::external_sync + 0x20);
    ldr_svc12_24_ptr = loader_address(var::external_sync + 0x24);
    ldr_svc12_2E_ptr = loader_address(var::external_sync + 0x2e);
    ldr_thirty_two_tracks_ptr = loader_address(var::external_sync + 0x44);
    ldr_svc12_6C_ptr = loader_address(var::external_sync + 0x6c);
    ldr_svc12_70_ptr = loader_address(var::external_sync + 0x70);
    ldr_svc12_72_ptr = loader_address(var::external_sync + 0x72);
    ldr_svc12_B4_ptr = loader_address(var::external_sync + 0xb4);
    ldr_sync_position_ptr = &vars.fld_54;
    ldr_svc12_26_ptr = loader_address(var::external_sync + 0x26);
    static_assert(var::status_word + 0x34 == var::clock_ticks);
    static_assert(var::external_sync + 10 == var::relocate_flags);
    static_assert(var::external_sync + 12 == var::preview_track);
    ldr_svc11_30_ptr = loader_address(var::status_word + 0x30);
    ldr_svc11_32_ptr = loader_address(var::status_word + 0x32);
    ldr_svc12_28_ptr = loader_address(var::external_sync + 0x28);
    ldr_svc12_38_ptr = loader_address(var::external_sync + 0x38);
    ldr_svc11_34_ptr = loader_address(var::clock_ticks);
    ldr_svc12_0A_ptr = loader_address(var::relocate_flags);
    ldr_end_notes_request_ptr = loader_address(var::preview_track);
    ldr_direct_0 = entries.decode;
    ldr_direct_2 = entries.encode;
    ldr_direct_7 = loader_transform_matches;
    // The standalone loader skips GEM startup and its language lookup.
    assert(std::string_view(reinterpret_cast<char *>(atari_mem + 0x3737f), 3) == "~US");
    language_us_text = atari_mem + 0x37382;
    assert(st_map_data(0x400000, test_screen(), 2 * st_page_bytes));
    screen_base = test_screen();
    // Song operations can refresh the ruler before the first window layout.
    arrange_list_x = 160;
    arrange_list_y = 32;
    scr_font_height = 16;
    text_baseline = 13;
    ldr_tempo_ptr = loader_address(var::status_word + 2);
    ldr_vars_fld_24_ptr = &vars.fld_24;
    ldr_vars_fld_28_ptr = &vars.fld_28;
    ldr_cycle_flags_ptr = loader_address(var::external_sync + 0x1c);
    ldr_svc11_38_ptr = loader_address(var::status_word + 0x38);
    ldr_svc12_32_ptr = loader_address(var::external_sync + 0x32);
    ldr_svc12_9C_ptr = loader_address(var::external_sync + 0x9c);
    ldr_svc12_9E_ptr = loader_address(var::external_sync + 0x9e);
    ldr_tempo_override_ptr = loader_address(var::external_sync + 0x18);
    ldr_svc11_58_ptr = loader_address(var::status_word + 0x58);
    ldr_svc12_36_ptr = loader_address(var::external_sync + 0x36);
    ldr_click_on_ptr = loader_address(var::external_sync + 0x46);
    ldr_sync_mode_ptr = loader_address(var::status_word + 0xc);
    ldr_vars_fld_DC_ptr = &vars.fld_DC;
    ldr_svc12_D2_ptr = loader_address(var::external_sync + 0xd2);
    ldr_svc12_D4_ptr = loader_address(var::external_sync + 0xd4);
    ldr_svc11_3C_ptr = loader_address(var::status_word + 0x3c);
    ldr_svc12_82_ptr = loader_address(var::external_sync + 0x82);
    ldr_vars_fld_44_ptr = &vars.fld_44;
    ldr_vars_fld_90_ptr = &vars.fld_90;
    ldr_vars_fld_E8_ptr = &vars.fld_E8;
    ldr_vars_fld_100_ptr = &vars.fld_100;
    ldr_column_off_ptr = loader_address(var::column_off);
    ldr_pre_roll_ptr = loader_address(var::pre_roll);
    static_assert(var::slot_object == 0x4a47e + 0x110);
    ldr_svc25_110_ptr = loader_address(var::slot_object);
    ldr_solo_slot_ptr = loader_address(var::solo_slot);
    // The editor publishes its relocation delta in the Softlink context.
    constexpr unsigned link = 0x4aafa;
    ldr_svc2D_44_ptr = loader_address(link + 0x44);
    ldr_svc2D_70_ptr = loader_address(link + 0x70);
    saved_screen_buffer = test_screen();
    page_screen_base = test_screen() + st_page_bytes;
    assert(st_map_data(0x410000, trees.data(), trees.size()));
    reset_editor_trees();
    ldr_click_ticks_ptr = loader_address(var::click_ticks);
    ldr_event_cursor_ptr = loader_address(var::event_cursor);
    ldr_event_position_ptr = loader_address(var::event_position);
    ldr_decoded_flags_ptr = loader_address(var::decoded_flags);
    ldr_decoded_status_ptr = loader_address(var::decoded);
    ldr_decoded_note_ptr = loader_address(var::decoded_note - 1);
    ldr_decoded_velocity_ptr = loader_address(var::decoded_velocity);
    ldr_decoded_port_ptr = loader_address(var::decoded_port);
    // svc_12 returns the second variable block, starting at external_sync.
    // svc_0E returns LOADER_VARS at a different address.
    static_assert(var::external_sync + 0x74 == var::double_rate);
    ldr_svc12_74_ptr = loader_address(var::double_rate);
    static_assert(var::external_sync + 0xaa == var::sort_descending);
    ldr_svc12_AA_ptr = loader_address(var::sort_descending);
    ldr_svc12_C8_ptr = loader_address(var::external_sync + 0xc8);
    assert(be_read32(ldr_direct_0.bytes) == decode_address && be_read32(ldr_direct_2.bytes) == encode_address);
    return buffer.data();
}
