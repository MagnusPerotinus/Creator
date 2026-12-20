/* Hand-computed Arrange tests. Use the actual x64 song allocator and
   cursor with packed data assembled independently of Creator's writer. */
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#include "creator.h"
#include "editor_fixture.h"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"
#include "x64_loader.hpp"

namespace {
namespace var = loader_var;
constexpr unsigned entry_size = 24;
constexpr short arrange = 3;
constexpr unsigned bar = 768;

void select_entry(unsigned char *head)
{
    set_loader_pointer(var::event_cursor, head);
    (*ldr_direct_0)();
}

void prepare_cursor(unsigned char *list)
{
    current_object_events = list;
    save_restore_filter_flags(1, 0);
    filter_special_events = filter_event_attributes = 0;
    filter_event_extensions = 1;
    edit_interrupt_state = 0;
    select_entry(list);
}

void reset_song()
{
    *editor_fixture_state() = {};
    assert(!svc_0D());
    loader_word(var::status_word) = 0;
    loader_word(var::external_sync) = 0;
    loader_word(var::run_flags) = 0;
    loader_long(var::pre_roll) = song::first_bar;
    signature_changes_enabled = bar_length_remainder = 0;
    editor_open = arrange_view_active = arrange_pattern_coupled = 0;
    event_line_state = editor_key_pending = 0;
    event_click_count = field_input_mode = 0;
    position_edit_step = 1;
    digit_edit_step = 1;
    editor_cursor_motion = 0;
    event_column = 0;
    active_main_field = 2;
    selected_pattern = 1;
    selected_track = 0;
    working_object = arrange;
    arrange_visible_rows = 3;
    arrange_cursor_row = 0;
    arrange_list_x = 20;
    arrange_list_y = 48;
    scr_font_height = 16;
    text_baseline = 13;
    song_header_set(0x1c, 4);
    song_header_set(0x1e, 0);
    song_header_set(0x324, 1);
    signature_at_position(song::first_bar);
    assert(ticks_per_bar == bar);
}

unsigned char *four_entries()
{
    reset_song();
    assert(!svc_17(arrange));
    auto *list = song::object(arrange).events().address();
    assert(!svc_21(list, list + 4 * entry_size));
    for (unsigned index = 0; index < 4; ++index) {
        auto *head = list + index * entry_size;
        unsigned column = index % 2;
        be_write32(head, ((column + 1) << 24) | 0x300000 | (song::first_bar + bar * index));
        be_write16(head + 4, static_cast<unsigned short>(((63 + index) << 9) | column));
        be_write32(head + 6, 0x80000000U | song::first_bar);
        be_write16(head + 10, 0);
        std::memcpy(head + 12, "\xf0\xe1\x74\x74\xe5\x72\xee\xba\x20\0\0\0", 12);
        be_write32(atari_mem + 0x383e6 + 4 * index, st_address(head));
    }
    prepare_cursor(list);
    assert(count_events() == 16);
    return list;
}

void check_entry_storage(bool hide_extensions)
{
    reset_song();
    edited_event_count = 0;
    add_new_pattern();
    auto *first = song::object(arrange).events().address();
    assert(current_object_events.get() == first && loader_pointer(var::event_cursor) == first);
    assert(edited_event_count == 4 && arrange_visible_rows == 12 && !arrange_cursor_row);
    assert(be_read32(first) == 0x01301e00 && (be_read16(first + 4) >> 9) == 63);
    assert(be_read32(first + 6) == 0x80001e00 && song::Event(first + entry_size).ends_list());
    assert(loader_word(var::decoded + 8) == ' ' && loader_word(var::decoded + 10) == ' ');
    delete_arrange_event();
    assert(editor_fixture_state()->alerts == 1 && count_events() == 4);
    auto *insert = first + entry_size;
    add_pattern_entry((long)st_address(insert), 384, 4, 3);
    assert(count_events() == 8 && song::Event(insert).position() == 8448);
    assert(insert[0] == 4 && (insert[5] & 15) == 3 && song::Event(insert + entry_size).ends_list());
    select_entry(insert);
    active_main_field = find_parameter_index(0x61);
    edit_arrange_transpose(-7);
    assert(song::Event(insert).data2() == 56 && song::Event(insert).channel() == 3);
    active_main_field = find_parameter_index(0x5e);
    edit_arrange_entry_offset(24);
    assert(song::Event(insert).position() == 8472 && (be_read32(insert + 6) & song::position_mask) == 7704);
    filter_event_extensions = hide_extensions;
    delete_or_move_arrange_entry(-1);
    // Previous visible record is the head or its last continuation.
    assert(edited_event_count == 4);
    assert(loader_pointer(var::event_cursor) == first + (hide_extensions ? 0 : 18));
    assert(song::Event(first + entry_size).ends_list() && loader_uword(var::relocate_flags) == 0x0b00);
}

void check_entry_removal()
{
    // The test fixture compacts with the loader but skips the live redraw.
    // Recount from the surviving records to check the stored song itself.
    for (unsigned removed = 0; removed < 4; ++removed) {
        auto *first = four_entries();
        std::array<unsigned char, 4 * entry_size + song::event_size> before{};
        std::memcpy(before.data(), first, before.size());
        auto *end = loader_pointer(var::write_pointer);
        const auto offset = removed * entry_size;
        select_entry(first + offset);
        delete_arrange_event();
        assert(!editor_fixture_state()->alerts && count_events() == 12);
        assert(loader_pointer(var::write_pointer) == end - entry_size);
        assert(!std::memcmp(first, before.data(), offset));
        assert(!std::memcmp(first + offset, before.data() + offset + entry_size,
                            before.size() - offset - entry_size));
    }
}

void check_full_song()
{
    auto *first = four_entries();
    auto *end = loader_pointer(var::write_pointer);
    auto &vars = *loader_variables();
    auto *limit = vars.mem_limit.get();
    // Exactly 24 bytes left. The loader must retain space for its end marker.
    vars.mem_limit = end + entry_size;
    const std::vector<unsigned char> original(song::base(), end + song::event_size);
    int end_address = editor_event_total;
    add_pattern_entry((long)st_address(first), 0, 7, 2);
    assert(loader_word(var::status_word) == 0x100 && editor_fixture_state()->alerts == 1);
    assert(edited_event_count == 16 && editor_event_total == end_address);
    assert(loader_pointer(var::write_pointer) == end && loader_pointer(var::event_cursor) == first);
    assert(!std::memcmp(song::base(), original.data(), original.size()));
    vars.mem_limit = limit;
}

void check_arrange_columns()
{
    auto *first = four_entries();
    find_pattern_length();
    assert(pattern_length_limit == 1536 && loader_pointer(var::event_cursor) == first);
    assert(find_arrange_offset_for_pattern(1, 9215) == 0);
    assert(find_arrange_offset_for_pattern(1, 9216) == 1536);
    clear_column_patterns();
    find_column_patterns(8448);
    assert(column_flag_a == 1 && !column_flag_b && !column_flag_c && !column_flag_d);
    find_column_patterns(8449);
    assert(column_flag_a == 1 && column_flag_b == 2);
    loader_long(var::slot_object + 33 * 4) = 48;
    assert(arrange_column_slot(2) == 33);
    loader_long(var::slot_object + 33 * 4) = 0;

    arrange_view_active = 1;
    select_entry(first);
    set_arrange_channel_masks((short)0x8081, 0x2345);
    copy_arrange_values(0);
    assert(be_read32(first + 6) == 0x83001e00U);
    for (unsigned index = 0; index < 4; ++index) {
        auto *entry = first + index * entry_size;
        assert(be_read16(entry + 10) == (index % 2 ? 0 : 0x8081));
        assert(be_read16(entry + 22) == (index % 2 ? 0 : 0x2345));
    }
    select_entry(first);
    copy_arrange_values(3);
    assert(song::Event(first + 48).data2() == 63 && song::Event(first + 24).data2() == 64);
    assert(song::Event(first + 72).data2() == 66);
    select_entry(first);
    active_main_field = find_parameter_index(0x64);
    move_arrange_entry(96);
    assert(song::Event(first + 48).position() == 9312 && song::Event(first + 72).position() == 9984);
    for (short column = 0; column < 4; ++column) {
        auto address = var::column_off + 2 * column;
        loader_word(address) = 0;
        toggle_arrange_column_mute(column, 60 + column);
        assert(loader_word(address) == 1 && loader_word(var::preview_track) == 0x4000 + column);
        assert(editor_fixture_state()->drawn == 60 + column);
        assert(object_state_test(60 + column, 1, main_page_tree.get()));
        toggle_arrange_column_mute(column, 60 + column);
        assert(!loader_word(address) && editor_fixture_state()->drawn == 60 + column);
        assert(!object_state_test(60 + column, 1, main_page_tree.get()));
    }
}

void check_locator_slots()
{
    auto *first = four_entries();
    loader_long(var::pre_roll) = 7664;
    locators_to_arrange_entry(1);
    assert(be_read32(ldr_song_position_ptr.get()) == 7680);
    assert(be_read32(song::at(0x388)) == 16 && be_read32(song::at(0x3b0)) == 1551);
    assert(header_position_get(0x388) == 0 && header_position_get(0x3b0) == 1535);
    assert(loader_pointer(var::event_cursor) == first);
    store_recall_locators(1, 8);
    assert(be_read32(song::at(0x3ac)) == 16 && be_read32(song::at(0x3d4)) == 1551);
    select_entry(first + 2 * entry_size);
    locators_to_arrange_entry(0);
    assert(header_position_get(0x388) == 1536 && header_position_get(0x3b0) == 4607);
    store_recall_locators(0, 8);
    assert(header_position_get(0x388) == 0 && header_position_get(0x3b0) == 1535);
    store_recall_locators(1, 9);
    assert(loader_word(var::status_word) == 31 && header_position_get(0x3b0) == 1535);
}

void check_column_copy()
{
    auto *list = four_entries();
    assert(!svc_17(32));
    auto *notes = song::object(32).events().address();
    assert(!svc_21(notes, notes + 12));
    be_write32(notes, 0x3c901e00);      // C4 at bar one
    be_write16(notes + 4, 0x9612);      // velocity 75, port A, channel 3
    be_write32(notes + 6, 0x3c901e30);  // release 48 ticks later
    be_write16(notes + 10, 0x0112);
    std::memcpy(song::object(32).data(22), "*Source ", 9);
    std::array<unsigned char, 4 * entry_size> before{};
    std::memcpy(before.data(), list, before.size());
    std::array<unsigned char, 12> pair{};
    std::memcpy(pair.data(), notes, pair.size());

    // Column A starts at bars 1 and 3. B is interleaved but contributes
    // nothing to the destination. The end of the range is exclusive.
    arrange_copy(0, 0, 3, 7680, 9984);
    auto copied = song::object(64).events();
    for (unsigned tick : {7680U, 9216U}) {
        assert(copied.position() == tick && copied.data1() == 60 && copied.data2() == 75);
        assert(copied.channel() == 2 && copied.status() == song::status_note_on);
        copied = copied.next();
        assert(copied.position() == tick + 48 && copied.data1() == 60 && !copied.data2());
        copied = copied.next();
    }
    assert(copied.ends_list() && !track_parameter_get(18, 64));
    assert(!std::memcmp(song::object(64).data(22), "*ArrCopy", 8));
    assert(!std::memcmp(song::object(32).events().address(), pair.data(), pair.size()));
    assert(!std::memcmp(song::object(arrange).events().address(), before.data(), before.size()));

    arrange_copy(0, 0, 4, 7680, 9216);
    auto clipped = song::object(80).events();
    assert(clipped.position() == 7680 && clipped.next().position() == 7728);
    assert(clipped.next().next().ends_list());
    editor_fixture_state()->choice = 2; // Cancel replacement of an existing pattern.
    arrange_copy(0, 0, 4, 9216, 9984);
    assert(editor_fixture_state()->alerts == 1 && song::object(80).events().position() == 7680);
}

unsigned char *prepare_grid()
{
    auto *first = four_entries();
    arrange_view_active = 1;
    arrange_area_y = 0;
    arrange_ticks_per_pixel = 24;
    arrange_redraw_state = arrange_scroll_pending = 0;
    last_arrange_redraw_tick = -1;
    last_arrange_scroll_tick = previous_drag_x = -0x1267;
    midi_panel_active = event_click_count = event_key_state = event_mouse_buttons = 0;
    be_write16(ldr_thirty_two_tracks_ptr.get(), 0);
    loader_long(var::song_position) = 7680;
    init_arrange_area();
    assert(arrange_area_x == 20 && arrange_area_y == 35 && arrange_origin_y == -285);
    assert(arrange_area_width == 184 && arrange_area_height == 208);
    return first;
}

void check_grid_bounds()
{
    auto *first = prepare_grid();
    // A starts at rows 35 and 99, B at 67 and 131. Each column has
    // 38 clickable pixels, followed by two pixels of divider.
    for (short row : {34, 35, 36, 66, 67, 98, 99, 130, 131, 242}) {
        for (short pixel = 43; pixel <= 125; ++pixel) {
            event_mouse_x = pixel;
            event_mouse_y = row;
            arrange_hit_event = nullptr;
            for_each_arrange_row(0, arrange_row_hit_test);
            unsigned char *expected = nullptr;
            if (45 <= pixel && pixel < 83 && row >= 35)
                expected = first + (row < 99 ? 0 : 48);
            if (85 <= pixel && pixel < 123 && row >= 67)
                expected = first + (row < 131 ? 24 : 72);
            assert(arrange_hit_event.get() == expected);
            assert(loader_pointer(var::event_cursor) == first);
        }
    }

    for (short paired : {0, 1}) {
        be_write16(ldr_thirty_two_tracks_ptr.get(), paired);
        for (short pixel = 0; pixel < 255; ++pixel) {
            event_mouse_x = pixel;
            int column = pixel < 85 ? 0 : pixel < 125 ? 1 : pixel < 165 ? 2 : 3;
            assert(arrange_column_at_mouse() == (paired ? column & 2 : column));
        }
    }
    event_mouse_x = 122;
    event_mouse_y = 35;
    arrange_hit_event = nullptr;
    for_each_arrange_row(0, arrange_row_hit_test);
    assert(arrange_hit_event.get() == first && arrange_drag_width == 123 && arrange_drag_height == 99);
    assert(arrange_redraw_state & 2);
    be_write16(ldr_thirty_two_tracks_ptr.get(), 0);
    assert(arrange_tick_at_mouse() == 7680);
    event_mouse_y = -286;
    assert(!arrange_tick_at_mouse());
    arrange_ticks_per_pixel = 64;
    event_mouse_y = 20000;
    assert(arrange_tick_at_mouse() == 0xfff00);
}

void check_grid_zoom()
{
    auto *first = prepare_grid();
    constexpr std::array<short, 10> scales{192, 128, 96, 64, 48, 32, 24, 16, 12, 8};
    arrange_zoom_index = 6;
    auto zoom = [&](short direction, int expected) {
        change_arrange_zoom(direction);
        assert(arrange_zoom_index == expected && arrange_ticks_per_pixel == scales.at(expected));
        assert((35 - arrange_origin_y) * arrange_ticks_per_pixel == 7680);
        assert(loader_pointer(var::event_cursor) == first);
    };
    for (int index = 5; index >= 0; --index)
        zoom(-1, index);
    zoom(-1, 0);
    for (int index = 1; index <= 9; ++index)
        zoom(1, index);
    zoom(1, 9);
    zoom(0, 9);
    arrange_view_active = 0;
    zoom(-1, 9);
}

void check_grid_navigation()
{
    auto *first = prepare_grid();
    navigate_arrange_entries(1);
    assert(loader_pointer(var::event_cursor) == first + 48);
    navigate_arrange_entries(0);
    assert(loader_pointer(var::event_cursor) == first);
    loader_long(var::song_position) = 9216;
    be_write16(ldr_svc12_24_ptr.get(), 7);
    follow_arrange_column_position();
    assert(loader_pointer(var::event_cursor) == first + 48 && be_read16(ldr_svc12_24_ptr.get()) == 7);
    simulate_arrange_view_click(1);
    assert(loader_pointer(var::event_cursor) == first + 24 && !be_read16(ldr_svc12_24_ptr.get()));

    event_mouse_x = 24;
    event_mouse_y = 65;
    event_mouse_buttons = event_key_state = 1;
    arrange_view_click();
    assert(be_read32(song::at(0x388)) == 768);
    event_mouse_y = 100;
    event_mouse_buttons = 2;
    arrange_view_click();
    assert(be_read32(song::at(0x3b0)) == 1535);
    event_key_state = 0;
    event_mouse_buttons = 2;
    be_write16(ldr_svc12_70_ptr.get(), 3);
    be_write16(ldr_svc12_72_ptr.get(), 4);
    arrange_view_click();
    assert(be_read32(ldr_song_position_ptr.get()) == 9240);
    assert(be_read16(ldr_svc12_70_ptr.get()) == 3 && be_read16(ldr_svc12_72_ptr.get()) == 4);
}

void start_gesture(short grab_x, short grab_y, short drop_x, short drop_y, short modifiers = 0)
{
    auto &ui = *editor_fixture_state();
    event_mouse_x = grab_x;
    event_mouse_y = grab_y;
    event_mouse_buttons = 1;
    ui.drag_samples = 501; // Hold through the GEM cursor-shape delay.
    ui.drag_x = drop_x;
    ui.drag_y = drop_y;
    ui.drag_modifiers = modifiers;
    arrange_view_click();
    assert(!ui.drag_samples && previous_drag_x == -0x1267);
}

void check_grid_gestures()
{
    auto *first = prepare_grid();
    start_gesture(48, 39, 130, 39);
    assert(song::Event(first).channel() == 2 && song::Event(first).position() == 7680);
    assert(song::Event(first + 48).channel() == 0 && count_events() == 16);

    first = prepare_grid();
    start_gesture(48, 39, 130, 39, 1); // Shift copies to column C.
    assert(count_events() == 20);
    assert(song::Event(first).position() == 7680 && song::Event(first + 24).position() == 7680);
    assert((1 << (first[5] & 3) | 1 << (first[29] & 3)) == 5);

    first = prepare_grid();
    start_gesture(48, 39, 48, 71, 8); // Alt moves both A entries one bar.
    assert(count_events() == 16);
    for (int index = 0; index < 4; ++index)
        assert(song::Event(first + index * entry_size).position() == (index < 2 ? 8448 : 9984));

    first = prepare_grid();
    start_gesture(79, 97, 79, 129); // Extend the first A block by one bar.
    assert(song::Event(first + entry_size).position() == 8448);
    assert(song::Event(first + 48).position() == 9984 && song::Event(first + 72).position() == 9984);
    assert((first[53] & 3) != (first[77] & 3));

    first = prepare_grid();
    std::array<unsigned char, 4 * entry_size> original{};
    std::memcpy(original.data(), first, original.size());
    start_gesture(79, 97, 79, 33); // End clamps to the original tick held in D6.
    assert(editor_fixture_state()->alerts == 1 && arrange_drag_height == 64);
    assert(!std::memcmp(original.data(), first, original.size()));

    first = prepare_grid();
    start_gesture(48, 39, 240, 39);
    assert(count_events() == 12 && !std::memcmp(original.data() + entry_size, first, 3 * entry_size));
    assert(song::Event(first + 3 * entry_size).ends_list());
}

// The overview is laid out in columns of 20. Simulate a single
// selection in each column, including the unused slot after 99.
void check_pattern_panel()
{
    auto *entries = prepare_grid();
    auto &ui = *editor_fixture_state();
    reset_editor_trees();
    assert(!svc_17(32) && !svc_17(47) && !svc_17(48) && !svc_17(63));
    main_text_y_adjustment = 110;
    track_parameter_x = 264;
    set_text_metrics();
    assert(last_track_row == 15 && track_row_y == 110 && track_row_height == 16);
    assert(text_cell_width == 13);
    entries[2 * entry_size + 5] = 2;
    dialog_initial_buttons = 1;
    for (short column = 0; column < 5; ++column) {
        ui.result = 3 + column;
        event_mouse_y = column == 4 ? 19 * 16 : 3 * 16;
        show_pattern_overview();
        short expected = column == 4 ? 99 : 4 + 20 * column;
        assert(ui.dialog == 24 && selected_pattern == expected && page_screen_flags == 5);
        assert(loader_word(var::current_pattern) == expected && loader_word(var::current_track) == 0);
        assert(be_read16(ldr_svc11_0A_ptr.get()) == (expected + 1) * 16);
        // Pattern 1 occurs in A and C and pattern 2 in B. Both own tracks.
        assert(atari_mem[0x38992 + 1] == 0x45 && atari_mem[0x38992 + 2] == 0x42);
        assert(atari_mem[0x38992 + 3] == 0 && atari_mem[0x38992 + 99] == 0);
    }
    event_key_state = 1;
    ui.result = 3;
    event_mouse_y = 0;
    show_pattern_overview();
    assert(selected_pattern == 1 && ui.operation == 30001 && page_screen_flags == 7);
    editor_open = 1;
    dialog_initial_buttons = 2;
    ui.result = 3;
    event_mouse_y = 16;
    show_pattern_overview();
    assert(selected_pattern == 2 && page_screen_flags == 5 && !ui.alerts);
    event_key_state = editor_open = 0;

    be_write16(ldr_thirty_two_tracks_ptr.get(), 1);
    set_text_metrics();
    assert(last_track_row == 31 && track_row_y == 104 && track_row_height == 8);
    assert(text_cell_width == 6);
    pattern_digit_timeout = object_refresh_pending = 0;
    loader_word(var::recording) = 1;
    enter_pattern_digit(9);
    assert(selected_pattern == 2 && !pattern_digit_timeout && !object_refresh_pending);
    loader_word(var::recording) = 0;
    enter_pattern_digit(9);
    assert(selected_pattern == 9 && pattern_digit_timeout == 120 && object_refresh_pending);
    enter_pattern_digit(9);
    assert(selected_pattern == 98 && !pattern_digit_timeout && record_track_base == 1);

    // Clearing the selected second bank must spare both ends of the first.
    selected_track = 16;
    change_pattern(1);
    assert(loader_word(var::current_track) == 16 && be_read16(ldr_svc11_0A_ptr.get()) == 48);
    ui.choice = 1;
    confirm_clear_pattern_bank();
    assert(object_has_data(48) && object_has_data(63));
    ui.choice = 2;
    confirm_clear_pattern_bank();
    assert(!object_has_data(48) && !object_has_data(63));
    assert(object_has_data(32) && object_has_data(47));
    assert(track_redraw_depth == 1 && track_redraw_request == 1);
    redraw_tracks_and_parameters();
    assert(!track_redraw_request && !track_redraw_depth && selected_track == 16);
    assert(atari_mem[0x38e96] && atari_mem[0x38e96 + 15]);
    assert(!atari_mem[0x38e96 + 16] && !atari_mem[0x38e96 + 31]);
    assert(!draw_track_row());
    unsigned fields = ui.field_count;
    atari_mem[0x38e96 + 16] = 1;
    draw_track_row();
    assert(ui.field_count > fields && !atari_mem[0x38e96 + 16]);
    fields = ui.field_count;
    draw_track_row();
    assert(ui.field_count == fields);
    be_write16(ldr_thirty_two_tracks_ptr.get(), 0);
}

void check_pattern_names()
{
    prepare_grid();
    assert(!svc_17(32) && !svc_17(7));
    unsigned char *settings = song::object(7).events().address();
    assert(!svc_21(settings, settings + 0x600));
    std::memset(settings, 0x5a, 0x600);
    auto &ui = *editor_fixture_state();
    auto *name = settings + 0x108;
    std::memcpy(name, "Intro   ", 8);
    event_click_count = 2;
    std::memcpy(ui.input_name, "Verse", 6);
    page_screen_flags = record_finish_request = 0;
    edit_pattern_name();
    assert(!std::memcmp(ui.previous_name, "Intro   ", 8));
    assert(!std::memcmp(name - 1, "ZVerse   Z", 10));
    assert(record_finish_request == 1 && page_screen_flags == 4);
    assert(ui.field_left == track_parameter_x + 12 && ui.field_top == main_text_y_adjustment - 16);

    // Header names use a nine-byte stride. Extended ports have packed
    // eight-byte names in object 7, with a second bank 128 bytes later.
    for (short port = 0; port < 6; ++port) {
        for (short channel : {1, 16}) {
            short output = port * 32 + channel;
            auto *slot = port < 4 ? song::at(100 + (port * 16 + channel) * 9)
                                  : settings + 0x4e8 + ((port - 4) * 16 + channel - 1) * 8;
            assert(output_name_address(output) == slot);
            track_parameter_set(3, 32, output);
            std::memcpy(slot - 1, "Z*DefaultZ", 10);
            std::memcpy(ui.input_name, "Keyboard", 9);
            edit_output_name();
            assert(!ui.previous_name[0] && !std::memcmp(slot - 1, "ZKeyboardZ", 10));
            assert(ui.field_left == track_parameter_x + 65 && ui.field_top == track_row_y);
        }
    }
    track_parameter_set(3, 32, 32);
    assert(output_name_address(32) == song::at(100));
    auto previous = ui.edits;
    edit_output_name();
    assert(ui.edits == previous);
}

void check_track_selection()
{
    prepare_grid();
    reset_editor_trees();
    auto &ui = *editor_fixture_state();
    assert(!svc_17(32) && !svc_17(48) && !svc_17(49) && !svc_17(63));
    be_write16(ldr_thirty_two_tracks_ptr.get(), 1);
    set_text_metrics();
    active_main_field = track_parameter_index = 0;
    page_screen_flags = 1;
    select_track_by_object(15);
    assert(selected_track == 0 && !ui.rows);
    select_track_by_object(48);
    assert(selected_pattern == 1 && selected_track == 16);
    assert(ui.previous_object == 32 && ui.next_object == 48 && ui.rows == 1);
    assert(loader_word(var::current_track) == 16 && be_read16(ldr_svc11_0A_ptr.get()) == 48);
    assert(page_screen_flags == 13 && ui.key_delay == 11 && ui.key_repeat == 6);
    redraw_track_list_rows(16);
    assert(ui.rows == 1);
    redraw_track_list_rows(64 + 16);
    assert(ui.rows == 2 && ui.previous_object == 48 && ui.next_object == 48);

    track_parameter_set(20, 49, 32);
    loader_word(var::recording) = 1;
    redraw_track_list_rows(17);
    assert(selected_track == 16 && ui.rows == 2);
    loader_word(var::recording) = 0;
    redraw_track_list_rows(17);
    assert(selected_track == 17 && ui.next_object == 49);
    redraw_track_list_rows(63);
    assert(selected_track == 31 && ui.next_object == 63);
    redraw_track_list_rows(-1);
    assert(selected_track == 0 && ui.next_object == 32);

    be_write16(ldr_thirty_two_tracks_ptr.get(), 0);
    set_text_metrics();
    select_track_by_object(49);
    assert(selected_pattern == 2 && selected_track == 1);
    assert(loader_word(var::current_pattern) == 2 && loader_word(var::current_track) == 1);
    loader_long(var::slot_object + 33 * 4) = 48;
    publish_current_track_object();
    assert(be_read16(ldr_svc11_30_ptr.get()) == 34);
    loader_long(var::slot_object + 33 * 4) = 0;
    publish_current_track_object();
    assert(be_read16(ldr_svc11_30_ptr.get()) == 69);
}

void check_track_header_and_name()
{
    prepare_grid();
    auto &ui = *editor_fixture_state();
    set_text_metrics();
    assert(edit_track_name() == song_header_get(0x400) && !ui.edits);
    assert(!svc_17(32));
    auto *header = song::object(32).data(0);
    std::memset(header, 0x55, 44);
    init_object(0, 1, 16);
    assert(header[2] == 44 && header[3] == 16 && header[4] == 10);
    assert(!std::memcmp(header + 22, "        ", 9));
    assert(header[32] == 0x9c && header[38] == 0x80 && !header[42] && header[43] == 0x55);
    std::memcpy(header + 22, "*GHOST* ", 9);
    event_click_count = 2;
    std::memcpy(ui.input_name, "Chorus", 7);
    page_screen_flags = 0;
    assert(edit_track_name() == 8);
    assert(ui.edits == 1 && !ui.previous_name[0] && page_screen_flags == 4);
    assert(ui.field_left == track_parameter_x && ui.field_top == track_row_y);
    assert(!std::memcmp(header + 22, "Chorus  ", 9));
    std::memcpy(ui.input_name, "12345678", 9);
    assert(edit_track_name() == 8);
    assert(!std::memcmp(ui.previous_name, "Chorus  ", 9));
    assert(!std::memcmp(header + 22, "12345678", 9) && !header[31]);
    char title[] = "ROLAND.SON";
    draw_track_info_line(-1, title);
    assert(!std::strcmp(ui.last_text, "   ROLAND.SON      "));
}

void check_track_parameters()
{
    prepare_grid();
    reset_editor_trees();
    auto &ui = *editor_fixture_state();
    assert(!svc_17(32) && !svc_17(48) && !svc_17(49) && !svc_17(50));
    be_write16(ldr_thirty_two_tracks_ptr.get(), 1);
    set_text_metrics();
    active_main_field = track_parameter_index = 0;
    selected_track = 16;
    auto *tree = reinterpret_cast<unsigned char *>(main_page_tree.get());
    auto spec = [tree](int index) { return st_pointer(be_read32(tree + index * 24 + 12)); };
    object_select(123, tree);
    track_parameter_set(5, 48, -3);
    edit_track_parameter(3, 1);
    assert(active_main_field == 3 && track_parameter_index == 3);
    assert(track_parameter_get(5, 48) == -3);
    assert(!object_state_test(123, 1, tree) && object_state_test(126, 1, tree));
    assert(be_read32(spec(107)) == be_read32(spec(126)));
    page_screen_flags = 1;
    event_click_count = 2;
    edit_track_parameter(3, 1);
    assert(track_parameter_get(5, 48) == -2 && page_screen_flags == 5);
    track_parameter_set(3, 48, 4);
    track_parameter_set(3, 49, 4);
    track_parameter_set(3, 50, 5);
    track_parameter_set(3, 32, 4);
    track_parameter_set(5, 32, 7);
    track_parameter_set(5, 49, 7);
    track_parameter_set(5, 50, 7);
    field_input_mode = 1;
    ui.drag_modifiers = event_key_state = 8;
    edit_track_parameter(3, 1);
    assert(track_parameter_get(5, 48) == -1 && track_parameter_get(5, 49) == -1);
    assert(track_parameter_get(5, 50) == 7 && track_parameter_get(5, 32) == 7);
    ui.drag_modifiers = event_key_state = 1;
    edit_track_parameter(3, 2);
    assert(track_parameter_get(5, 50) == 1 && track_parameter_get(5, 32) == 7);
    field_input_mode = ui.drag_modifiers = event_key_state = 0;
    edit_track_parameter(7, 0);
    track_parameter_set(16, 48, -10);
    edit_track_parameter(7, 2);
    assert(track_parameter_get(16, 48) == -8 && be_read16(ldr_svc12_28_ptr.get()) == 1);
    edit_track_parameter(-1, 0);
    record_track_base = 3;
    edit_track_parameter(0, 1);
    assert(track_parameter_get(3, 48) == 5 && be_read16(ldr_svc11_32_ptr.get()) == 3);
    assert(!be_read16(ldr_svc12_28_ptr.get()));
    edit_track_parameter(12, 0);
    assert(active_main_field == 10);
    edit_track_parameter(10, 1);
    assert(!track_parameter_get(20, 48)); // a populated track cannot become a ghost
    selected_track = 1;
    assert(!object_has_data(33));
    edit_track_parameter(10, 1);
    assert(object_has_data(33) && track_parameter_get(20, 33) == 32);
    edit_track_parameter(10, -1);
    assert(!object_has_data(33) && object_has_data(2));
    be_write16(ldr_thirty_two_tracks_ptr.get(), 0);
}

void prepare_song_controls()
{
    reset_song();
    reset_editor_trees();
    // Give the three transport option words their own settings record.
    assert(!svc_17(7));
    auto *options = song::object(7).events().address();
    assert(!svc_21(options, options + 12));
    std::memset(options, 0, 12);
    event_key_state = event_mouse_buttons = field_input_mode = event_click_count = 0;
    screen_update_request = screen_record_enabled = midi_panel_active = 0;
    display_delay_ms = display_position_ms = 0;
    track_parameter_index = 0;
    loader_word(var::recording) = 0;
    be_write32(ldr_song_position_ptr.get(), 7680);
    be_write16(ldr_sync_mode_ptr.get(), 0);
}

void check_song_positions()
{
    prepare_song_controls();
    auto &ui = *editor_fixture_state();
    assert(find_parameter_index(0x20) == 24 && find_parameter_index(0x1c) == 23);
    assert(find_parameter_index(0x7b) == 0 && find_parameter_index(0x26) == 29);
    assert(find_parameter_index(-1) == -1);
    edit_field_by_index(-1, 0);
    assert(active_main_field == 29);
    edit_field_by_index(30, 0);
    assert(active_main_field == 0);
    main_page_field_click(999, 1);
    assert(active_main_field == 0);

    // An initial click selects this field. Further edits start at the
    // pending tick even though the playhead has not yet been relocated.
    event_click_count = 2;
    be_write32(ldr_song_position_ptr.get(), 7711);
    main_page_field_click(0x20, 24);
    assert(active_main_field == 24 && event_click_count == 1 && !screen_update_request);
    edit_field_by_index(24, 24);
    assert(screen_update_request == 1 && requested_song_position == 7728);
    assert(be_read32(song::at(0x384)) == 7728 && be_read32(ldr_song_position_ptr.get()) == 7711);
    edit_field_by_index(24, 24);
    assert(requested_song_position == 7752 && ui.object == 0x1c);
    requested_song_position = 7649;
    edit_field_by_index(24, -24);
    assert(requested_song_position == 7632 && be_read32(song::at(0x384)) == 7632);

    set_song_position(7711);
    assert(!ui.locate_commands && requested_song_position == 7632);
    set_song_position(-1);
    assert(requested_song_position == -1 && !be_read32(ldr_song_position_ptr.get()));
    set_song_position(0x100000);
    assert(requested_song_position == 0x100000 && be_read32(ldr_song_position_ptr.get()) == 0xffff0);
    assert(ui.locate_commands == 2 && be_read16(ldr_svc12_0A_ptr.get()) == 0x300);

    be_write16(ldr_sync_mode_ptr.get(), 0x20);
    be_write32(ldr_sync_position_ptr.get(), 5000);
    sync_reference_value = 1100;
    display_bar_offset = -2;
    ticks_per_bar = 768;
    draw_position_fields();
    assert(ui.last_format == 0x32 && ui.last_number == 3900 && !drawing_position_fields);
    assert(be_read32(ldr_vars_fld_DC_ptr.get()) == 6144);
    display_bar_offset = 0;
}

void check_song_tempo()
{
    prepare_song_controls();
    auto &ui = *editor_fixture_state();
    be_write32(song::at(0x3f0), 249999);
    assert(!set_tempo_from_header() && be_read32(song::at(0x3f0)) == 1200000);
    assert(tempo_field_value == 12000 && be_read16(ldr_tempo_ptr.get()) == 12000);
    be_write32(song::at(0x3f0), 250037);
    assert(set_tempo_from_header() == 37 && tempo_field_value == 2500);
    set_tempo_value(1234567);
    assert(be_read16(ldr_tempo_ptr.get()) == 12345 && be_read16(ldr_tempo_override_ptr.get()) == 12345);
    assert(be_read16(ldr_svc11_58_ptr.get()) == 67 && !ui.tempo_records);
    active_main_field = 19;
    edit_song_field(19, 100);
    assert(be_read32(song::at(0x3f0)) == 250137 && tempo_field_value == 2501);
    loader_word(var::external_sync) = 1;
    screen_record_enabled = 1;
    digit_edit_step = 100;
    edit_song_field(19, 1);
    assert(be_read32(song::at(0x3f0)) == 250200 && ui.tempo_records == 1);

    // Recording or following an external clock locks the pattern field.
    be_write16(ldr_svc12_24_ptr.get(), 0);
    active_main_field = 25;
    edit_song_field(25, 1);
    loader_word(var::external_sync) = 0;
    loader_word(var::recording) = 1;
    edit_song_field(25, 1);
    assert(selected_pattern == 1 && !be_read16(ldr_svc12_24_ptr.get()));
    loader_word(var::recording) = screen_record_enabled = 0;
    edit_song_field(25, 1);
    assert(selected_pattern == 2 && be_read16(ldr_svc12_24_ptr.get()) == 1);
    assert(object_refresh_pending && ui.key_delay == 11 && ui.key_repeat == 6);

    active_main_field = 18;
    song_header_set(0x325, sequencer_init_mode);
    edit_song_field(18, 1);
    assert(saved_sync_mode == -1 && *song::at(0x325) == 0xff && ui.sync_changes == 1);
    select_internal_sync();
    assert(!*song::at(0x325));
    restore_sync_mode();
    assert(*song::at(0x325) == 0xff && ui.tempo_updates == 3);
}

void check_song_transport()
{
    prepare_song_controls();
    auto &ui = *editor_fixture_state();
    auto *options = song::object(7).events().address();
    be_write16(options, 0x41);
    be_write16(options + 4, 0x82);
    be_write16(options + 8, 0x13);
    be_write16(options + 2, 0x5555);
    *song::at(0x327) = *song::at(0x328) = 1;
    *song::at(0x329) = 3;
    be_write16(song::at(0x20), 3);
    be_write32(song::at(0x388), 120);
    be_write32(song::at(0x3b0), 887);
    loader_long(var::pre_roll) = 7560;
    apply_song_transport_settings();
    assert(be_read16(ldr_cycle_flags_ptr.get()) == 3 && be_read16(ldr_svc11_38_ptr.get()) == 3);
    assert(be_read16(options) == 0x40 && be_read16(options + 2) == 0x5555 && be_read16(options + 4) == 0x83);
    assert(be_read16(ldr_svc12_32_ptr.get()) == 0x40 && be_read16(ldr_svc12_9C_ptr.get()) == 0x83);
    assert(be_read16(ldr_svc12_9E_ptr.get()) == 0x13 && be_read16(ldr_click_ticks_ptr.get()) == 192);
    assert(matrix_grid_ticks == 64 && be_read32(song::at(0x384)) == 7680);
    assert(*song::at(0x326) == 1 && ui.transport == 1);
    midi_panel_active = 1;
    active_main_field = 27;
    edit_song_field(27, 24);
    assert(be_read32(ldr_vars_fld_24_ptr.get()) == 120 && be_read32(ldr_vars_fld_28_ptr.get()) == 911);
    assert(header_position_get(0x3b0) == 791 && be_read16(ldr_svc11_38_ptr.get()) == 255);
    midi_panel_active = 0;

    *song::at(0x32a) = 0;
    assert(!update_play_click_state() && !be_read16(ldr_click_on_ptr.get()));
    loader_word(var::recording) = 1;
    assert(!update_play_click_state() && be_read16(ldr_click_on_ptr.get()) == 1);
    loader_word(var::recording) = 0;
    loader_word(var::external_sync) = 2;
    assert(update_play_click_state() == 2 && be_read16(ldr_click_on_ptr.get()) == 1);
    auto *display = static_cast<unsigned char *>(ldr_svc12_36_ptr.get());
    be_write16(display + 6, 1);
    track_parameter_set(3, 1, 2);
    update_transport_display_state();
    assert(transport_display_state == 1 && be_read16(ldr_svc12_38_ptr.get()) == 1);
    *song::at(0x328) = 0;
    update_transport_display_state();
    assert(!transport_display_state && !be_read16(ldr_svc12_38_ptr.get()) && ui.menu_updates == 2);
    loader_word(var::external_sync) = 0;

    // The test service captures the insert request. Supply the new
    // decoded signature that the subsequent display refresh reads.
    signature_numerator = 3;
    active_main_field = 21;
    edit_song_field(21, -1);
    assert(ui.signature_changes == 1 && ui.signature_tick == 7680 && ui.beats == 3 && !ui.unit);
    assert(be_read16(song::at(0x22)) == 576 && record_finish_request == 1);
    signature_denominator_index = 2;
    active_main_field = 22;
    edit_song_field(22, 1);
    assert(ui.signature_changes == 2 && ui.unit == 2 && be_read16(song::at(0x22)) == 288);
    assert(be_read16(ldr_click_ticks_ptr.get()) == 96);
}

void prepare_field_controls()
{
    prepare_song_controls();
    page_wait_mode = modal_field_input = field_drag_enabled = 0;
    field_value_changed = panel_output_state = 0;
    event_mouse_x = 32;
}

void check_field_storage()
{
    prepare_field_controls();
    std::array<unsigned char, 28> table{};
    std::array<unsigned char, 64> page{};
    auto *field = table.data() + 14;
    auto *row = page.data() + 8;
    field_page_table = static_cast<int>(st_address(table.data()));
    field_page_data = static_cast<int>(st_address(page.data()));
    field_selection_bytes = static_cast<int>(st_address(page.data() + 32));
    page_field_data_offset = -1;
    page_has_change_hook = 0;
    const auto store = [&](long value) {
        write_field_value(static_cast<long>(st_address(field)), static_cast<long>(st_address(row)),
                          static_cast<short>(static_cast<uint32_t>(value) >> 16), static_cast<short>(value), 77, 1);
    };
    be_write16(field + 2, 3);
    be_write16(field + 6, 3);
    be_write16(field + 8, 4);
    be_write16(field + 12, 0x41);
    page[2] = 0xf9;
    row[2] = 0xe7;
    assert(read_page_field_word(1) == 2 && read_field_value(field, row) == 1);
    store(3);
    assert(row[2] == 0xef && _previous_field_value == 1 && page[2] == 0xf9);

    // Repeated fields track the row. A positive item uses a fixed selection.
    be_write16(field + 2, static_cast<uint16_t>(-1));
    be_write16(field, static_cast<uint16_t>(-5));
    page[33] = 0xf1;
    page[41] = 0x82;
    store(2);
    assert(page[33] == 0xf1 && page[41] == 0x8a);
    be_write16(field, 5);
    store(1);
    assert(page[33] == 0xf5 && page[41] == 0x8a);
    be_write16(field + 4, static_cast<uint16_t>(-99));
    assert(read_page_field_word(1) == -11);
    be_write16(field + 4, 0);
    be_write16(field + 6, 1);
    be_write16(field + 8, 0x8000);
    be_write16(field + 12, 0);
    page[34] = 0x36;
    assert(read_page_field_word(1) == 1);
    store(0);
    assert(be_read16(page.data() + 33) == 0x7536 && read_page_field_word(1) == 0);

    // A long is scaled on write. The callback sees the unscaled argument,
    // the previous long and the address of the already updated storage.
    be_write16(field + 8, 3);
    be_write16(field + 12, 2);
    be_write32(page.data() + 33, 123456);
    hook_138170 = +[](long value, short index, void *descriptor, void *data, long context) {
        assert(index == 1 && context == 77 && value == -70001);
        assert(st_address(descriptor) == static_cast<uint32_t>(field_page_table) + 14);
        assert(st_address(data) == static_cast<uint32_t>(field_selection_bytes) + 1);
        assert(_previous_field_value == 123456 && static_cast<long>(be_read32(data)) == -210003);
        ++editor_fixture_state()->edits;
    };
    page_has_change_hook = 1;
    store(-70001);
    be_write16(field + 12, 3);
    store(456);
    assert(editor_fixture_state()->edits == 1 && read_page_field_word(1) == 0);
    assert(static_cast<long>(be_read32(page.data() + 33)) == -210003);
    page_has_change_hook = 0;
    hook_138170 = nullptr;
    field_page_table = field_page_data = field_selection_bytes = 0;
    page_field_data_offset = 0;

    max_field_draw_width = 40;
    be_write16(field + 4, static_cast<uint16_t>(-4));
    be_write16(field + 6, 12);
    compute_field_drawing_bounds(53, 48, field);
    assert(field_draw_width == 40 && field_center_offset == 6 && field_draw_format == -4);
    assert(field_draw_height == 32 && field_draw_inset == 256);
    be_write16(field + 10, 0x4001);
    compute_field_drawing_bounds(20, 42, field);
    assert(field_draw_width == 20 && !field_center_offset && field_draw_height == 32);
    be_write16(field + 10, 0x29);
    compute_field_drawing_bounds(20, 42, field);
    assert(field_draw_height == 42 && field_draw_inset == 336);
    be_write16(field + 4, 12);
    compute_field_drawing_bounds(20, 42, field);
    assert(!field_draw_inset);
}

void check_page_selection()
{
    prepare_field_controls();
    auto &ui = *editor_fixture_state();
    auto *tree = field_page_tree.get();
    std::array<unsigned char, 8 * 14> table{};
    std::array<unsigned char, 64> data{};
    std::array<be<short>, 7> output{};
    auto field = [&](int index, int item, int offset, int first, int second, int size, int format, int kind) {
        auto *record = table.data() + index * 14;
        for (int value : {item, offset, first, second, size, format, kind}) {
            be_write16(record, static_cast<uint16_t>(value));
            record += 2;
        }
    };
    auto object = [&](int item, int left, int top, int width, int height) {
        tree[item].ob_x = static_cast<short>(left);
        tree[item].ob_y = static_cast<short>(top);
        tree[item].ob_width = static_cast<short>(width);
        tree[item].ob_height = static_cast<short>(height);
    };
    field_page_table = static_cast<int>(st_address(table.data()));
    field_page_data = static_cast<int>(st_address(data.data()));
    field_page_count = 7;
    field_horizontal_inset = 1;
    field_vertical_inset = 2;
    max_field_draw_width = 48;
    page_has_key_hook = page_has_change_hook = page_has_value_hook = 0;
    page_field_data_offset = dialog_page_option = 0;
    modal_field_input = 1;
    object(1, 24, 50, 40, 20);
    object(2, 100, 50, 40, 20);
    object(3, 24, 80, 48, 20);
    object(4, 160, 50, 30, 80);
    object(5, 216, 80, 50, 20);
    object(6, 0, 0, 50, 20);
    object(7, 220, 80, 36, 20);
    field(0, 1, 0, 0, 99, 1, 1, 1);
    field(1, 2, 1, 0, 99, 1, 1, 1);
    field(2, 3, 0, 3, 1, 8, 0, 3);
    field(3, -2, 8, 32, 126, 1, 0x101a, 1);
    field(4, 4, 0, 5, 2, 16, 0, 4);
    field(5, -4, 24, 0, 255, 1, 0x1001, 1);
    field(6, 5, 40, 7, 1, 6, 0, 5);
    field(7, 7, 0, 0, 31, 1, 1, 1);
    const auto address = [&](int index) { return static_cast<long>(st_address(&output[index])); };
    auto invoke = [&](auto handler) {
        return handler(field_page_count, tree, table.data(), static_cast<long>(st_address(data.data())),
                       address(0), address(1), address(2), address(3), address(4), address(5), address(6));
    };
    auto key = [&](short code, short scan) {
        field_input_mode = 0;
        page_key_code = code;
        key_scan_word = scan;
        return invoke(field_page_key);
    };
    auto click = [&](short item, short left, short top) {
        ui.hit = item;
        field_input_mode = event_mouse_buttons = 1;
        event_mouse_x = left;
        event_mouse_y = top;
        short result = invoke(field_page_click);
        event_mouse_buttons = 0;
        return result;
    };

    // The seven output words are object, descriptor, x, baseline, width, height and byte offset.
    data[0] = 4;
    hook_138178 = +[](long value) { editor_fixture_state()->last_tick = value; };
    page_has_value_hook = 1;
    assert(click(1, 28, 52) == 0 && data[0] == 5 && ui.last_tick == 5);
    assert(output[0] == 1 && output[1] == 0 && output[2] == 24 && output[3] == 63);
    assert(output[4] == 40 && output[5] == 20 && !output[6]);
    pattern_digit_timeout = 0;
    assert(key('3', 0) == 0x1267 && key('7', 0) == 0x1267);
    assert(data[0] == 37 && !pattern_digit_timeout && ui.last_tick == 37);
    event_key_state = 1;
    assert(key('-', 0) == 0x1267 && data[0] == 27);
    assert(key(13, 0) == -97);
    event_key_state = 0;
    assert(key(13, 0) == -99 && key(0, 0x4b00) == 1);
    data[1] = 42;
    assert(key(0, 0x4d00) == 0 && output[0] == 2 && ui.last_tick == 42);
    page_has_value_hook = 0;
    hook_138178 = nullptr;
    assert(key(0, 0x4b00) == 0 && output[0] == 1);
    tree[2].ob_flags = 0x80;
    assert(key(0, 0x4d00) == 0 && output[0] == 4 && output[1] == 5);

    assert(click(4, 170, 88) == 0 && output[3] == 95 && output[5] == 14 && output[6] == 4);
    assert(data[28] == 1);
    assert(key(0, 0x5000) == 0 && output[3] == 111 && output[6] == 6);

    std::memcpy(data.data() + 8, "ABCDEF", 6);
    auto text = [&](const char *expected) { return !std::memcmp(data.data() + 8, expected, 6); };
    assert(click(3, 71, 82) == 0 && output[2] == 64 && output[6] == 5);
    assert(click(3, 41, 82) == 0 && output[2] == 40 && output[4] == 7 && output[6] == 2);
    assert(key(0, 0x5200) == 0 && text("AB CDE"));
    assert(key('Z', 0) == 0 && text("ABZCDE") && output[6] == 3);
    assert(key(0, 0x0e00) == 0 && text("ABCDE ") && output[6] == 2);
    assert(key(0, 0x5300) == 0 && text("ABDE  "));
    assert(key(0, 0x0100) == 0 && text("      ") && output[2] == 24);

    ui.child_hit = 7;
    tree[6].ob_flags = 0x80;
    assert(click(5, 220, 84) == 0);
    assert(tree[6].ob_x == 216 && tree[6].ob_y == 80 && (tree[6].ob_flags & 0x80));
    assert(output[0] == 7 && output[1] == 7 && page_field_data_offset == 40 && data[40] == 1);
    assert(click(0, 10, 10) == -1 && click(9, 20, 20) == 9);
    modal_field_input = page_field_data_offset = field_input_mode = 0;
    field_page_table = field_page_data = 0;
}

void check_page_loop()
{
    prepare_field_controls();
    auto &ui = *editor_fixture_state();
    auto *tree = field_page_tree.get();
    std::array<unsigned char, 14> table{};
    std::array<unsigned char, 2> data{31, 0};
    int word = 0;
    for (int value : {1, 0, 0, 99, 1, 1, 1})
        be_write16(table.data() + 2 * word++, static_cast<uint16_t>(value));
    tree[1].ob_width = 32;
    tree[1].ob_height = 18;
    modal_field_input = 1;
    page_has_change_hook = page_has_value_hook = page_has_click_hook = page_has_key_hook = 0;
    page_has_wait_hook = page_has_text_hook = page_has_layout_hook = page_has_aux_hook = 0;
    page_has_refresh_hook = 1;
    hook_13817c = +[]() -> short { return editor_fixture_state()->result; };
    for (short command : {-100, -101, -102}) {
        ui = {};
        ui.result = command;
        ui.events[0] = {32, 0, 0, 0};
        ui.events[1] = {1, 0x1c0d, (short)(command == -101), 0};
        ui.event_count = 2;
        short exit = run_field_page(0, 1, tree, table.data(), (long)st_address(data.data()));
        assert(exit == (command == -101 ? -97 : -99));
        assert(ui.interval_starts == 2 && ui.interval_ends == 3 && ui.forwarded == 2);
        assert(ui.field_count == 2 && ui.last_number == data[0]);
    }
    ui = {};
    ui.events[0] = {2, 0, 0, 0};
    ui.events[1] = {0x33, 0x1e41, 0, 10};
    ui.event_count = 2;
    desktop_application_index = 0;
    be_write16(ldr_svc12_2E_ptr.get(), 0);
    wait_page_event();
    assert(field_input_mode == 2 && page_key_code == 'a' && key_scan_word == 0x1e00);
    assert(be_read16(ldr_svc12_2E_ptr.get()) == 8);
    ui = {};
    ui.events[0] = {32, 0, 0, 0};
    ui.event_count = 1;
    ui.drag_samples = 1;
    page_mouse_state = 0;
    mouse_repeat_counter = 30;
    page_event_start = _st_ticks_200hz.get();
    double_click_ticks = 5;
    wait_page_event();
    assert(field_input_mode == 1 && event_click_count == 2 && page_mouse_state == 30);
    poll_until_mouse_released();
    assert(!event_mouse_buttons);
    hook_13817c = nullptr;
    saved_refresh_hook = nullptr;
    field_page_table = field_page_data = 0;
    saved_page_table = nullptr;
    saved_page_data = 0;
    modal_field_input = page_has_refresh_hook = page_mouse_state = field_input_mode = 0;
    be_write16(ldr_svc12_2E_ptr.get(), 0);
}

short nested_page()
{
    auto *tree = field_page_tree.get();
    auto table = field_page_table.get();
    auto data = field_page_data.get();
    std::array<unsigned char, 76> parent{};
    // run_dialog_on_screen copies this range, then overwrites words 11
    // and 12 with the current field and cell before entering the child.
    copy_page_state(&saved_page_tree, parent.data());
    be_write16(parent.data() + 22, selected_page_object.get());
    be_write16(parent.data() + 24, page_field_index.get());
    assert(selected_page_object == 1);
    reset_dialog_options();
    assert(!page_has_change_hook && !page_has_text_hook && !page_has_value_hook);
    assert(!page_has_refresh_hook && !page_has_click_hook && !page_has_key_hook);
    assert(!page_has_aux_hook && !page_has_wait_hook && !page_has_layout_hook);
    hook_138170 = nullptr;
    hook_138174 = nullptr;
    hook_138178 = nullptr;
    hook_13817c = nullptr;
    hook_138180 = nullptr;
    hook_138184 = nullptr;
    hook_13818c = nullptr;
    hook_138190 = nullptr;
    hook_138194 = nullptr;
    field_selection_bytes = 0;
    std::array<unsigned char, 2> child_data{73, 0};
    std::array<unsigned char, 14> child_table{};
    std::memcpy(child_table.data(), st_pointer((uint32_t)table), child_table.size());
    auto *child_tree = main_page_tree.get();
    child_tree[1].ob_width = 28;
    child_tree[1].ob_height = 18;
    assert(run_field_page(0, 1, child_tree, child_table.data(), (long)st_address(child_data.data())) == -99);
    assert(field_page_tree.get() == child_tree && field_page_count == 1 && selected_page_object == 0);
    assert(!saved_refresh_hook.get() && !saved_input_hook.get());
    copy_page_state(parent.data(), &saved_page_tree);
    restore_page_state();
    assert(field_page_tree.get() == tree && field_page_table == table && field_page_data == data);
    assert(field_page_count == 2 && selected_page_object == 1 && page_field_index == 0);
    return 0;
}

void check_nested_page()
{
    prepare_field_controls();
    auto &ui = *editor_fixture_state();
    ui = {};
    auto *tree = field_page_tree.get();
    std::array<unsigned char, 28> table{};
    std::array<unsigned char, 4> data{31, 47, 0, 0};
    int word = 0;
    for (int item : {1, 2}) {
        for (int value : {item, item - 1, 0, 99, 1, 1, 1})
            be_write16(table.data() + 2 * word++, static_cast<uint16_t>(value));
        tree[item].ob_width = 40;
        tree[item].ob_height = 18;
        tree[item].ob_x = (short)(48 * item);
    }
    reset_dialog_options();
    dialog_page_option = 7;
    field_selection_bytes = (int)st_address(data.data() + 2);
    page_has_change_hook = page_has_text_hook = page_has_value_hook = 1;
    page_has_refresh_hook = page_has_click_hook = page_has_key_hook = 1;
    page_has_wait_hook = page_has_layout_hook = 1;
    hook_138170 = +[](long, short, void *, void *, long) {};
    hook_138174 = +[](int, int) -> short { return 11; };
    hook_138178 = +[](long value) { editor_fixture_state()->last_tick = value; };
    hook_13817c = nested_page;
    hook_138180 = +[](short item) -> short { return item; };
    hook_138184 = +[]() -> short { return 12; };
    hook_13818c = +[]() -> short { return 13; };
    hook_138190 = +[]() { ++editor_fixture_state()->layout_calls; };
    hook_138194 = +[]() -> short { return 14; };
    // A disabled hook with a stale address must be omitted on restore.
    be_write32(&hook_138188, be_read32(&hook_138194));
    ui.events[0] = {32, 0, 0, 0};
    ui.events[1] = {1, 0x1c0d, 0, 0};
    ui.events[2] = {1, 0x1c0d, 1, 0};
    ui.event_count = 3;
    assert(run_field_page(1, 2, tree, table.data(), (long)st_address(data.data())) == -97);
    assert(ui.event_next == 3 && ui.layout_calls == 1 && ui.last_tick == 47);
    assert(dialog_page_option == 7 && field_selection_bytes == (int)st_address(data.data() + 2));
    assert(page_has_change_hook && page_has_text_hook && page_has_value_hook);
    assert(page_has_refresh_hook && page_has_click_hook && page_has_key_hook);
    assert(!page_has_aux_hook && !hook_138188.get() && page_has_wait_hook && page_has_layout_hook);
    assert(hook_138170.get() && hook_138174.get()(0, 0) == 11 && hook_138178.get());
    assert(hook_13817c.get() == nested_page && hook_138180.get()(6) == 6);
    assert(hook_138184.get()() == 12 && hook_13818c.get()() == 13 && hook_138194.get()() == 14);
    redraw_page_preserving_field(0);
    assert(selected_page_object == 1 && ui.last_number == 47);
    reset_dialog_options();
    field_page_table = field_page_data = field_selection_bytes = 0;
    saved_page_table = nullptr;
    saved_page_data = saved_selection_bytes = 0;
    hook_138194 = nullptr;
    saved_input_hook = nullptr;
    field_page_count = field_input_mode = 0;
}

void check_time_output()
{
    prepare_field_controls();
    std::array<be<short>, 5> words{};
    auto *out = words.data();
    long third = (long)st_address(out + 2), fourth = (long)st_address(out + 3);
    ticks_per_bar = 768;
    signature_denominator_index = 0;
    matrix_grid_ticks = 48;
    split_ticks_into_bar_fields(-1, out, out + 1, third, fourth);
    assert(out[0] == -1 && out[1] == 3 && out[2] == 3 && out[3] == 47 && ticks_into_bar == 767);
    split_ticks_into_bar_fields(768, out, out + 1, third, fourth);
    assert(out[0] == 1 && !out[1] && !out[2] && !out[3] && !ticks_into_bar);
    be_write16(ldr_svc12_74_ptr.get(), 0);
    assert(scale_ticks_by_tempo(-384, 12000, out, out + 1, third, fourth) == 1);
    assert(!out[0] && !out[1] && out[2] == 1 && !out[3]);
    be_write16(ldr_svc12_74_ptr.get(), 1);
    assert(!scale_ticks_by_tempo(384, 12000, out, out + 1, third, fourth));
    assert(!out[0] && !out[1] && !out[2] && out[3] == 500);
    be_write16(ldr_svc12_74_ptr.get(), 0);
    for (short mode : {0, 1, 3}) {
        short fps = mode == 0 ? 24 : mode == 1 ? 25 : 30;
        be_write16(ldr_svc12_82_ptr.get(), mode);
        decode_smpte_position((3723L * fps + 4) * 80 + 79, out);
        assert(out[0] == 1 && out[1] == 2 && out[2] == 3 && out[3] == 4 && out[4] == 79);
    }
    be_write16(ldr_svc12_82_ptr.get(), 2);
    decode_smpte_position(1800L * 80, out);
    assert(!out[0] && out[1] == 1 && !out[2] && out[3] == 2 && !out[4]);
    be_write16(ldr_svc12_82_ptr.get(), 0);
}

void check_keyboard_controls()
{
    prepare_song_controls();
    auto &ui = *editor_fixture_state();
    ui = {};
    menu_commands_enabled = 1;
    page_key_code = 0;
    event_key_state = 0;
    key_scan_word = 0x6200;
    be_write16(ldr_svc12_2E_ptr.get(), 0);
    __real_key_command();
    assert(be_read16(ldr_svc12_2E_ptr.get()) == 4);
    page_key_code = 'W';
    key_scan_word = 0;
    __real_key_command();
    assert(event_mouse_buttons == 2 && event_key_state == 1 && ui.setting == 0x2f);
    page_key_code = 13;
    be_write16(ldr_svc12.get(), 2);
    __real_key_command();
    assert(be_read16(ldr_svc12.get()) == 3 && ui.setting == 0x35);
    be_write16(ldr_svc12.get(), 0);
    edit_interrupt_state = 1;
    timer_tick_counter = 32767;
    event_key_state = 4;
    ui.drag_button = 1;
    timer_tick();
    assert(!edit_interrupt_state && timer_tick_counter == -32768 && !ui.screens && ui.keys == 1);
    menu_commands_enabled = 0;
    timer_tick();
    assert(ui.screens == 1 && ui.keys == 1);
    menu_commands_enabled = 1;
    event_key_state = event_mouse_buttons = 0;
}

void check_main_buttons()
{
    prepare_song_controls();
    auto &ui = *editor_fixture_state();
    ui = {};
    for (short button : {0x73, 0x76, 0x6f}) {
        for (short mouse : {1, 2}) {
            event_mouse_buttons = mouse;
            __real_main_button_command(button);
            assert(ui.dialog == (button == 0x73 ? 0 : button == 0x76 ? 2 : 4) + mouse);
        }
    }
    __real_main_button_command(0x86);
    assert(page_key_code == 'm' && key_scan_word == 0x3200 && ui.keys == 1);
    __real_main_button_command(0x4b);
    assert(page_key_code == 'k' && key_scan_word == 0 && ui.keys == 2);

    selected_pattern = 1;
    selected_track = 3;
    loader_word(var::recording) = 1;
    be_write16(ldr_punched_in_ptr.get(), 0);
    __real_main_button_command(0x2a);
    assert(be_read16(ldr_punched_in_ptr.get()) == 1);
    __real_main_button_command(0x2a);
    assert(be_read16(ldr_punched_in_ptr.get()) == 0);
    be_write16(ldr_svc12_38_ptr.get(), 1);
    be_write16(ldr_svc12_30_ptr.get(), 0);
    __real_main_button_command(0x2c);
    assert(be_read16(ldr_svc12_30_ptr.get()) == 15);
    loader_word(var::recording) = 0;
    be_write16(ldr_svc12_38_ptr.get(), 0);
}

void check_byte_code()
{
    prepare_field_controls();
    auto *state = song::base() + 0x5000;
    interpreter_state = state;
    for (int i = 0; i < 10; ++i)
        be_write32(state + i * 4, st_address(state + 0x40 + i * 4));
    be_write32(state + 0x28, st_address(state + 0x80));
    be_write32(state + 0x2c, st_address(state + 0x100));
    const unsigned char code[] = {
        0xcf, 0, 1, 7, 0, 0x10, 0, 1, 7, 1, 0xbd, 0, 32, 2, 0xec, 1, 63, 3,
        0x04, 6, 0x06, 31, 0, 0x09, 32, 1, 0x02, 4, 0x44, 0, 1, 2, 128, 159, 0x40
    };
    std::memcpy(state + 0x100, code, sizeof code);
    for (unsigned i = 0; i < 256; ++i) {
        uint32_t first = i * 0x8ac36517u;
        uint32_t second = i * 0xecd55483u;
        be_write32(state + 0x40, first);
        be_write32(state + 0x44, second);
        __real_interpret_byte_code();
        assert(be_read32(state + 0x54) == first + second + 7);
        assert(be_read32(state + 0x58) == first + second + 7);
        assert(be_read32(state + 0x5c) == (first >> 31 ? UINT32_MAX : 0));
        assert(be_read32(state + 0x60) == 0);
        bool paired = (first >> 31) && !(second & 1);
        assert(be_read32(state + 0x64) == (paired ? 0x80000001u : 0u));
    }
    unsigned char label[511], original[256], encoded[511];
    for (int i = 0; i < 255; ++i)
        label[i] = original[i] = (unsigned char)(i + 1);
    label[255] = original[255] = 0;
    encode_text_codes(original, encoded);
    encode_text_codes(label, label);
    unsigned count = 0;
    for (int i = 0; i < 255; ++i) {
        unsigned char value = original[i];
        if (value & 0x80)
            value = (unsigned char)encode_event_character(value);
        if (value & 0x80) {
            assert(label[count] == 10 && encoded[count] == 10);
            ++count;
        }
        assert(label[count] == (value & 0x7f) && encoded[count] == label[count]);
        ++count;
    }
    assert(label[count] == 0 && encoded[count] == 0);
}

void check_text_pixels()
{
    prepare_field_controls();
    auto *screen = test_screen();
    auto *font = song::base() + 0x6100;
    auto *header = song::base() + 0x6000;
    screen_base = screen;
    font_glyph_data = (int)st_address(font);
    linea_font_8x8 = header;
    be_write32(header + 0x4c, st_address(font));
    std::memset(font, 0, 2048);
    std::memset(screen, 0x55, st_page_bytes);
    font['A'] = 0x96;
    font[0xe1] = 0x81;
    font[-31] = 0x24;
    font[7 * 256 + 'A'] = 0x18;
    unsigned char label[] = {'A', 0xe1, 0};
    font_size_override = clipping_active = 0;
    clip_top = 0;
    clip_bottom = 400;
    clip_right = 88;
    screen_cell_height = 8;
    auto *first = screen + 10;
    assert(__real_draw_text_fast(80, 13, label) == 0);
    // The branch around DBF allows both glyphs even with one column left.
    assert(first[0] == 0x96 && first[1] == 0x81);
    assert(first[7 * 80] == 0x18 && first[8 * 80] == 0x55);
    assert(__real_draw_text_fast(80, 12, label) == 80);
    clip_right = 99;
    assert(__real_draw_text_in_box(83, 23, label) == 3);
    auto *shifted = first + 10 * 80;
    assert(shifted[0] == 0x4d && shifted[1] == 0x35 && shifted[2] == 0x55);

    // Style 1 starts at source bit 3, five bits before the first glyph.
    // 17 rows leave one blank scanline above an eight-row font.
    blit_parameter_text_raster((long)st_address(label), 75, 30, 17, 1);
    auto *framed = first + 33 * 80;
    assert(framed[0] == 0x96 && framed[1] == 0x24);
    blit_parameter_text_raster((long)st_address(label), 75, 50, 17, -1);
    assert(framed[20 * 80] == 0x69 && framed[20 * 80 + 1] == 0xdb);
}

void check_parameter_formats()
{
    prepare_field_controls();
    auto &ui = *editor_fixture_state();
    ui = {};
    auto *tree = field_page_tree.get();
    parameter_format_limit = 0xff;
    parameter_format_table = nullptr;
    boxed_field_text = 0;
    text_baseline = 13;
    tree[1].ob_x = 25;
    tree[1].ob_y = 32;
    tree[1].ob_state = 0;
    long context = (long)st_address(tree);
    auto render = [&](short format, long value) {
        return __real_draw_parameter_field(value, format, 80, 90, context, 1);
    };
    for (short format : {0x29, 0x44, 0x45})
        assert(render(format, 1) == 0x1370);
    assert(!ui.text_count && !ui.redraws);
    // The fifth decoder word supplies the small subframe digits. The
    // position display rounds to the nearest half-frame, carrying at 60.
    drawing_position_fields = 0;
    render(0x32, 79);
    assert(!std::strcmp(ui.last_text, "79"));
    render(0x32, 80);
    assert(!std::strcmp(ui.last_text, "00"));
    drawing_position_fields = 1;
    for (long subframe : {0L, 19L, 20L, 39L, 40L, 59L, 60L, 79L}) {
        render(0x32, subframe);
        assert(!std::strcmp(ui.last_text, subframe >= 20 && subframe < 60 ? "40" : "00"));
    }
    drawing_position_fields = 0;
    render(0x1c, 0x45);
    assert(!std::strcmp(ui.last_text, " $45"));
    render(0x1a, 0);
    assert(!std::strcmp(ui.last_text, "_"));
    render(0x1e, 3);
    assert(!std::strcmp(ui.last_text, "D"));
    render(0x15f, 0);
    assert(!std::strcmp(ui.last_text, "ALL"));
    render(0x160, 0);
    assert(!std::strcmp(ui.last_text, "ORG"));
    render(0xc8, 1);
    assert(tree[1].ob_state == 1 && ui.drawn == 1);
    render(0xc9, 1);
    assert(tree[1].ob_state == 9);
    render(0xcc, 1);
    assert(tree[1].ob_state == 1);
    render(0xc8, 0);
    assert(!tree[1].ob_state);
    char name[] = "Voice";
    __real_draw_parameter_field((long)st_address(name), 0xd2, -1, 8, context, 1);
    assert(!std::strcmp(ui.last_text, "Voice   ") && ui.text_left == 26 && ui.text_top == 45);
    field_draw_height = 16;
    field_draw_width = 32;
    field_draw_inset = 128;
    field_draw_format = 0;
    field_center_offset = 5;
    clipping_active = 0;
    render(0x21c, 8);
    assert(!std::strcmp(ui.last_text, " $08") && ui.text_left == 83 && ui.text_top == 106);
    assert(ui.bar_count == 1 && ui.last_bar[0] == 85 && ui.last_bar[3] == 8);
}

void check_field_limits()
{
    prepare_field_controls();
    std::array<unsigned char, 14> record{};
    auto *field = record.data();
    be_write16(field + 6, 3);
    assert(step_field_value(3, 1, field) == 0);
    assert(step_field_value(3, 2, field) == 3);
    assert(step_field_value(0, -1, field) == 0);
    be_write16(field + 6, 255);
    be_write16(field + 10, 13);
    assert(limit_field_value(0x6f, field) == 0x6f);
    assert(limit_field_value(0x7f, field) == 0x70);  // preserve the port, cap channel at 16
    be_write16(field + 10, 6);
    assert(step_field_value(60, 10, field) == 72);
    assert(step_field_value(60, -10, field) == 48);
    be_write16(field + 10, 1);
    assert(step_field_value(60, 10, field) == 70);
    active_main_field = 3;
    assert(step_field_value(60, 10, field) == 72);

    // Reserved maximum words select a 32-bit range instead of a short.
    be_write16(field + 6, 32000);
    assert(limit_field_value(2000000, field) == 1040880);
    be_write16(field + 6, 32001);
    assert(limit_field_value(-1, field) == 0);
    be_write16(field + 4, static_cast<uint16_t>(-32001));
    assert(limit_field_value(-65000000, field) == -64800000);
    assert(limit_field_value(270000000, field) == 269999999);
    be_write16(field + 6, 32002);
    assert(limit_field_value(0, field) == 250000);
    assert(limit_field_value(2500001, field) == 2500000);
    be_write16(field + 6, 32003);
    assert(limit_field_value(-1000000, field) == -990000);
    assert(limit_field_value(10000000, field) == 9990000);
    panel_output_state = 1;
    panel_output_header = static_cast<uint32_t>(-1234567);
    panel_output_parameter = 7654321;
    assert(limit_field_value(-2000000, field) == -1234567);
    assert(limit_field_value(8000000, field) == 7654321);
    panel_output_state = 0;
}

void check_field_steps()
{
    prepare_field_controls();
    field_input_mode = 1;
    matrix_grid_ticks = 48;
    assert(position_step_at_mouse(0, 35, 0, 0x46, 1) == 768);
    assert(position_step_at_mouse(0, 36, 0, 0x46, -1) == -192);
    assert(position_step_at_mouse(0, 60, 0, 0x46, 1) == 48);
    assert(position_step_at_mouse(0, 84, 0, 0x46, 1) == 1);

    // Use a nonzero left edge and both sides of the digit transition.
    assert(lookup_field_digit_step(32, 71) == 1000);
    assert(lookup_field_digit_step(32, 72) == 100);
    assert(lookup_field_digit_step(32, 80) == 10);
    be_write16(ldr_svc12_82_ptr.get(), 1);  // 25 frames per second, 80 subdivisions
    assert(time_field_step(0, 17) == 7200000);
    assert(time_field_step(0, 18) == 120000);
    assert(time_field_step(0, 42) == 2000);
    assert(time_field_step(0, 66) == 80);
    assert(time_field_step(0, 86) == 1);
    assert(scale_by_frame_rate(31250, 15001) == 15000);
    tempo_field_value = 12000;
    be_write16(ldr_svc12_74_ptr.get(), 0);
    assert(tempo_step_at_mouse(0, 43) == 23040);
    assert(tempo_step_at_mouse(0, 44) == 384);
    assert(tempo_step_at_mouse(0, 76) == 1);
    be_write16(ldr_svc12_74_ptr.get(), 1);
    assert(tempo_step_at_mouse(0, 44) == 768);
    field_input_mode = 0;  // keys retain the last mouse increment for each format
    assert(tempo_step_at_mouse(0, 0) == 768);
    assert(lookup_field_digit_step(32, 32) == 10);
    assert(time_field_step(0, 0) == 1);
    be_write16(ldr_svc12_74_ptr.get(), 0);
    be_write16(ldr_svc12_82_ptr.get(), 0);
}

void check_field_input()
{
    prepare_field_controls();
    auto &ui = *editor_fixture_state();
    std::array<unsigned char, 14> record{};
    std::array<unsigned char, 4> page{};
    auto *field = record.data();
    const auto edit = [&](long value, short step) {
        return change_field_value(value, step, static_cast<long>(st_address(field)), 32, 80, 0, 0, 0, 0,
                                  static_cast<long>(st_address(page.data())));
    };
    be_write16(field + 4, static_cast<uint16_t>(-99));
    be_write16(field + 6, 199);
    be_write16(field + 10, 6);
    page_field_data_offset = page_has_change_hook = 0;
    be_write16(field + 8, 1);
    be_write16(field + 12, 2);
    const auto stored = [&]() { return static_cast<long>(be_read32(page.data())); };
    modal_field_input = 1;
    event_click_count = 2;
    std::memcpy(ui.input_name, "-45", 4);
    assert(edit(0, 0) == -45 && stored() == -45);
    assert(ui.field_left == 32 && ui.field_top == 80);
    std::memcpy(ui.input_name, "250", 4);
    assert(edit(-45, 0) == 199 && stored() == 199);
    assert(ui.edits == 2);
    event_click_count = 0;
    assert(edit(-123, 0) == -99 && ui.last_number == -99);
    be_write16(field + 10, 200);
    assert(edit(0, 1) == 1 && stored() == 1);
    assert(edit(1, 0) == 1 && ui.last_number == 1);
    assert(edit(1, -1) == 0 && stored() == 0);

    // Drag up eight pixels through a 128-unit range over 32 pixels.
    be_write16(field + 4, 0);
    be_write16(field + 6, 128);
    be_write16(field + 10, 0x201);
    field_draw_height = 32;
    mouse_hide_state = 3;
    event_mouse_y = 120;
    event_mouse_buttons = ui.drag_button = 1;
    ui.drag_y = 112;
    ui.drag_samples = 1;
    assert(drag_field_value(50, 1, 32, field, page.data(), 80, 0, 0, 0, 0) == 82);
    assert(stored() == 82 && ui.last_number == 82 && ui.last_format == 0x201);
    assert(!dragging_field_value && mouse_hide_state == 3);
    assert(ui.cursor_shows == 2 && ui.cursor_hides == 2);
    ui.drag_button = 3;
    ui.drag_samples = 1;
    assert(drag_field_value(82, 1, 32, field, page.data(), 80, 0, 0, 0, 0) == 0);
    assert(!stored() && !event_mouse_buttons);
    be_write16(field + 6, 32002);
    ui.drag_samples = 1;
    assert(drag_field_value(900000, 1, 32, field, page.data(), 80, 0, 0, 0, 0) == 1200000);
    assert(stored() == 1200000 && be_read16(ldr_tempo_ptr.get()) == 12000);
    modal_field_input = mouse_hide_state = 0;
}

void check_field_text()
{
    prepare_field_controls();
    auto &ui = *editor_fixture_state();
    char digits[7] = "XX";
    short_to_text(-45, 2, digits);
    assert(!std::strcmp(digits, "XX- 45"));
    short_to_text(0, 2, digits);
    assert(!std::strcmp(digits, "XX    "));

    std::array<unsigned char, 14> record{};
    for (const short format : {190, 191}) {
        char name[9] = "Original";
        be_write16(record.data() + 10, format);
        std::memcpy(ui.input_name, "New name", 9);
        assert(ask_field_number(7, 32, record.data(), name, 80, 0, 0) == 7);
        assert(!std::strcmp(ui.previous_name, "Original") && !std::strcmp(name, "New name"));
    }

    char label[] = "abcdef";
    draw_field_text_at(3, 32, 80, label);
    assert(!std::strcmp(ui.last_text, "abc") && !std::strcmp(label, "abcdef"));
    draw_text_padded(8, 32, 80, label);
    assert(!std::strcmp(ui.last_text, "abcdef  "));
    const auto count = ui.text_count;
    draw_text_padded(0, 32, 80, label);
    assert(!ui.last_text[0]);
    draw_text_padded(200, 32, 80, label);
    assert(ui.text_count == count + 2 && !std::strncmp(ui.last_text, "abcdef  ", 8));
    draw_text_padded(-1, 32, 80, label);
    draw_text_padded(201, 32, 80, label);
    assert(ui.text_count == count + 2);
}

void check_empty_groove_edit()
{
    prepare_grid();
    assert(!svc_17(32));
    auto target = song::object(32).events();
    assert(!svc_21(target.address(), target.data(2 * song::event_size)));
    target.set_raw(0x3c901e10);
    target.set_tail((70 << 9) | 0x102);
    target.next().set_raw(0x3c901e40);
    target.next().set_tail(0x102);
    // Slot 1 points to an unallocated track. Its end marker immediately
    // precedes the next object, which must never become part of the groove.
    assert(!object_has_data(33));
    auto end = st_address(song::object(33).events().address());
    song_header_set(0x330, 1);
    song_header_set(0x340, 1);
    song_header_set(0x350, 16);
    song_header_set(0x360, 100);
    active_main_field = track_parameter_index = 2;
    field_input_mode = groove_step_index = 0;
    track_parameter_set(8, 32, 0);
    edit_track_parameter(2, 1);
    assert(track_parameter_get(8, 32) == 1);
    assert(static_cast<unsigned>(groove_reference_cursor) == end);
    assert(static_cast<unsigned>(groove_next_cursor) == end);
    assert(groove_reference_tick == 0 && groove_next_tick == 0xffffe);
    assert(target.position() == 7696 && target.next().position() == 7744 && target.data2() == 70);
}

void check_mask_slots()
{
    auto *first = prepare_grid();
    set_text_metrics();
    set_arrange_channel_masks(static_cast<short>(0x8081), 0x2345);
    insert_arrange_channel_mask(1, 9);
    assert(be_read16(song::at(0x3a)) == 0x8081 && be_read16(song::at(0x2f6)) == 0x2345);
    insert_arrange_channel_mask(1, 10);
    assert(loader_word(var::status_word) == 31);
    loader_word(var::status_word) = 0;
    set_arrange_channel_masks(0, 0);
    be_write16(ldr_thirty_two_tracks_ptr.get(), 1);
    svc_29(0, static_cast<short>(0x8081), 0);
    insert_arrange_channel_mask(0, 9);
    assert(be_read16(first + 10) == 0x8081 && be_read16(first + 22) == 0x2345);
    assert(svc_2F(0) == 0x8081 && svc_2F(1) == 0x2345);
    assert(be_read16(ldr_end_notes_request_ptr.get()) == 0x4000);
    be_write16(ldr_thirty_two_tracks_ptr.get(), 0);
    channel_mask_second = 0;
    apply_channel_mask();
    assert(channel_mask_second == 0x2345 && svc_2F(1) == 0x2345);
}

void check_arrange_repair()
{
    auto *list = four_entries();
    auto &ui = *editor_fixture_state();
    list[25] = 0x90; // A note header in place of a pattern.
    std::array<unsigned char, 4 * entry_size> before{};
    std::memcpy(before.data(), list, before.size());
    loader_word(var::external_sync) = 1;
    check_arrange_data(1);
    loader_word(var::external_sync) = 0;
    assert(!ui.alerts && !std::memcmp(list, before.data(), before.size()));
    ui.choice = 1;
    check_arrange_data(0);
    assert(ui.alerts == 1 && !std::memcmp(list, before.data(), before.size()));
    ui.choice = 2;
    check_arrange_data(0);
    assert(ui.alerts == 2 && count_events() == 12);
    assert(!std::memcmp(list, before.data(), entry_size));
    assert(!std::memcmp(list + entry_size, before.data() + 2 * entry_size, 2 * entry_size));
    assert(song::Event(list + 3 * entry_size).ends_list());
}

} // namespace

void check_arrange_commands()
{
    check_entry_storage(true);
    check_entry_storage(false);
    check_entry_removal();
    check_full_song();
    check_arrange_columns();
    check_locator_slots();
    check_arrange_repair();
    check_column_copy();
    check_grid_bounds();
    check_grid_zoom();
    check_grid_navigation();
    check_grid_gestures();
    check_pattern_panel();
    check_pattern_names();
    check_mask_slots();
    check_empty_groove_edit();
    check_track_selection();
    check_track_header_and_name();
    check_track_parameters();
    check_song_positions();
    check_song_tempo();
    check_song_transport();
    check_field_storage();
    check_page_selection();
    check_page_loop();
    check_nested_page();
    check_time_output();
    check_parameter_formats();
    check_text_pixels();
    check_byte_code();
    check_main_buttons();
    check_keyboard_controls();
    check_field_limits();
    check_field_steps();
    check_field_input();
    check_field_text();
}

/* Read the directory and ticks directly from the demo. Predict the next
   same-column entry without using Creator's event search or time helpers. */
unsigned check_demo_arrange(std::size_t size)
{
    const std::vector<unsigned char> original(song::base(), song::base() + size);
    const auto offset = be_read32(original.data() + 0x40c);
    assert(offset < size && size - offset >= song::object_header_size + song::event_size);
    const auto begin = offset + song::object_header_size;
    std::size_t end = begin;
    while ((be_read32(original.data() + end) & 0x800fffffU) != song::list_end) {
        assert(size - end >= entry_size + song::event_size);
        auto *raw = original.data() + end;
        assert(!(raw[0] & 0x80) && (raw[1] & 0xf0) == 0x30);
        assert((raw[6] & raw[12] & raw[18] & 0x80) != 0);
        end += entry_size;
    }
    assert(end > begin);
    prepare_cursor(song::at(begin));
    loader_word(var::external_sync) = 0;
    auto &ui = *editor_fixture_state();
    ui = {};
    check_arrange_data(0);
    assert(!ui.alerts);
    for (auto index = begin; index < end; index += entry_size) {
        const auto *raw = original.data() + index;
        unsigned tick = be_read32(raw) & song::position_mask;
        long length = song::list_end;
        for (auto after = index + entry_size; after < end; after += entry_size) {
            const auto *next = original.data() + after;
            if ((next[5] & 3) == (raw[5] & 3)) {
                length = (long)(be_read32(next) & song::position_mask) - (long)tick;
                break;
            }
        }
        auto *head = song::at(index);
        select_entry(head);
        assert(!check_arrange_event());
        find_pattern_length();
        assert(pattern_length_limit == length && (unsigned)arrange_edit_position == tick);
        assert(loader_pointer(var::event_cursor) == head);
        long expected = 0;
        std::array<unsigned char, 4> labels{};
        for (auto before = begin; before < end; before += entry_size) {
            const auto *prior = original.data() + before;
            unsigned time = be_read32(prior) & song::position_mask;
            if (time < tick)
                labels.at(prior[5] & 3) = prior[0];
            if (original[0x324] && time <= tick && prior[0] == raw[0])
                expected = (long)time - (long)(be_read32(prior + 6) & song::position_mask);
        }
        clear_column_patterns();
        find_column_patterns((long)tick);
        assert(column_flag_a == labels[0] && column_flag_b == labels[1]);
        assert(column_flag_c == labels[2] && column_flag_d == labels[3]);
        assert(find_arrange_offset_for_pattern(raw[0], (long)tick) == expected);
        assert(loader_pointer(var::event_cursor) == head);
    }
    assert(!std::memcmp(original.data(), song::base(), size));
    return static_cast<unsigned>((end - begin) / entry_size);
}
