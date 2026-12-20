/* Call the same recovered routines as the executable, without starting GEM. */
#include <array>
#include "check.hpp"
#include "creator.h"
#include "app_layout.hpp"
#include "field_calls.hpp"

namespace {

void check_transform_fields()
{
    std::array<PageField, 4> fields{};
    std::array<OBJECT, 4> tree{};
    fields.at(1).source_object = 1;
    fields.at(2).source_object = 2;
    fields.at(3).source_object = 3;
    page_values_enabled = 0;
    field_page_table = st_number<int>(fields.data());
    field_page_tree = tree.data();
    // These are the two calling conventions of the exported variadic function.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    set_objects_hidden(1, 1, 2, 3, 0);
    check(tree.at(1).ob_flags == 0x80 && tree.at(2).ob_flags == 0x80 && tree.at(3).ob_flags == 0x80);
    std::array<unsigned char, 6> list{0, 1, 0, 3, 0, 0};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    set_objects_hidden(0x100, list.data());
    check(tree.at(1).ob_flags == 0 && tree.at(2).ob_flags == 0x80 && tree.at(3).ob_flags == 0);
    field_page_tree = nullptr;
    field_page_table = 0;
}

void check_field_arguments()
{
    static PageField descriptor{};
    static be<long> stored_value{};
    static int changes = 0;
    descriptor.target_object = 1;  // multiplier for numeric fields
    descriptor.kind = 2;           // longword
    page_field_data_offset = 0;
    page_has_change_hook = 1;
    hook_138170 = +[](long value, short field, void *entry, void *data, long context) {
        check(entry == &descriptor && data == &stored_value);
        check(value == stored_value);
        if (changes == 0) {
            check(value == 65538 && field == 7 && context == 12345);
        } else {
            check(value == 9 && field == 0 && context == 0);
        }
        ++changes;
    };
    const long entry = st_number<long>(&descriptor);
    const long data = st_number<long>(&stored_value);
    write_field_value(entry, data, 1, 2, 12345, 7);
    write_numeric_field(entry, data, 0, 9);
    check(changes == 2);
    check(_previous_field_value == 65538);
}

// The cursor helper sees alternating tick and sync records. Only a
// complete, increasing pair overwrites D3 in the original routine.
void check_sync_seed()
{
    static std::array<unsigned char, 30> records{};
    static be<int> cursor{}, tick{};
    static be<short> flags{}, format{}, status{};
    ldr_event_cursor_ptr = &cursor;
    ldr_event_position_ptr = &tick;
    ldr_decoded_flags_ptr = &flags;
    ldr_svc12_82_ptr = &format;
    ldr_svc11 = &status;
    ldr_direct_0 = +[]() -> long {
        const auto *event = st_ptr<unsigned char *>(static_cast<int>(cursor));
        tick = static_cast<int>(be_read32(event) & ST_TICK_MASK);
        flags = static_cast<short>((event[0] & 0x80) != 0);
        return 0;
    };
    smpte_frame_table = 25;
    be_write32(records.data(), ST_BAR_ONE);
    be_write32(&records.at(6), 0x80000064U);
    be_write32(&records.at(12), ST_BAR_ONE + 4);
    be_write32(&records.at(24), ST_TICK_MASK);
    for (short mode : std::array<short, 2>{-1, 1}) {
        for (bool valid : {false, true}) {
            cursor = st_number<int>(records.data());
            tick = ST_BAR_ONE;
            status = 0;
            be_write16(&records.at(10), 123);
            be_write32(&records.at(18), valid ? 0x8000006fU : 0x80000065U);
            compute_sync_reference_timing(mode);
            check(status == (valid ? 0 : 0x2f));
            check(be_read16(&records.at(10)) == (valid ? 500 : 123));
            check(static_cast<short>(be_read16(&records.at(22))) == (valid ? 500 : mode));
        }
    }
}

void check_arrange_name()
{
    static be<int> cursor{};
    static be<short> flags{}, upper_case{};
    static std::array<be<short>, 6> decoded{};
    ldr_event_cursor_ptr = &cursor;
    ldr_decoded_flags_ptr = &flags;
    ldr_decoded_status_ptr = decoded.data();
    ldr_svc12_C8_ptr = &upper_case;
    ldr_direct_0 = +[]() -> long {
        flags = 6;
        const int base = cursor == 12 ? 'A' : 'G';
        for (unsigned index = 0; index < decoded.size(); ++index) {
            decoded.at(index) = static_cast<short>(base + static_cast<int>(index));
        }
        return 0;
    };
    arrange_text_state = 1;
    std::array<char, 13> text{};
    text.back() = '!';
    read_arrange_entry_name(text.data());
    check(cursor == 0);
    // Both six-byte reads take place even though only nine characters are displayed.
    check(text == std::array<char, 13>{'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 0, 'K', 'L', '!'});
}

void check_arrange_resize()
{
    // One entry has a continuation carrying the pattern offset. The next
    // entry in the same column can be separated by other columns.
    std::array<unsigned char, 42> events{};
    for (unsigned index = 0; index < 3; ++index) {
        be_write32(&events.at(index * 12), 0x01400000u | (ST_BAR_ONE + 192 * index));
        events.at(index * 12 + 5) = static_cast<unsigned char>(index % 2);
        be_write32(&events.at(index * 12 + 6), 0x80000000u | (ST_BAR_ONE + index * 12));
    }
    be_write32(&events.at(36), ST_TICK_MASK);
    const auto original = events;
    const auto end = next_arrange_event_in_column(events.data());
    check(end == ST_BAR_ONE + 384 && arrange_column_state == 24);
    shift_column_events(192, 0, &events.at(6));
    check(next_arrange_event_in_column(events.data()) == end + 192);
    check(arrange_column_state == 24);
    check(next_arrange_event_in_column(&events.at(12)) == 0xffff0 && arrange_column_state == 0);
    check(be_read32(&events.at(12)) == be_read32(&original.at(12)));
    shift_column_events(-192, 0, &events.at(6));
    check(events == original);
}

void check_counted_copy()
{
    std::array<unsigned char, 4> source{1, 2, 3, 4};
    std::array<unsigned char, 4> destination{};
    check(copy_counted_bytes(0, source.data(), destination.data()) == 0xffff);
    check(destination.front() == 0);
    check(copy_counted_bytes_entry(3, source.data(), destination.data()) == 0xffff);
    check(destination == std::array<unsigned char, 4>{1, 2, 3, 0});

    // D0.w is unsigned. The loop copies forwards even when the ranges overlap.
    constexpr unsigned max_count = 65535;
    static std::array<unsigned char, max_count + 1> overlapping{};
    overlapping.front() = 42;
    check(copy_counted_bytes(-1, overlapping.data(), &overlapping.at(1)) == 0xffff);
    check(overlapping.back() == overlapping.front());
}

void check_drop_frame()
{
    // Count valid labels independently of the 68000 fixed-point calculation.
    // Skip labels 00 and 01 at each minute except multiples of ten.
    constexpr unsigned minutes_per_day = 24 * 60;
    constexpr unsigned labels_per_minute = 30 * 60;
    unsigned frame = 0;
    for (unsigned minute = 0; minute < minutes_per_day; ++minute) {
        const unsigned first = minute % 10 == 0 ? 0 : 2;
        for (unsigned label = first; label < labels_per_minute; ++label) {
            const unsigned packed = position_table_entry(frame);
            if ((packed >> 16) != label || (packed & 0xffffU) != minute) {
                test::print(std::format("Unexpected drop-frame label at frame {}\n", frame));
                check(false);
                return;
            }
            ++frame;
        }
    }
}

}  // namespace

int main()
{
    check_counted_copy();
    check_field_arguments();
    check_transform_fields();
    check_drop_frame();
    check_arrange_name();
    check_arrange_resize();
    check_sync_seed();
    return check_result("register_check");
}
