/* Run the editor against a new in-memory track. These are expected song
   records for a deterministic edit sequence.
   The loader does not start its timer, MIDI input or window here. */
#include <array>
#include <cstdint>
#include <cstring>

#include "check.hpp"
#include "creator.h"
#include "loader_addresses.hpp"
#include "loader_entries.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"
#include "st_screen.h"

void play_routine(); // Windows sequencer entry called by the timer in clock.c

namespace {
namespace var = loader_var;
constexpr short track = 32; // first track in pattern 1
constexpr long attack = 8192;
constexpr unsigned neutral = 16;

void bind_editor()
{
    ldr_svc0E = st_ptr<LOADER_VARS *>(svc_0E());
    const auto &entries = *st_ptr<const LoaderEntries *>(svc_33());
    ldr_direct_0 = entries.decode;
    ldr_direct_2 = entries.encode;
    ldr_direct_7 = entries.transform;
    ldr_vars_fld_90_ptr = &loader_variables()->fld_90;
    ldr_event_cursor_ptr = loader_address(var::event_cursor);
    ldr_event_position_ptr = loader_address(var::event_position);
    // Follow init_memory's offsets from the two service return addresses.
    auto *status = st_pointer(svc_11());
    ldr_svc11 = status;
    ldr_svc12_0A_ptr = st_pointer(svc_12()) + 10;
    ldr_decoded_status_ptr = status + 0x0e;
    ldr_decoded_note_ptr = status + 0x10;
    ldr_decoded_velocity_ptr = status + 0x12;
    ldr_decoded_flags_ptr = status + 0x1a;
    ldr_decoded_port_ptr = status + 0x1c;
    ldr_svc12_74_ptr = st_pointer(svc_12()) + 0x74;
    check(ldr_svc12_74_ptr.get() == loader_address(var::double_rate));
}

song::Event slot(unsigned index)
{
    return song::Event(song::object(track).events().address() + index * song::event_size);
}

void reset_track(unsigned count)
{
    check(svc_0D() == 0 && svc_17(track) == 0);
    check(svc_21(slot(0).address(), slot(count).address()) == 0);
    check(slot(count).ends_list());
    quantize_operation = 1;
    quantize_event_mode = 0;
    loader_word(var::double_rate) = 0;
}

void put(unsigned index, unsigned tick, unsigned pitch, unsigned velocity,
         unsigned channel = 2, unsigned status = song::status_note_on, unsigned port = neutral)
{
    slot(index).set_raw((pitch << 24) | (status << 16) | tick);
    slot(index).set_tail(static_cast<std::uint16_t>((velocity << 9) | (port << 4) | channel));
}

void select_event(unsigned index)
{
    set_loader_pointer(var::event_cursor, slot(index).address());
    (*ldr_direct_0)();
}

void pair_at(unsigned length)
{
    put(0, attack, 60, 99);
    put(1, attack + length, 60, 43, 2, song::status_note_off);
    select_event(0);
}

void check_quantize_round_trip()
{
    reset_track(2);
    pair_at(96);
    std::array<unsigned char, 3 * song::event_size> original{};
    std::memcpy(original.data(), slot(0).address(), original.size());
    // Five coarse bits and three fine bits represent -128 through +127.
    for (long delta = -128; delta <= 127; ++delta) {
        const auto target = attack + delta;
        quantize_note_and_matching_off(target, slot(0).address());
        check(slot(0).position() == static_cast<unsigned>(target));
        check(slot(1).position() == static_cast<unsigned>(target + 96));
        const int biased = static_cast<int>(delta) + 128;
        check(((slot(0).tail() >> 4) & 31) == biased / 8);
        check(((slot(1).tail() >> 4) & 31) == 16 + biased % 8);
        check(loader_word(var::decoded_port) == -240 + biased % 8);
        check(loader_pointer(var::event_cursor) == slot(1).address());
        // The generated command calls the C17 inverse then encodes the attack.
        unquantize_note(slot(0).address());
        check(loader_pointer(var::event_cursor) == slot(0).address());
        check(!std::memcmp(original.data(), slot(0).address(), original.size()));
    }
    quantize_note_and_matching_off(attack - 19, slot(0).address());
    quantize_note_and_matching_off(attack + 45, slot(0).address());
    unquantize_note(slot(0).address());
    check(!std::memcmp(original.data(), slot(0).address(), original.size()));
}

void check_length_modes()
{
    reset_track(2);
    struct LengthCase {
        short operation;
        unsigned before;
        unsigned after;
    };
    // A 48-tick grid, rounded at 24. The editor keeps at least one tick.
    constexpr std::array cases{
        LengthCase{1, 23, 1}, LengthCase{1, 24, 48}, LengthCase{1, 72, 96},
        LengthCase{11, 12, 48}, LengthCase{12, 24, 48}, LengthCase{12, 69, 69},
        LengthCase{13, 69, 48}, LengthCase{13, 24, 24}, LengthCase{14, 69, 48},
        LengthCase{15, 69, 117}, LengthCase{16, 69, 21}, LengthCase{16, 24, 1}
    };
    for (const auto &item : cases) {
        pair_at(item.before);
        quantize_operation = item.operation;
        quantize_cursor_note_length(48, 24);
        check(slot(0).position() == attack && slot(1).position() == attack + item.after);
        check(loader_pointer(var::event_cursor) == slot(0).address());
        check(slot(1).data2() == 43 && slot(1).channel() == 2);
    }

    quantize_operation = 1;
    for (short rate : std::array<short, 2>{0, 1}) {
        pair_at(0);
        loader_word(var::double_rate) = rate;
        quantize_note_and_matching_off(attack, slot(0).address());
        check(slot(1).position() == attack + (rate ? 47 : 23));
    }
    for (short mode : std::array<short, 2>{2, 3}) {
        pair_at(0);
        quantize_event_mode = mode;
        check(move_event_keep_length(attack - 5) == -5);
        check(slot(1).position() == attack - 5 + (mode == 2 ? 32 : 1));
    }
    pair_at(0);
    quantize_note_and_matching_off(0xfff00, slot(0).address());
    check(slot(1).position() == 0xfff00); // no extra length near the end marker
    pair_at(96);
    move_event_with_note_off(0xfffe0);
    check(slot(1).position() == 0xffff0 && slot(2).ends_list());
}

void check_overlap_and_compaction()
{
    reset_track(7);
    put(0, 100, 64, 105);
    slot(1).set_raw(0x81234567); // continuation of the outer note
    slot(1).set_tail(0x890a);
    put(2, 110, 64, 92);
    put(3, 120, 64, 0, 3); // same key on a different channel
    put(4, 130, 64, 37, 2, song::status_note_off);
    put(5, 140, 64, 0); // outer release represented as note-on with velocity zero
    put(6, 150, 7, 81, 2, song::status_controller);
    select_event(0);
    check(cursor_note_length() == 40);
    check(st_pointer(matching_note_off) == slot(5).address());
    check(loader_pointer(var::event_cursor) == slot(0).address());
    check(loader_long(var::event_position) == 100);
    select_event(2);
    check(cursor_note_length() == 20);
    select_event(0);
    set_note_channel(15);
    check(slot(0).channel() == 15 && slot(5).channel() == 15);
    check(slot(2).channel() == 2 && slot(3).channel() == 3 && slot(4).channel() == 2);

    select_event(5);
    mark_event_and_paired_off_deleted();
    check(slot(5).data1() == 64 && slot(5).status() == song::status_note_on);
    select_event(0);
    mark_event_and_paired_off_deleted();
    check(slot(0).data1() == 127 && slot(5).data1() == 127);
    const auto size = svc_3A(track);
    check(svc_22(track) == 18 && svc_3A(track) == size - 18);
    check(slot(0).position() == 110 && slot(1).position() == 120);
    check(slot(2).position() == 130 && slot(3).position() == 150 && slot(4).ends_list());
    select_event(0);
    check(cursor_note_length() == 20);
}

void check_transpose_and_missing_release()
{
    reset_track(7);
    put(0, 99, 72, 87);
    put(1, 100, 125, 80);
    put(2, 110, 0, 99);
    put(3, 120, 127, 99);
    put(4, 130, 3, 100);
    put(5, 140, 90, 80);
    put(6, 150, 125, 50, 2, song::status_note_off);
    auto *events = slot(0).address();
    check(transpose_notes_range(0, 100, 140, events, 7) == 125);
    check(slot(1).data1() == 125 && slot(4).data1() == 3);
    check(transpose_notes_range(1, 100, 140, events, 7) == 125);
    // 132 folds to 120. The release follows even outside the selected range.
    check(slot(1).data1() == 120 && slot(6).data1() == 120);
    check(slot(0).data1() == 72 && slot(5).data1() == 90);
    check(slot(2).data1() == 0 && slot(3).data1() == 127 && slot(4).data1() == 10);
    check(transpose_notes_range(1, 130, 140, events, -12) == 10 && slot(4).data1() == 10);
    select_event(4);
    check(cursor_note_length() == 3000 && matching_note_off == 0);
    check(loader_pointer(var::event_cursor) == slot(4).address());
    check(loader_long(var::event_position) == 130);
    select_event(1);
    end_note_before(146);
    check(slot(6).position() == 145);
    select_event(1);
    end_note_before(147);
    check(slot(6).position() == 145);
}

void check_velocity_limits()
{
    reset_track(1);
    // Expand and compress around 64. Scaling must never create a release.
    constexpr std::array expected_low{1, 16, 40, 52, 58, 61, 64};
    constexpr std::array expected_high{127, 127, 101, 82, 73, 68, 64};
    for (short amount = -2; amount <= 4; ++amount) {
        const auto index = static_cast<std::size_t>(amount + 2);
        for (auto velocity : {40u, 101u}) {
            put(0, attack, 60, velocity);
            select_event(0);
            scale_velocity(amount);
            (*ldr_direct_2)();
            check(slot(0).data2() == (velocity == 40 ? expected_low.at(index) : expected_high.at(index)));
        }
        put(0, attack, 60, 0);
        select_event(0);
        scale_velocity(amount);
        check(loader_word(var::decoded_velocity) == 0);
    }
}

void check_signature_pair()
{
    reset_track(1);
    put(0, attack, 55, 4, 3, 0x70);
    const auto address = st_number<long>(slot(0).address());
    insert_signature_event_pair(address, attack + 192, 0x105, 3, 0);
    check(slot(0).position() == attack + 192 && slot(0).status() == 0x70);
    check(slot(0).data1() == 55 && slot(0).data2() == 5 && slot(0).channel() == 3);
    check(slot(1).is_continuation() && slot(1).data1() == 0xff);
    check(slot(2).position() == attack && slot(3).ends_list());
    check(loader_pointer(var::event_cursor) == slot(0).address());

    // Changing a signature already at this tick rewrites the pair in place.
    const auto size = svc_3A(track);
    insert_signature_event_pair(address, attack + 192, 7, 2, 1);
    check(svc_3A(track) == size && slot(0).channel() == 2 && slot(0).data2() == 7);
    check(slot(1).data1() == 0xf7 && slot(2).position() == attack && slot(3).ends_list());
}

void check_partial_quantization()
{
    reset_track(2);
    quantize_operation = 2;
    quantize_residual_percent = 25;
    for (const int distance : {-16, 16}) {
        // The nearest 48-tick boundary is 8208 in both directions.
        const auto start = static_cast<unsigned>(8208 - distance);
        put(0, start, 60, 99);
        put(1, start + 96, 60, 43, 2, song::status_note_off);
        select_event(0);
        std::array<unsigned char, 3 * song::event_size> original{};
        std::memcpy(original.data(), slot(0).address(), original.size());
        quantize_capture_window = 15;
        check(quantize_cursor_position(48, 24, 0) == 0);
        check(!std::memcmp(original.data(), slot(0).address(), original.size()));
        quantize_capture_window = 16;
        check(quantize_cursor_position(48, 24, 0) == distance * 3 / 4);
        const auto moved = static_cast<unsigned>(8208 - distance / 4);
        check(slot(0).position() == moved && slot(1).position() == moved + 96);
        // Requantizing first removes the old offset, even if capture now misses.
        select_event(0);
        quantize_capture_window = 15;
        check(quantize_cursor_position(48, 24, 1) == 0);
        check(!std::memcmp(original.data(), slot(0).address(), original.size()));
    }

    // With a 768-tick grid, -360 * 100 wraps to +29536 in the
    // signed 68000 word. Integer division leaves 295 ticks to subtract.
    put(0, 8040, 60, 99);
    put(1, 8136, 60, 0);
    select_event(0);
    quantize_capture_window = 384;
    quantize_residual_percent = 100;
    check(quantize_cursor_position(768, 384, 0) == -655);
    check(slot(0).position() == 7385 && slot(1).position() == 7481);

    pair_at(96);
    selected_quantize_mode = 1;
    song_header_set(0x20, 4); // 48 ticks in the original grid table
    quantize_cursor_to_header_grid();
    check(slot(0).position() == 8208 && slot(1).position() == 8304);
    check(loader_long(var::event_position) == 8208 && quantize_event_mode == 1);
    quantize_cursor_to_single_tick();
    check(slot(0).position() == attack && slot(1).position() == attack + 96);

    // Seven eighth notes per bar. 7680 ticks before bar one give 11
    // complete bars and 288 ticks left over.
    song_header_set(0x1c, 7);
    song_header_set(0x1e, 2);
    bar_length_mode = 1;
    compute_bar_length();
    check(bar_length_quotient == 11 && bar_length_remainder == 288 && bar_length_mode == 10);
}

void check_grid_scoring()
{
    reset_track(6);
    constexpr std::array starts{8204U, 8310U, 8402U};
    constexpr std::array targets{8208U, 8304U, 8400U};
    for (unsigned index = 0; index < starts.size(); ++index) {
        put(2 * index, starts.at(index), 60 + index, 99);
        put(2 * index + 1, starts.at(index) + 40, 60 + index, 0);
    }
    std::array<unsigned char, 7 * song::event_size> before{};
    auto *first = slot(0).address();
    std::memcpy(before.data(), first, before.size());
    current_object_events = first;
    min_quantize_offset = -12;
    max_quantize_offset = 12;
    for (short apply : std::array<short, 2>{0, 1}) {
        smoothed_quantize_offset = 0;
        check(quantize_notes_to_grid_values(apply, 8496, 48, first, 8208, 0) == slot(5).address());
        // Corrections of +4, -6, -2 ticks give 4^2 + (-10)^2 + 4^2.
        check(quantize_note_index == 132 && quantize_note_offset == 3);
        if (!apply)
            check(!std::memcmp(before.data(), first, before.size()));
    }
    for (unsigned index = 0; index < targets.size(); ++index) {
        check(slot(2 * index).position() == targets.at(index));
        check(slot(2 * index + 1).position() == targets.at(index) + 40);
    }
    shift_all_notes(first);
    check(!std::memcmp(before.data(), first, before.size()));
    check(quantize_notes_to_grid_values(1, 8496, 48, nullptr, 8208, 0) == nullptr);
    check(quantize_note_index == 0 && quantize_note_offset == 0);
}

void check_length_output()
{
    reset_track(4);
    put(0, attack, 60, 99);
    slot(1).set_raw(0x81ffffff); // end-marker bits inside an extension
    slot(1).set_tail(0x8080);
    slot(2).set_raw(0x82234567);
    slot(2).set_tail(0x890a);
    put(3, attack + 96, 60, 43, 2, song::status_note_off);
    select_event(0);
    note_length_range_start = 24;
    note_length_range_end = 108;
    const song::Event output(loader_pointer(var::write_pointer));
    set_note_length();
    check(!std::memcmp(slot(0).address(), output.address(), 3 * song::event_size));
    const auto release = output.next_event();
    check(release.position() == attack + 108 && release.status() == song::status_note_off);
    check(release.tail() == slot(3).tail() && release.next().ends_list());
    check(loader_pointer(var::event_cursor) == slot(0).address());
    select_event(3);
    set_note_length(); // skip the input release already written with the attack
    check(loader_pointer(var::write_pointer) == release.next().address());
    check(next_event() == 1 && loader_pointer(var::event_cursor) == slot(3).address());
    check(loader_long(var::event_position) == attack + 96);

    reset_track(2);
    put(0, attack, 71, 123);
    slot(1).set_raw(0x81ffffff);
    slot(1).set_tail(0xff80);
    select_event(0);
    reset_note_length_limits();
    const song::Event missing(loader_pointer(var::write_pointer));
    set_note_length();
    check(!std::memcmp(slot(0).address(), missing.address(), 2 * song::event_size));
    const auto synthesized = missing.next_event();
    check(synthesized.position() == attack + 96 && synthesized.status() == song::status_note_on);
    check(synthesized.data1() == 71 && synthesized.data2() == 0 && synthesized.channel() == 2);
    check(synthesized.next().ends_list() && loader_pointer(var::event_cursor) == slot(0).address());

    // A real release may reach 0xffffe. One tick further would be
    // the list terminator, so the editor moves it back to 0xffff0.
    for (short extra : std::array<short, 2>{0, 1}) {
        reset_track(2);
        put(0, song::take_end - 96, 60, 80);
        put(1, song::take_end, 60, 0);
        select_event(0);
        note_length_range_start = extra;
        const song::Event last(loader_pointer(var::write_pointer));
        set_note_length();
        check(last.next().position() == (extra ? 0xffff0U : song::take_end));
        check(last.next().next().ends_list());
    }

    reset_track(2);
    put(0, attack, 0, 0, 2, song::status_marker);
    put(1, attack + 1, 7, 42, 2, song::status_controller);
    const song::Event control(loader_pointer(var::write_pointer));
    select_event(0);
    set_note_length();
    check(loader_pointer(var::write_pointer) == control.address());
    check(next_event() == 0);
    set_note_length();
    check(!std::memcmp(slot(1).address(), control.address(), song::event_size));
    check(control.next().ends_list());
}

void check_track_settings()
{
    reset_track(3);
    constexpr short other = track + 1;
    check(object_has_data(track) && !object_has_data(other));
    check(svc_17(other) == 0 && object_has_data(other));
    check(seek_first_event_and_test_empty(other) && object_first_position(other) == 0);
    put(0, attack, 60, 99, 2, song::status_note_on, 19);
    put(1, attack + 40, 60, 0);
    put(2, attack + 41, 7, 81, 2, song::status_controller);
    check(!seek_first_event_and_test_empty(track) && object_first_position(track) == attack);
    check(loader_pointer(var::event_cursor) == slot(0).address());

    object_header_set(3, 0, 1, 0xe7);
    track_parameter_set(4, track, 12);
    track_parameter_set(5, track, -7);
    track_parameter_set(6, track, -20);
    track_parameter_set(8, track, 3);
    track_parameter_set(9, track, 48);
    track_parameter_set(10, track, 72);
    track_parameter_set(16, track, -17);
    const auto source = song::object(track);
    const auto destination = song::object(other);
    std::memcpy(source.data(22), "Original ", 9);
    std::memcpy(destination.data(22), "New track", 9);
    source.byte(31) = 0xa5;
    check(copy_object_header(track, other) == song::object_header_size);
    check(!std::memcmp(destination.data(22), "New track", 9));
    check(!std::memcmp(source.data(0), destination.data(0), 22));
    check(!std::memcmp(source.data(31), destination.data(31), song::object_header_size - 31));
    check(track_parameter_get(3, other) == 0xe7 && destination.delay() == -17);
    check(object_header_get(5, 1, 1) == -7 && destination.velocity() == -20);

    std::array<unsigned char, 54> settings{};
    read_track_parameters(other, settings.data());
    check(be_read16(settings.data()) == 7 && be_read16(&settings.at(2)) == 10);
    check(be_read16(&settings.at(4)) == 0xfff9 && be_read16(&settings.at(52)) == 3);
    check(be_read32(&settings.at(14)) == 0xffffffefU);
    check(be_read16(&settings.at(26)) == 1 && be_read16(&settings.at(28)) == 127);

    process_delay_enabled = 1;
    process_change_channel = 1;
    process_channel_index = 4;
    process_note_limits_enabled = 1;
    process_velocity_scale = 1;
    process_velocity_offset_enabled = 1;
    process_reset_port = 1;
    select_event(0);
    apply_track_parameters_to_event(settings.data());
    // Halve the difference from 64 before subtracting 20 from velocity.
    check(slot(0).position() == attack - 17 && slot(0).data2() == 61);
    check(slot(0).channel() == 4 && ((slot(0).tail() >> 4) & 31) == neutral);
    check(slot(1).channel() == 2 && slot(1).position() == attack + 40);

    process_change_channel = 0;
    put(0, 10, 73, 99);
    put(1, 50, 73, 0);
    select_event(0);
    apply_track_parameters_to_event(settings.data());
    check(slot(0).data1() == 127 && slot(1).data1() == 127);
    // A controller below the low key survives. Its delay clips at zero.
    put(2, 15, 7, 81, 2, song::status_controller);
    select_event(2);
    apply_track_parameters_to_event(settings.data());
    check(slot(2).status() == song::status_controller && slot(2).position() == 0);
    check(slot(2).data1() == 7 && slot(2).data2() == 81 && slot(3).ends_list());
}

void check_builtin_grooves()
{
    reset_track(2);
    pair_at(48);
    const auto *selected = slot(0).address();
    for (short rate : std::array<short, 2>{0, 1}) {
        loader_word(var::double_rate) = rate;
        const int factor = rate + 1;
        // The second rhythm divides a quarter at 52, 96 and 148 ticks.
        set_up_quantize_grid(-2);
        check(quantize_cycle_ticks == 192 * factor);
        advance_quantize_grid(7680 + 52 * factor);
        check(groove_reference_tick == 7680 && groove_next_tick == 7680 + 52 * factor);
        advance_quantize_grid(7680 + 53 * factor);
        check(groove_reference_tick == 7680 + 52 * factor && groove_next_tick == 7680 + 96 * factor);
        // Jump 100 cycles, then cross the last point of a wide grid.
        set_up_quantize_grid(-14);
        const long base = 7680 + 100 * 192 * factor;
        advance_quantize_grid(base + 145 * factor);
        check(groove_reference_tick == base + 144 * factor && groove_next_tick == base + 192 * factor);
        set_up_quantize_grid(-18);
        advance_quantize_grid(7680 + 64 * factor);
        check(groove_reference_tick == 7680 + 64 * factor - 1 && groove_next_tick == 7680 + 64 * factor);
        advance_quantize_grid(7680 + 64 * factor + 1);
        check(groove_reference_tick == 7680 + 64 * factor && groove_next_tick == 7680 + 96 * factor);
        check(loader_pointer(var::event_cursor) == selected && loader_long(var::event_position) == attack);
    }
}

void check_reference_groove()
{
    reset_track(4);
    // Reference attacks at 7680 and 7732, repeating every 192 ticks.
    constexpr short source = track + 1;
    check(svc_17(source) == 0);
    const auto first = song::object(source).events();
    check(svc_21(first.address(), first.data(3 * song::event_size)) == 0);
    first.set_raw(0x3c901e00);
    first.set_tail((41 << 9) | 0x102);
    first.next().set_raw(0x3e901e34);
    first.next().set_tail((99 << 9) | 0x102);
    const auto loop = first.next().next();
    loop.set_raw(0x401ec0);
    loop.set_tail(0);
    song_header_set(0x330, 1);
    song_header_set(0x340, 1);
    song_header_set(0x350, 26);
    put(0, 7706, 60, 75); // equal distances, exactly at the capture boundary
    put(1, 7738, 60, 0);
    put(2, 7759, 62, 99); // one tick outside capture
    put(3, 7810, 62, 0);
    select_event(0);
    set_up_quantize_grid(1);
    check(groove_reference_tick == 7680 && groove_velocity_offset == -23);
    select_event(2);
    advance_groove_reference(7706);
    check(groove_reference_tick == 7680 && groove_next_tick == 7732);
    check(groove_velocity_offset == -23 && next_groove_velocity_offset == 35);
    check(loader_pointer(var::event_cursor) == slot(2).address() && loader_long(var::event_position) == 7759);
    advance_groove_reference(7850);
    check(groove_reference_tick == 7732 && groove_next_tick == 7872);
    check(groove_velocity_offset == 35 && next_groove_velocity_offset == -23);
    check(loader_pointer(var::event_cursor) == slot(2).address() && loader_long(var::event_position) == 7759);

    std::array<unsigned char, 5 * song::event_size> before{};
    auto *notes = slot(0).address();
    std::memcpy(before.data(), notes, before.size());
    smoothed_quantize_offset = 0;
    check(quantize_range(0, 7900, 11, notes, 7680, 0) == slot(3).address());
    check(quantize_note_index == 676 && quantize_note_offset == 1);
    check(!std::memcmp(before.data(), notes, before.size()));
    smoothed_quantize_offset = 0;
    check(quantize_range(1, 7900, 11, notes, 7680, 0) == slot(3).address());
    check(slot(0).position() == 7732 && slot(1).position() == 7764);
    check(slot(2).position() == 7759 && slot(3).position() == 7810);
    shift_all_notes(notes);
    check(!std::memcmp(before.data(), notes, before.size()));

    // A corrupt zero-length loop must not spin. A missing source must
    // not search the next object for a note.
    loop.set_raw(0x401e00);
    set_up_quantize_grid(1);
    advance_groove_reference(7800);
    check(groove_next_tick == song::list_end && next_groove_velocity_offset == 0);
    song_header_set(0x330, 2);
    set_up_quantize_grid(1);
    check(groove_next_tick == song::take_end);
    song_header_set(0x340, 127);
    set_up_quantize_grid(1);
    check(groove_next_tick == song::take_end);
}

void check_ghost_headers()
{
    reset_track(2);
    pair_at(80);
    for (short object : std::array<short, 3>{33, 34, 35})
        check(svc_17(object) == 0);
    selected_track = 1;
    selected_pattern = 1;
    check(first_pattern_object(1) == 32 && current_object_number() == 33);
    for (short object : std::array<short, 4>{32, 33, 34, 35})
        track_parameter_set(3, object, object == 34 ? 6 : 5);
    track_parameter_set(20, 33, 32);
    track_parameter_set(20, 34, 32);
    track_parameter_set(20, 35, 91);
    // A group edit can change the matching channels and their settings,
    // but even the all-channels scope cannot propagate a link.
    apply_parameter_to_tracks(2, 32, 50, 10, 32, 4);
    check(!song::object(32).ghost_of() && song::object(33).ghost_of() == 32);
    check(song::object(34).ghost_of() == 32 && song::object(35).ghost_of() == 91);
    apply_parameter_to_tracks(1, 0, -7, 3, 32, 4);
    check(track_parameter_get(5, 32) == -7 && track_parameter_get(5, 33) == -7);
    check(track_parameter_get(5, 34) == 0 && track_parameter_get(5, 35) == -7);
    prepare_track_header_copy();
    check(!song::object(0).ghost_of() && !song::object(1).ghost_of());
    check(song::object(33).ghost_of() == 32 && track_parameter_get(5, 0) == -7);
    auto *original = slot(0).address();
    swap_pattern_entries(32, 35);
    check(song::object(35).events().address() == original && song::object(33).ghost_of() == 32);
    swap_pattern_entries(35, 32);
    check(slot(0).address() == original && slot(0).position() == attack && slot(1).position() == attack + 80);
}

void check_loop_filter()
{
    reset_track(5);
    put(0, attack, 60, 83);
    slot(1).set_raw(0x81400000);
    slot(1).set_tail(0x8080);
    put(2, attack + 12, 0, 0, 1, song::status_marker); // non-loop marker on another channel
    put(3, attack + 24, 60, 0);
    put(4, attack + 100, 0, 0, 0, song::status_marker);
    current_object_events = slot(0).address();
    select_event(0);
    std::array<unsigned char, 4 * song::event_size> before{};
    std::memcpy(before.data(), slot(0).address(), before.size());
    const auto size = svc_3A(track);
    song_header_set(0x1e, 0);
    filter_event_attributes = 4;
    filter_event_extensions = 7;
    filter_note_on = 5;
    filter_special_events = 6;
    save_restore_filter_flags(1, 1);
    filter_special_events = 0;
    check(set_loop_length(4) == 0);
    check(loader_pointer(var::event_cursor) == slot(4).address());
    check(slot(4).raw() == 0x402100 && slot(4).tail() == 0);
    check(svc_3A(track) == size && slot(5).ends_list());
    check(!std::memcmp(before.data(), slot(0).address(), before.size()));

    select_event(0);
    check(set_loop_length(0) == 1 && slot(4).data1() == 127);
    check(svc_22(track) == 6 && slot(4).ends_list());
    select_event(0);
    check(set_loop_length(32000) == 1); // too late to represent
    check(svc_3A(track) == size - 6 && slot(4).ends_list());
    check(!std::memcmp(before.data(), slot(0).address(), before.size()));
    save_restore_filter_flags(0, 0);
    check(filter_event_attributes == 4 && filter_event_extensions == 7);
    check(filter_note_on == 5 && filter_special_events == 6);
}

void check_channel_masks()
{
    channel_mask_first = 0;
    channel_mask_second = 0;
    constexpr short bank = 16;
    for (short channel = 0; channel < bank * 2; ++channel) {
        const auto bit = 1U << (channel % bank);
        channel_mask_set(channel, 1);
        check(channel_mask_first == (channel < bank ? bit : 0U));
        check(channel_mask_second == (channel < bank ? 0U : bit));
        check(channel_mask_get(channel) == 1 && !channel_mask_get(static_cast<short>(channel ^ bank)));
        channel_mask_set(channel, 0);
        check(!channel_mask_first && !channel_mask_second);
    }
    reset_track(2);
    pair_at(48);
    track_parameter_set(3, track, 0xa5);
    track_parameter_set(3, 1, 0xe7);
    check(clear_track_channel(track) == 3 && song::object(track).port_channel() == 0xa0);
    check(clear_track_channel(-track) == 3 && song::object(track).port_channel() == 0xe0);
    check(song::object(1).port_channel() == 0xe7);
}

void check_record_count()
{
    reset_track(4);
    put(0, attack, 60, 85);
    slot(1).set_raw(0x810fffff); // end-tick bits inside a continuation
    slot(1).set_tail(0x8080);
    put(2, attack + 1, 67, 83, 3);
    put(3, attack + 48, 60, 0);
    current_object_events = slot(0).address();
    select_event(0);
    check(count_events() == 4 && edited_event_count == 4);
    check(static_cast<unsigned>(editor_event_total) == st_address(slot(4).address()));
    check(seek_event_by_status_and_note(0x93, 67) == 1);
    check(loader_pointer(var::event_cursor) == slot(2).address());
    check(!seek_event_by_status_and_note(0x93, 60));
    check(loader_pointer(var::event_cursor) == slot(3).address());

    select_event(0);
    delete_note_and_off();
    check(compact_and_count(track) == 3 * static_cast<long>(song::event_size));
    check(edited_event_count == 1 && slot(0).data1() == 67 && slot(1).ends_list());
    check(static_cast<unsigned>(editor_event_total) == st_address(slot(1).address()));
    check(loader_uword(var::relocate_flags) == 0xb00);
    check(compact_and_count(track) == 0 && !loader_uword(var::relocate_flags));
}

// Write the original dialog bytes directly. Keep these offsets independent
// of the implementation's field names so a shifted selector fails the test.
using TransformPage = std::array<unsigned char, 80>;

TransformPage note_page()
{
    TransformPage page{};
    page.at(0) = 1;
    page.at(24) = page.at(31) = song::status_note_on;
    be_write16(&page.at(34), 0xfffe); // channel, pitch and velocity from the working table
    be_write16(&page.at(36), 0xfffd);
    be_write16(&page.at(38), 0xfffc);
    be_write16(&page.at(40), 0xffff);
    return page;
}

void check_transform_fields()
{
    editor_open = 0;
    for (unsigned char field = 1; field <= 5; ++field) {
        reset_track(2);
        pair_at(96);
        auto page = note_page();
        page.at(42) = field;
        page.at(2) = 1;
        be_write16(&page.at(44), 7);
        transform_events(track, 2, page.data());
        const auto channel = field == 1 ? 9U : 2U;
        const auto pitch = field == 2 ? 67U : 60U;
        const auto tick = field == 5 ? attack + 7 : attack;
        check(slot(0).channel() == channel && slot(0).data1() == pitch);
        check(slot(0).data2() == (field == 3 ? 106 : 99));
        check(slot(0).position() == static_cast<unsigned>(tick));
        check(slot(1).channel() == channel && slot(1).data1() == pitch);
        check(slot(1).status() == song::status_note_off && slot(1).data2() == 43);
        check(slot(1).position() == static_cast<unsigned>(tick + (field == 4 ? 103 : 96)));
        check(slot(2).ends_list());
    }
    reset_track(2);
    pair_at(96);
    auto page = note_page();
    page.at(42) = 3;
    page.at(2) = 3; // scale first, then add
    be_write32(&page.at(54), 5000);
    be_write16(&page.at(44), 4);
    be_write16(&page.at(36), 0xfffc); // new pitch from modified velocity
    be_write16(&page.at(38), 0xfffd); // new velocity from original pitch
    transform_events(track, 1, page.data());
    check(slot(0).data1() == 53 && slot(0).data2() == 60);
    check(slot(1).data1() == 53 && slot(1).data2() == 43);
}

void check_transform_selection()
{
    reset_track(8);
    for (unsigned index = 0; index < 4; ++index) {
        const unsigned tick = attack + index * 64;
        put(2 * index, tick, 56 + index, 80);
        put(2 * index + 1, tick + 48, 56 + index, 0);
    }
    select_event(0);
    auto page = note_page();
    page.at(1) = 2;
    be_write32(&page.at(4), 512);
    be_write32(&page.at(8), 704); // exclusive, relative to tick 7680
    page.at(42) = 3;
    page.at(2) = 4;
    be_write16(&page.at(48), 12);
    be_write16(&page.at(50), 36);
    transform_events(track, 2, page.data());
    // The ST truncates the fraction to 512ths before multiplying by 24.
    check(slot(0).data2() == 92 && slot(2).data2() == 99);
    check(slot(4).data2() == 107 && slot(6).data2() == 80);

    select_event(0);
    page = note_page();
    page.at(0) = 0xa5; // channel equal, note and velocity inside half-open ranges
    page.at(25) = 2;
    page.at(27) = 57;
    page.at(28) = 59;
    page.at(29) = 99;
    page.at(30) = 107;
    be_write16(&page.at(34), 7);
    transform_events(track, 2, page.data());
    for (unsigned index = 0; index < 8; ++index)
        check(slot(index).channel() == (index == 2 || index == 3 ? 7U : 2U));

    select_event(0);
    page = note_page();
    page.at(1) = 0x20;
    be_write32(&page.at(12), 47);
    be_write32(&page.at(16), 48);
    be_write16(&page.at(36), 76);
    transform_events(track, 2, page.data());
    check(slot(0).data1() == 56 && slot(6).data1() == 59);
    select_event(0);
    page.at(1) = 0x30; // original tests the same lower bound twice
    be_write32(&page.at(16), 49);
    transform_events(track, 2, page.data());
    check(slot(0).data1() == 76 && slot(6).data1() == 76);
}

void check_transform_release()
{
    reset_track(2);
    put(0, attack, 64, 82, 2, song::status_controller);
    put(1, attack + 60, 67, 55, 3, song::status_controller);
    select_event(0);
    auto page = note_page();
    page.at(24) = song::status_controller;
    // Refuse the new note-off at the memory boundary.
    auto *vars = loader_variables();
    auto *limit = vars->mem_limit.get();
    vars->mem_limit = loader_pointer(var::write_pointer) + song::event_size;
    std::array<unsigned char, 3 * song::event_size> before{};
    std::memcpy(before.data(), slot(0).address(), before.size());
    transform_events(track, 1, page.data());
    vars->mem_limit = limit;
    check(!std::memcmp(before.data(), slot(0).address(), before.size()));
    select_event(0);
    transform_events(track, 1, page.data());
    check(slot(0).status() == song::status_note_on && slot(0).data2() == 82);
    check(slot(1).position() == attack + 24 && slot(1).data1() == 64 && !slot(1).data2());
    check(slot(2).status() == song::status_controller && slot(2).data1() == 67 && slot(3).ends_list());

    reset_track(2);
    pair_at(60);
    page = note_page();
    page.at(31) = song::status_controller;
    transform_events(track, 1, page.data());
    check(slot(0).status() == song::status_controller && slot(1).data1() == 127);
    check(svc_22(track) == static_cast<long>(song::event_size) && slot(1).ends_list());
}

// Compare the chosen path to hand-computed costs. Two attacks need
// corrections of -5 and -7, so the score is 25 + 4. Preference 12 gives
// weight 1, for a total of 30. A repeat bonus of 20 changes the winner.
void check_slot_search()
{
    reset_track(4);
    constexpr long origin = 7680;
    put(0, origin + 5, 60, 98);
    put(1, origin + 25, 60, 0);
    put(2, origin + 55, 62, 86);
    put(3, origin + 75, 62, 0);
    auto *first = slot(0).address();
    current_object_events = first;
    select_event(0);
    std::array<unsigned char, 5 * song::event_size> before{};
    std::memcpy(before.data(), first, before.size());

    std::array<unsigned char, 60> page{};
    for (unsigned index = 0; index < 8; ++index) {
        page.at(index) = index < 2 ? 4 : 10;
        page.at(16 + index) = 12;
        page.at(40 + index) = 10;
    }
    page.at(48) = 1;
    const int saved = quantize_groove_data;
    quantize_groove_data = static_cast<int>(st_address(page.data()));
    quantize_range_offset = origin;
    quantize_segment_count = 0;
    quantize_slot_index = 0;
    quantize_path_index = -1;
    smoothed_quantize_offset = 0;
    min_quantize_offset = -12;
    max_quantize_offset = 12;
    constexpr unsigned path_offset = 0x38fb7;
    std::array<unsigned char, 17> path{};
    auto score = [&](short previous, long expected, unsigned winner) {
        quantize_segment_start = INT32_MAX;
        quantize_segment(0, origin, origin + 192, first, previous);
        check(quantize_segment_start == expected && quantize_segment_count == 0);
        std::memcpy(path.data(), atari_mem + path_offset, path.size());
        check(path.at(1) == winner && path.at(2) == 99);
        check(smoothed_quantize_offset == 0 && !std::memcmp(before.data(), first, before.size()));
    };
    score(-1, 30, 0);
    score(1, 10, 1);
    page.at(25) = 3; // candidate 1 now requires three grid points
    score(1, 30, 0);
    check(find_quantize_path(origin, origin + 192, first, path.data()) == slot(3).address());
    check(slot(0).position() == origin && slot(1).position() == origin + 20);
    check(slot(2).position() == origin + 48 && slot(3).position() == origin + 68);
    check(quantize_path_index == 0);
    shift_all_notes(first);
    check(!std::memcmp(before.data(), first, before.size()));
    quantize_groove_data = saved;
}

void check_seek_with_extensions()
{
    reset_track(4);
    put(0, attack, 60, 98);
    slot(1).set_raw(0x810fffff);
    slot(1).set_tail(0xfefe);
    put(2, attack + 20, 64, 82);
    put(3, attack + 30, 60, 0);
    auto *first = slot(0).address();
    check(seek_event_position(attack, first) == 1 && loader_pointer(var::event_cursor) == first);
    check(seek_event_position(attack + 1, first) == 1);
    check(loader_pointer(var::event_cursor) == slot(2).address());
    check(seek_event_position(attack + 30, first) == 1);
    check(loader_pointer(var::event_cursor) == slot(3).address());
    check(seek_event_position(song::list_end, first) == 0);
    check(loader_pointer(var::event_cursor) == slot(4).address());
}

// Navigation can intentionally return an address and a decoded tick
// from different records. Assert them separately using the loader slots.
void check_editor_search()
{
    reset_track(7);
    put(0, attack, 60, 98);
    for (unsigned index = 1; index <= 3; ++index) {
        slot(index).set_raw(0x810fffff);
        slot(index).set_tail(static_cast<unsigned short>(index));
    }
    put(4, attack + 20, 65, 87, 3);
    put(5, attack + 20, 60, 0);
    put(6, attack + 48, 65, 40, 3, song::status_note_off);
    current_object_events = slot(0).address();
    auto cursor_at = [](unsigned index) { return loader_pointer(var::event_cursor) == slot(index).address(); };
    select_event(0);
    check(cursor_back_one() && cursor_at(0));
    select_event(1);
    check(!is_continuation_event());
    check(advance_to_last_extension() == 0x4190 && cursor_at(3));
    check(back_up_editor_event_cursor() == 1 && cursor_at(2));
    check(is_continuation_event() == 1 && !cursor_to_event_head() && cursor_at(0));
    check(!back_up_editor_event_cursor() && cursor_at(0));
    check(!seek_event_position(0xfffff, slot(0).address()) && cursor_at(7));
    check(!cursor_back_one() && cursor_at(6));

    save_restore_filter_flags(1, 0);
    edit_interrupt_state = 0;
    filter_event_extensions = 1;
    select_event(0);
    check(seek_event_after(attack + 20) && cursor_at(5));
    check(loader_long(var::event_position) == attack + 48);
    select_event(6);
    check(seek_event_after(attack + 1) && cursor_at(0));
    check(loader_long(var::event_position) == attack + 20);
    select_event(0);
    check(seek_channel_event(3) && cursor_at(4));
    check(!seek_channel_event(7) && cursor_at(6));
    select_event(4);
    seek_matching_decoded_event(track);
    check(cursor_at(4));
    loader_word(var::decoded_velocity) = 77;
    seek_matching_decoded_event(track);
    check(cursor_at(5)); // the last event cursor_at the same tick when no exact match exists

    filter_note_on = 1;
    filter_event_attributes = 4;
    select_event(0);
    check(!check_panic_key() && cursor_at(6));
    check(check_panic_key() && cursor_at(6));
    check(previous_filtered_event() && cursor_at(0));
    save_restore_filter_flags(0, 0);
}

void check_row_search()
{
    reset_track(6);
    put(0, attack, 60, 86);
    put(1, attack + 4, 60, 0);
    put(2, attack + 8, 63, 87, 3);
    put(3, attack + 12, 62, 99);
    put(4, attack + 24, 60, 64);
    put(5, attack + 36, 60, 85);
    auto *first = slot(0).address();
    current_object_events = first;
    list_start_position = attack;
    event_list_x = 15;
    list_header_width = 23;
    list_ticks_per_pixel = 4;
    list_quantize_enabled = 0;
    std::array<unsigned char, 32> rows{};
    const int saved = list_row_table;
    list_row_table = static_cast<int>(st_address(rows.data()));
    rows.at(0) = 0x92;
    rows.at(16) = 0x92;
    rows.at(17) = 60;
    check(find_list_row_for_event(0, 2, first) == 1);
    check(find_list_row_for_event(0, 2, slot(1).address()) == -1);
    check(next_event_for_list_row(attack + 12, slot(1).address(), rows.data()) == nullptr);
    check(next_event_for_list_row(attack + 13, slot(1).address(), rows.data()) == slot(3).address());
    check(list_event_x == 41 && list_event_value == 99);
    list_quantize_enabled = 1;
    check(next_event_for_list_row(attack + 12, slot(1).address(), rows.data()) == slot(2).address());
    check(list_event_x == 40 && list_event_value == 87);
    list_quantize_enabled = 0;
    rows.at(1) = 60;
    check(nearest_event_in_list_row(attack + 48, attack + 12, first, rows.data()) == slot(4).address());
    check(list_event_x == 44 && list_event_value == 64);
    check(nearest_event_in_list_row(attack + 48, attack, first, rows.data()) == first);
    check(list_event_x == 38 && list_event_value == 86);
    select_event(3);
    check(event_field_as_long(0) == 0x0c000000 && event_field_as_long(3) == 62);
    check(event_field_as_long(1) == (199L << 15) && event_field_as_long(2) == 512);
    check(event_field_as_long(9) == 9);
    list_row_table = saved;
}

// The outer attack has both a nested pair and a release on another
// channel between it and its own release. Preserve the continuation.
void check_paired_pitch_edit()
{
    reset_track(6);
    put(0, attack, 64, 95);
    slot(1).set_raw(0x81234567);
    slot(1).set_tail(0x89ab);
    put(2, attack + 6, 64, 81);
    put(3, attack + 10, 64, 0, 3);
    put(4, attack + 16, 64, 42, 2, song::status_note_off);
    put(5, attack + 24, 64, 0);
    note_off_cached = 0;
    arrange_visible_rows = 0;
    be_write32(atari_mem + 0x383e6, 0);
    matrix_display_enabled = hyper_display_enabled = score_task_active = 0;
    select_event(0);
    std::array<unsigned char, 6 * song::event_size> expected{};
    std::memcpy(expected.data(), slot(0).address(), expected.size());
    change_note_and_matching_off(71);
    expected.front() = expected.at(5 * song::event_size) = 71;
    check(!std::memcmp(expected.data(), slot(0).address(), expected.size()));
    check(loader_pointer(var::event_cursor) == slot(0).address());
    check(note_off_cached == 1 && st_pointer(cached_note_off_event) == slot(5).address());
    check(prior_editor_note == 64);
    change_note_and_matching_off(73);
    expected.front() = expected.at(5 * song::event_size) = 73;
    check(!std::memcmp(expected.data(), slot(0).address(), expected.size()));
    check(prior_editor_note == 71);

    // Delete just the outer pair, compact, and check the three survivors.
    select_event(2);
    mark_list_event_and_note_off_deleted(slot(0).address());
    check(loader_pointer(var::event_cursor) == slot(2).address());
    check(slot(0).status() == 0 && slot(0).data1() == 127 && slot(0).data2() == 95);
    check(slot(5).status() == 0 && slot(5).data1() == 127 && !slot(5).data2());
    check(svc_22(track) == 3 * song::event_size);
    check(!std::memcmp(slot(0).address(), &expected.at(2 * song::event_size), 3 * song::event_size));
    check(slot(3).ends_list());
    note_off_cached = 0;
}

void check_packed_values()
{
    reset_track(1);
    auto event = slot(0);
    for (short value = -1; value <= 128; ++value) {
        const int limited = value < 0 ? 0 : value > 127 ? 127 : value;
        for (unsigned status : {0x70U, 0x90U, 0xb0U, 0xc0U, 0xd0U, 0xe0U}) {
            put(0, attack, 1, 84, 3, status, 21);
            auto raw = event.raw();
            auto tail = event.tail();
            set_list_event_value(value, event.address());
            const int stored = status == 0x90 && !limited ? 1 : limited;
            check(list_event_value == stored);
            if (status == 0xc0 || status == 0xd0) {
                check(event.data1() == stored && event.tail() == tail);
                check((event.raw() & 0x00ffffff) == (raw & 0x00ffffff));
            } else {
                check(event.raw() == raw);
                check((event.tail() & 0x1f7) == (tail & 0x1f7));
                if (status == 0x70)
                    check(event.data2() + ((event.channel() & 8) ? 128 : 0) == 2 * stored);
                else
                    check(event.data2() == stored && event.channel() == 3);
            }
        }
        check(slot(1).ends_list());
    }
    event.set_raw(0x81c01e00);
    event.set_tail(0xff03);
    set_list_event_value(0, event.address());
    check(event.raw() == 0x81c01e00 && event.tail() == 0x0103);
}

// Compare the complete monochrome framebuffer with an independent
// inclusive rectangle. Use both original column tables and a patterned
// background so a solid fill cannot pass as an XOR selection.
void check_editor_pixels()
{
    constexpr std::array<int, 7> normal{0, 104, 168, 184, 224, 256, 359};
    constexpr std::array<int, 7> extension{104, 136, 168, 200, 232, 264, 296};
    constexpr int left = 150;
    constexpr int top = 83;
    constexpr int stride = 80;
    constexpr int height = 16;
    constexpr int bytes = stride * 400;
    std::array<unsigned char, bytes> background{};
    for (unsigned index = 0; index < background.size(); ++index)
        background.at(index) = static_cast<unsigned char>(index * 37 + 3);
    void *screen = Logbase();
    std::memcpy(screen, background.data(), background.size());
    vdi_handle = 2;
    vsf_color(2, 1);
    vsf_interior(2, 1);
    screen_rez = 2;
    scr_font_height = height;
    text_baseline = 13;
    arrange_cursor_row = 2;
    arrange_list_x = left;
    arrange_list_y = 64;
    editor_open = 1;
    auto expect = [&](const auto &edges, int column) {
        auto expected = background;
        for (int line = top; line < top + height; ++line) {
            for (int pixel = left + edges.at(column); pixel <= left + edges.at(column + 1); ++pixel)
                expected.at(line * stride + pixel / 8) ^= static_cast<unsigned char>(128 >> (pixel % 8));
        }
        check(!std::memcmp(screen, expected.data(), bytes));
    };
    for (short layout : std::array<short, 2>{0, 1}) {
        editor_layout_row = layout;
        for (short column = 0; column < 6; ++column) {
            event_column = column;
            check(invert_event_column() == 1);
            expect(layout ? extension : normal, column);
            check(invert_event_column() == 1);
            check(!std::memcmp(screen, background.data(), bytes));
        }
    }

    // Exercise the key handler and both clamped ends. An extra inversion
    // would leave an old column or a single shared edge behind.
    auto *sync = st_pointer(svc_12());
    ldr_svc12_24_ptr = sync + 0x24;
    ldr_run_flags_ptr = sync + 4;
    ldr_preview_request_ptr = sync + 0x16;
    ldr_preview_length_ptr = st_pointer(svc_11()) + 0x22;
    event_preview_enabled = 1;
    editor_layout_row = 0;
    event_column = 0;
    check(invert_event_column() == 1);
    for (short direction : std::array<short, 2>{1, -1}) {
        key_scan_word = direction > 0 ? 0x4d00 : 0x4b00;
        for (int step = 1; step <= 6; ++step) {
            int distance = step < 5 ? step : 5;
            int column = direction > 0 ? distance : 5 - distance;
            pattern_digit_timeout = 90;
            event_editor_key_command();
            check(event_column == column && !pattern_digit_timeout);
            check(be_read16(ldr_preview_length_ptr.get()) == 192 && be_read16(ldr_preview_request_ptr.get()) == 1);
            expect(normal, column);
        }
    }
    check(invert_event_column() == 1);
    check(!std::memcmp(screen, background.data(), bytes));
}

void check_editor_bounds()
{
    screen_rez = 2;
    work_x = 4;
    work_y = 10;
    work_width = 620;
    work_height = 388;
    scr_width = 640;
    arrange_list_x = 150;
    arrange_list_y = 64;
    arrange_visible_rows = 8;
    scr_font_height = 16;
    text_baseline = 13;
    score_task_active = 0;
    hyper_display_enabled = matrix_display_enabled = 1;
    requested_list_height = 80;
    compute_editor_layout();
    check(arrange_list_x == 150 && editor_grid_left == 16 && editor_list_right == 519);
    check(editor_list_bottom == 192 && editor_half_rows == 4);
    check(event_list_x == 4 && event_list_y == 196 && event_list_bottom == 276 && event_list_right == 624);
    check(editor_area_top == 274 && editor_grid_top == 278 && editor_grid_bottom == 372);
    const auto base = st_address(Logbase());
    check(st_address(editor_top_left_address.get()) == base + 51 * 80 + 2);
    check(st_address(editor_top_right_address.get()) == base + 51 * 80 + 64);
    check(static_cast<unsigned>(matrix_top_left_address) == base + 278 * 80 + 2);
    check(static_cast<unsigned>(matrix_bottom_address) == base + 356 * 80 + 2);
    event_mouse_y = 220;
    event_mouse_x = 3;
    check(mouse_in_list_area());
    event_mouse_x = 2;
    check(!mouse_in_list_area());
    event_mouse_x = 624;
    check(!mouse_in_list_area());
    event_mouse_x = 623;
    event_mouse_y = 281;
    check(mouse_in_list_area());
    event_mouse_y = 282;
    check(!mouse_in_list_area());
    event_mouse_x = 16;
    check(mouse_in_matrix_area());
    event_mouse_x = 519;
    check(!mouse_in_matrix_area());
    event_mouse_x = 518;
    score_task_active = 1;
    check(!mouse_in_matrix_area());
    score_task_active = 0;
    work_width = 480;
    work_height = 152;
    compute_editor_layout();
    check(arrange_visible_rows == 6 && editor_half_rows == 3 && editor_list_right == 484);
    screen_rez = 1;
    check(static_cast<unsigned>(screen_address_of(31, 70)) == base + 70 * 160 + 6);
}
void check_horizontal_note_pixels()
{
    // Use the real field formatter and Windows VDI. The end pixel is
    // inclusive. The ST caps the start at 124 and the end at 127.
    constexpr int stride = 80;
    constexpr int left = 32;
    constexpr int baseline = 64;
    std::array<unsigned char, stride * 400> expected{};
    auto *screen = static_cast<unsigned char *>(Logbase());
    screen_base = screen;
    clipping_active = 0;
    screen_rez = 2;
    text_baseline = 13;
    scr_font_height = 16;
    graphic_display_enabled = 1;
    vswr_mode(vdi_handle, 1);
    vsf_interior(vdi_handle, 1);
    vsf_color(vdi_handle, 1);
    std::memset(screen, 0, expected.size());
    save_matrix_ruler_pixels(left, baseline);
    for (int rate : {0, 1}) {
        be_write16(ldr_svc12_74_ptr.get(), static_cast<unsigned short>(rate));
        int scale = rate ? 16 : 8;
        for (int tick : {0, 7, 8, 15, 16, 144, 992, 1016, 2048}) {
            for (int duration : {1, 24, 48, 384, 2048}) {
                int first = tick / scale;
                if (first > 124)
                    first = 124;
                int last = first + duration / scale;
                if (last > 127)
                    last = 127;
                expected.fill(0);
                for (int line = baseline - 11; line <= baseline; ++line) {
                    for (int pixel = left + first; pixel <= left + last; ++pixel)
                        expected.at(line * stride + pixel / 8) |= static_cast<unsigned char>(128 >> (pixel % 8));
                }
                std::memset(screen, 0, expected.size());
                for (int line = baseline - 13; line <= baseline + 2; ++line)
                    std::memset(screen + line * stride + left / 8, 0xff, 16);
                draw_graphic_parameter(tick, duration, left, baseline);
                check(!std::memcmp(screen, expected.data(), expected.size()));
            }
        }
    }
    be_write16(ldr_svc12_74_ptr.get(), 0);
    graphic_display_enabled = 0;
}

void check_matrix_pixels()
{
    // Use the real loader, VDI screen and packed pitch mask. The one
    // column is the byte at x = 144, with time advancing down the rows.
    reset_track(2);
    constexpr int start = 7680;
    put(0, start + 16, 60, 75);
    put(1, start + 64, 60, 0);
    select_event(1);
    current_object_events = slot(0).address();
    song_header_set(0x1c, 4);
    song_header_set(0x1e, 0);
    signature_changes_enabled = bar_length_remainder = 0;
    ticks_per_bar = 768;
    be_write32(ldr_vars_fld_90_ptr.get(), 0);
    screen_rez = 2;
    clipping_active = 0;
    editor_grid_left = 144;
    editor_grid_top = 64;
    editor_grid_bottom = 112;
    matrix_ticks_per_pixel = 4;
    matrix_grid_ticks = 48;
    first_note_column = 60;
    note_column_count = 1;
    matrix_start_position = start;
    matrix_end_position = start + 192;
    matrix_cursor_line_visible = matrix_redraw_flags = 0;

    constexpr int stride = 80;
    std::array<unsigned char, stride * 400> expected{};
    auto *screen = static_cast<unsigned char *>(Logbase());
    screen_base = screen;
    std::memset(screen, 0, expected.size());
    draw_note_bar_view((long)st_address(slot(0).address()), start, 60, 1, 4, 144, 64, 600, 112, 0);
    // Six interior pitch pixels are set. The note covers the grid
    // mark on row 11. The end of the beat gets a stronger mark.
    for (int line = 4; line < 16; ++line)
        expected.at((64 + line) * stride + 18) = 0x7e;
    expected.at((64 + 23) * stride + 18) = 0x2a;
    expected.at((64 + 35) * stride + 18) = 0x2a;
    expected.at((64 + 47) * stride + 18) = 0x3e;
    check(!std::memcmp(screen, expected.data(), expected.size()));
    check(loader_pointer(var::event_cursor) == slot(1).address());
    check(slot(0).data2() == 75 && !slot(1).data2() && slot(2).ends_list());

    update_matrix_cursor_line(1, 0, start + 32, 0);
    auto overlay = expected;
    for (int pixel = 145; pixel <= 152; ++pixel)
        overlay.at(72 * stride + pixel / 8) ^= static_cast<unsigned char>(128 >> (pixel % 8));
    check(!std::memcmp(screen, overlay.data(), overlay.size()));
    update_matrix_cursor_line(0, 0, 0, 0);
    check(!std::memcmp(screen, expected.data(), expected.size()));
}

void check_arrange_playhead()
{
    // Use real VDI on a patterned page. The negative frame height
    // selects one XOR line, from x = 4 through x = 184 inclusive.
    constexpr int stride = 80;
    std::array<unsigned char, stride * 400> background{};
    for (unsigned index = 0; index < background.size(); ++index)
        background.at(index) = static_cast<unsigned char>(index * 37 + 9);
    auto *page = static_cast<unsigned char *>(Logbase());
    std::memcpy(page, background.data(), background.size());
    screen_base = page;
    screen_rez = 2;
    vsl_type(0, 1);
    arrange_area_x = 3;
    arrange_area_y = 104;
    arrange_area_width = 184;
    arrange_area_height = 208;
    arrange_origin_y = -16;
    arrange_ticks_per_pixel = 64;
    scroll_arrange_view(1, 0);
    auto check_line = [&](long tick, int row) {
        scroll_arrange_view(2, tick);
        auto expected = background;
        for (int pixel = 4; pixel <= 184; ++pixel)
            expected.at(row * stride + pixel / 8) ^= static_cast<unsigned char>(128 >> (pixel % 8));
        check(!std::memcmp(page, expected.data(), expected.size()));
    };
    check_line(7680, 104);
    check_line(10752, 152);
    check_line(0, 103);      // Clamped frame origin, line one pixel higher.
    check_line(40000, 310);
    scroll_arrange_view(0, 0);
    check(!std::memcmp(page, background.data(), background.size()));
}

void check_editor_screen_storage()
{
    // Use the startup framebuffer supplied by XBIOS, including its padding.
    static_assert(sizeof st_screen == 32768);
    auto *page = static_cast<unsigned char *>(Logbase());
    check(page == st_screen);
    std::array<unsigned char, st_page_bytes> source{};
    for (std::size_t offset = 0; offset < source.size(); ++offset)
        source.at(offset) = static_cast<unsigned char>(offset % 251);
    std::array<unsigned char, st_page_bytes> expected{};
    auto expect_copy = [&](std::size_t bytes) {
        expected.fill(0xff);
        std::memcpy(expected.data(), source.data(), bytes);
        check(!std::memcmp(page, expected.data(), expected.size()));
    };
    std::memset(page, 0xff, source.size());
    check(copy_screen_memory(source.data(), page) == 0);
    expect_copy(32396);
    check(copy_screen_longwords(8192, source.data(), page) == 0);
    expect_copy(32764);
    std::memset(page, 0xff, source.size());
    check(copy_screen_longwords(8193, source.data(), page) == 8193);
    expect_copy(0);
}

void check_editor_open_request()
{
    // Run one real playback pass with the song held for editing. A normal
    // preview would replace the countdown with the selected note's length.
    reset_track(2);
    pair_at(48);
    loader_word(var::play_disabled) = 0;
    loader_word(var::relocate_flags) = 0x100;
    loader_word(var::loader_request) = 0;
    loader_word(var::tempo_override) = 0;
    loader_word(var::preview_marker) = 0;
    loader_word(var::preview_object) = track;
    loader_word(var::preview_length) = 192;
    loader_word(var::preview_ticks) = 7;
    loader_word(var::request_preview) = 0xf0;
    play_routine();
    check(loader_word(var::request_preview) == 0 && loader_word(var::preview_marker) == -2);
    check(loader_word(var::preview_ticks) == 6);
    check(loader_pointer(var::event_cursor) == slot(0).address());
    check(loader_word(var::relocate_flags) == 0x100);
}

} // namespace

int main()
{
    bind_editor();
    check_quantize_round_trip();
    check_length_modes();
    check_overlap_and_compaction();
    check_transpose_and_missing_release();
    check_velocity_limits();
    check_signature_pair();
    check_partial_quantization();
    check_grid_scoring();
    check_length_output();
    check_track_settings();
    check_builtin_grooves();
    check_reference_groove();
    check_ghost_headers();
    check_loop_filter();
    check_channel_masks();
    check_record_count();
    check_transform_fields();
    check_transform_selection();
    check_transform_release();
    check_slot_search();
    check_seek_with_extensions();
    check_editor_search();
    check_row_search();
    check_paired_pitch_edit();
    check_packed_values();
    check_editor_pixels();
    check_editor_bounds();
    check_matrix_pixels();
    check_horizontal_note_pixels();
    check_arrange_playhead();
    check_editor_screen_storage();
    check_editor_open_request();
    return check_result("note_edit_check");
}
