/* The C-Lab loader's start-up and data services: the trap #8 services that hand out addresses of
   loader data, the direct-call table, and the loader detection. Data lives in the loader's memory at its own
   addresses (loader_memory.hpp), so offsets the main program uses stay valid. Song memory, events, MIDI and
   clock services are in the other files of src/win/loader and src/win/sequencer. */
#include <algorithm>
#include <array>
#include <cstdarg>

#include "creator.h"
#include "stubs.h"
#include "loader_addresses.hpp"
#include "loader_entries.hpp"
#include "song_format.hpp"

#include "../gem/resources.hpp"

std::array<unsigned char, loader_size> &loader_memory()
{
    static std::array<unsigned char, loader_size> memory{};
    return memory;
}

namespace {

constexpr std::uint32_t song_memory_size = 0x100000U;     /* 1 MB song memory until the program sets its own */

std::array<unsigned char, song_memory_size> &song_memory()
{
    static std::array<unsigned char, song_memory_size> memory{};
    return memory;
}

/* Loader addresses from the service table. */
constexpr std::uint32_t loader_vars_address = 0x4A154U;     /* svc 0x0E: variable block (LOADER_VARS) */
constexpr std::uint32_t status_word_address = 0x49F86U;     /* svc 0x11: status/error word */
constexpr std::uint32_t variables_2_address = 0x4A02EU;     /* svc 0x12: second variable block */
constexpr std::uint32_t table_1f_address = 0x4A824U;        /* svc 0x1F */
constexpr std::uint32_t table_25_address = 0x4A47EU;        /* svc 0x25 */
constexpr std::uint32_t table_31_address = 0x49382U;        /* svc 0x31 */
constexpr std::uint32_t table_32_address = 0x493E2U;        /* svc 0x32 */
constexpr std::uint32_t softlink_block_address = 0x4AAFAU;  /* svc 0x2D: Softlink context block */
constexpr std::uint32_t resource_tree_3_address = 0x4A198U; /* LOADER_VARS 0x44: CREAT_02.RSC tree 3 */
constexpr std::uint32_t resource_tree_1_address = 0x4A19CU; /* LOADER_VARS 0x48: CREAT_02.RSC tree 1 */

/* an address as the program receives it from a service (a 32-bit value) */
long address_value(const void *pointer)
{
    return st_number<long>(pointer);
}

/* The loader is implemented by the Windows sequencer. Only its shared
   data has an ST layout. Never install a pointer to a 68000 instruction
   as a callback: unsupported hardware hooks stay null. */
void initialize_loader()
{
    namespace var = loader_var;
    // The port table holds identities for running status, never code.
    // Codes 6 and 7 select A. All 72 track slots start on A.
    constexpr unsigned ports[] = {1, 2, 3, 4, 5, 6, 1, 1};
    for (unsigned i = 0; i < std::size(ports); ++i)
        loader_long(var::port_table + 4 * i) = ports[i];
    for (unsigned i = 0; i < 72; ++i)
        loader_long(var::track_ports + 4 * i) = ports[0];

    // MIDI lists terminate at FF. Notes Off shares the tail of Reset.
    constexpr unsigned char reset[] = {0xD0, 0, 0xE0, 0, 64, 0xB0, 1, 0, 0xB0, 64, 0, 0xB0, 123, 0, 0xFF};
    constexpr unsigned char omni_off[] = {0xB0, 124, 0, 0xB0, 127, 0, 0xFF};
    constexpr unsigned char omni_on[] = {0xB0, 125, 0, 0xFF};
    constexpr unsigned char full_volume[] = {0xB0, 7, 127, 0xFF};
    static_assert(var::notes_off_table == var::reset_table + 11);
    std::ranges::copy(reset, loader_address(var::reset_table));
    std::ranges::copy(omni_off, loader_address(var::omni_off_list));
    std::ranges::copy(omni_on, loader_address(var::omni_on_list));
    std::ranges::copy(full_volume, loader_address(var::full_volume_list));
    // Unsent program, volume and eight P_USER values, six ports by 16 channels.
    std::fill_n(loader_address(var::program_table), 10 * 6 * 16, 0xFF);

    // Transform slots in song object 7. The two banks share their boundary.
    for (unsigned i = 0; i < 12; ++i)
        loader_long(var::transform_offsets + 4 * i) = 0x614 + 80 * i;
    for (unsigned i = 0; i < 6; ++i)
        loader_long(var::transform_offsets + 4 * (12 + i)) = 0x984 + 128 * i;

    // Status block and song header defaults (services 11 and 12).
    loader_uword(var::tempo) = 12000;
    loader_uword(var::decoded) = 144;
    loader_uword(0x49F96) = 60;
    loader_uword(var::click_ticks) = 192;
    loader_uword(var::preview_length) = 192;
    loader_uword(var::record_base) = 1;
    loader_uword(var::clock_ticks) = 8;
    loader_uword(var::clock_byte) = 248;
    loader_uword(0x49FBE) = 1;
    loader_uword(var::found_word) = 12000;
    loader_uword(var::control_mode) = 1;
    loader_uword(0x49FE4) = 159;
    loader_uword(var::follow_negative) = 18;
    loader_uword(var::follow_steps) = 192;
    loader_uword(var::follow_shift) = 2;
    loader_uword(var::follow_limit) = 200;
    loader_uword(var::note_click) = 1;
    loader_uword(0x49FF0) = 1;
    loader_uword(var::note_taps) = 4;
    loader_uword(0x49FF6) = 12;
    loader_uword(0x49FF8) = 1;
    loader_uword(0x49FFC) = 0x903c;
    loader_uword(0x49FFE) = 16384;
    loader_uword(var::preview_marker) = 0xfffe;
    loader_uword(var::port_a_byte_count) = 1;
    loader_uword(0x4A012) = 2;                    // port A bytes_needed (recorder.c input_ports)
    loader_uword(0x4A016) = 1;                    // port B byte_count, bytes_needed
    loader_uword(0x4A018) = 2;
    loader_uword(0x4A01E) = 1;                    // port C byte_count, bytes_needed
    loader_uword(0x4A020) = 2;
    loader_uword(var::selected_object) = 16;

    loader_uword(var::play_algorithm) = 1;
    loader_uword(var::not_recording) = 1;
    loader_uword(0x4A04E) = 1;
    loader_uword(var::object_restart) = 1;
    loader_uword(0x4A058) = 1;
    loader_uword(var::external_merge) = 1;
    loader_uword(var::control_port_on) = 1;
    loader_uword(var::follow_spp) = 1;
    loader_uword(var::click_on) = 1;
    loader_uword(var::midi_click_on) = 1;
    loader_uword(var::click_note) = 84;
    loader_uword(var::click_velocity) = 64;
    loader_uword(0x4A086) = 36;
    loader_uword(0x4A088) = 44;
    loader_uword(var::double_rate) = 1;
    loader_uword(var::clock_reload) = 16;
    loader_uword(0x4A0A8) = 1;
    loader_uword(var::timer_table) = 1;
    loader_uword(0x4A0B2) = 1024;
    loader_uword(0x4A0B4) = 1;
    loader_uword(var::phase_step) = 15000;
    loader_uword(0x4A0C0) = 15000;
    loader_uword(var::phase_step_copy) = 15000;
    loader_uword(0x4A0C8) = 15000;
    loader_uword(0x4A0D2) = 150;
    loader_uword(var::tempo_scale) = 15018;
    loader_uword(0x4A0D6) = 1;
    loader_uword(var::send_pointer) = 1;
    loader_uword(var::timer_constant) = 27;
    loader_uword(0x4A0E0) = 30;
    loader_uword(var::cycle_no_chase) = 256;
    loader_uword(0x4A0F2) = 251;
    loader_uword(0x4A0F4) = 234;
    loader_uword(0x4A0F8) = 1;
    loader_uword(0x4A0FA) = 2;
    loader_uword(0x4A0FE) = 12;
    loader_uword(0x4A108) = 16250;                // correction_divisor (tempo_list.c)
    loader_uword(var::port_speed) = 42;
    loader_uword(var::table_base) = 128;
    loader_uword(var::table_offset) = 123;
    loader_uword(0x4A148) = 1;
    loader_uword(0x4A14A) = 10;

    // Positions, locators, tempo and task state (service 0E).
    loader_long(var::song_position) = 0xbb800U;
    loader_long(0x4A168) = 0xffffffffU;
    loader_long(var::play_position) = 0xbb800U;
    loader_long(var::event_position) = 0xbb800U;
    loader_long(var::event_cursor) = 0xffffffffU;
    loader_long(0x4A178) = 0xbb800U;
    loader_long(0x4A17C) = 0xbb800U;
    loader_long(0x4A18C) = 0xc96b83U;
    loader_long(0x4A190) = 0x3U;
    loader_long(0x4A194) = 0xde32U;
    loader_long(var::sync_step) = 0x1eU;
    loader_long(var::point) = 0xffffffffU;
    loader_long(var::next_sync) = 0x7fffffffU;
    loader_long(var::list_start) = 0xffffffffU;
    loader_long(var::list_search) = 0xffffffffU;
    loader_long(var::found_position) = 0x1e00U;
    loader_long(var::write_pointer) = 0xffffffffU;
    loader_long(var::object_0_address) = 0xffffffffU;
    loader_long(0x4A1F0) = 0x6db5f0U;
    loader_long(var::next_sync_copy) = 0x7fffffffU;
    loader_long(var::pre_roll) = 0x10U;
    loader_long(0x4A29C) = 0xffffffffU;
    loader_long(var::other_time) = 0x1e00U;
    loader_uword(var::correct_countdown) = 10;

    // Filter table, Soft Link settings (+F8) and the additional 1,000
    // bytes transferred into object 7 (+13C) start in zeroed storage.
    set_loader_pointer(0x4A1D0, loader_address(0x49742));
    set_loader_pointer(0x4A24C, loader_address(0x40A0E));
    set_loader_pointer(0x4A290, loader_address(0x4355C));
    for (unsigned base : {0x40A0EU, 0x40A38U}) {
        loader_uword(base + 2) = 0x90;
        loader_uword(base + 16) = 1;
        loader_uword(base + 18) = 2;
    }
    set_loader_pointer(0x40A22, loader_address(0x4A1E0));   // 0x4A1E0: the record write pointer (recorder.c)
    set_loader_pointer(0x40A26, loader_address(var::write_limit));
    set_loader_pointer(0x40A2A, loader_address(var::last_length));
    loader_long(0x40A2E) = 0x01F07F00;
    set_loader_pointer(0x40A04, loader_address(var::request_event));
    set_loader_pointer(0x40A08, loader_address(var::request_event));
    set_loader_pointer(0x40A4C, loader_address(0x40A04));
    set_loader_pointer(0x40A50, loader_address(0x40A08));
    set_loader_pointer(0x40A54, loader_address(0x4A13A));

    for (unsigned base : {var::score_task, var::second_task})
        for (unsigned field = 0; field < 42; ++field)
            loader_long(base + field * 4) = field;
}

}  // namespace

/* LOADER_VARS 0x2C points to the loader's dongle routine (68000 code); draw_frame_and_check_dongle (0x100B28)
   also calls it through hook_138174: dongle.c answers. */
short loader_dongle_entry(int count, int challenge);

LOADER_VARS *loader_variables()
{
    static bool ready = false;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the loader's variable block at its ST address
    auto *vars = reinterpret_cast<LOADER_VARS *>(loader_address(loader_vars_address));
    if (!ready) {
        ready = true;
        initialize_loader();
        auto &memory = song_memory();
        vars->song_base = memory.data();          /* until the program sets its own (Malloc) */
        vars->mem_limit = memory.data() + memory.size();  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): end address
        be_write32(std::data(vars->mem_end.bytes), UINT32_MAX);   /* sentinel in copy_track_for_undo */
        vars->events_end = memory.data();
        be_write32(std::data(vars->dongle_routine.bytes), st_number<std::uint32_t>(&loader_dongle_entry));
        static gem::Resources graphics(gem::Library::about);
        set_loader_pointer(resource_tree_3_address, graphics.tree(3));
        set_loader_pointer(resource_tree_1_address, graphics.tree(1));
    }
    return vars;
}

namespace {

/* a loader data address for the program (the loader's variables are set up first) */
long loader_data(std::uint32_t address)
{
    static_cast<void>(loader_variables());
    return address_value(loader_address(address));
}

}  // namespace

long svc_0E() { stub_once("svc_0E (loader variables)"); return address_value(loader_variables()); }
long svc_11() { stub_once("svc_11 (status word)"); return loader_data(status_word_address); }
long svc_12() { stub_once("svc_12 (variable block)"); return loader_data(variables_2_address); }
long svc_1F() { stub_once("svc_1F (table)"); return loader_data(table_1f_address); }
long svc_25() { stub_once("svc_25 (table)"); return loader_data(table_25_address); }
long svc_2D() { stub_once("svc_2D (Softlink block)"); return loader_data(softlink_block_address); }
long svc_31() { stub_once("svc_31 (table)"); return loader_data(table_31_address); }
long svc_32() { stub_once("svc_32 (table)"); return loader_data(table_32_address); }
long svc_34() { stub_once("svc_34 (table)"); return loader_data(loader_var::second_task); }

/* Song memory services (0D, 14, 15, 17, 19, 20, 21, 22, 24, 28, 3A): song_memory.c. */

/* ---- direct-call table (svc 0x33): eight loader routines the main program calls through pointers ---- */

long loader_decode_cursor();                      /* event_cursor.c: entry 0 = 0x48E9A */
long loader_note_off_position();                  /* event_cursor.c: entries 3 and 4 */
long loader_encode_cursor();                      /* song_memory.c: entry 2 = 0x48DF2 */
long loader_find_position_entry(long position);   /* clock.c: entry 1 = 0x487A2 (argument on the stack) */

namespace {

/* 0x48FE0 forwards a word to the second resident task. As with svc_2E,
   keep the mailbox visible without calling a 68000 address on the host. */
long second_task_message(short message)
{
    loader_word(loader_var::second_task_message) = message;
    return 0;
}

LoaderEntries &direct_table()
{
    static LoaderEntries table = {
        loader_decode_cursor, loader_find_position_entry, loader_encode_cursor,
        loader_note_off_position, loader_note_off_position,
        svc_2E, second_task_message, loader_transform_matches
    };
    return table;
}

}  // namespace

long svc_33()
{
    stub_once("svc_33 (direct-call table)");
    return address_value(&direct_table());
}

constexpr short svc_read_word = 0x05;
constexpr short svc_score_message = 0x2E;

/* ---- trap #8 with the service number in a variable (object_edit_phase (0x10B44C): 1, 3, 5; call_loader_when_song_allocated: 0x2E) ----
   All four are translated; any other number is logged as missing.
   (edit_track_parameter (0x11EDD4) also stores this function's address over the play position pointer when
   the track number is above 33, as the original does: a trap that a real track number never reaches.)
   The decompiled program calls it with a variable argument list (its 68000 trap passes the arguments on the
   stack), so this one function keeps C varargs. */
long clab_trap8(short svc, ...)                   // NOLINT(cppcoreguidelines-pro-type-vararg): the program's call
{
    // NOLINTNEXTLINE(cppcoreguidelines-init-variables,cppcoreguidelines-pro-type-vararg): set by va_start
    std::va_list arguments;
    long result = 0;
    va_start(arguments, svc);                     // NOLINT(cppcoreguidelines-pro-bounds-array-to-pointer-decay)
    switch (svc) {
    case 0x01:                                     /* no-op */
        break;
    case 0x03:                                     /* trivial: returns its argument */
        result = va_arg(arguments, long);         // NOLINT(cppcoreguidelines-pro-type-vararg)
        break;
    case svc_read_word: {                                   /* read word at (pointer + offset) */
        const long pointer = va_arg(arguments, long);   // NOLINT(cppcoreguidelines-pro-type-vararg)
        const long offset = va_arg(arguments, long);    // NOLINT(cppcoreguidelines-pro-type-vararg)
        result = svc_05(pointer, offset);         /* song_memory.c: also the cartridge (dongle) reads */
        break;
    }
    case svc_score_message:
        result = svc_2E(static_cast<short>(va_arg(arguments, int)));   // NOLINT(cppcoreguidelines-pro-type-vararg)
        break;
    default:
        log_note("clab_trap8: service 0x{:02X} not handled", svc);
        stub_once("clab_trap8 (a service number that is not translated)");
    }
    va_end(arguments);                            // NOLINT(cppcoreguidelines-pro-bounds-array-to-pointer-decay)
    return result;
}

/* ---- loader detection and machine set-up (C-Lab assembly glue) ---- */

short clab_check_trap8_handler()
{
    stub_once("clab_check_trap8_handler");
    return 1;                                      /* loader present, real-time system not running */
}

short clab_find_trap8_handler() { return 1; }

long get_cookie([[maybe_unused]] long identifier)
{
    constexpr long cookie_not_found = -0x3ADE68B1;  /* as the original returns */
    return cookie_not_found;
}

void megaste_cache_off() { }
void megaste_cache_restore() { }
