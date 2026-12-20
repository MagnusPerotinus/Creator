/* Live input Transform, 0x41096..0x41444. A port can select two rules.
   The second sees the event left in the record list by the first. */
#include <algorithm>
#include <span>

#include "checked.hpp"
#include "slot_events.hpp"
#include "stubs.h"
#include "transform.hpp"

namespace slot_midi {

namespace {

using transform::Message;
using Bytes = std::span<const unsigned char>;
using song::Event;

constexpr int max_data = song::data_mask;
constexpr std::size_t rule_size = 0x3B;
constexpr std::size_t action = 0x3A;
constexpr std::size_t operation_field = 0x2A;
constexpr std::size_t channel_source = 0x22;
constexpr std::size_t note_source = 0x24;
constexpr std::size_t value_source = 0x26;

int modify(int value, Bytes rule, Bytes settings)
{
    constexpr unsigned scale = 2;
    constexpr unsigned add = 1;
    constexpr unsigned lookup = 0x10;
    constexpr int percent = 100;
    constexpr std::size_t multiplier = 0x36;
    constexpr std::size_t increment = 0x2C;
    constexpr std::size_t map_number = 0x35;
    constexpr std::size_t maps = 0x984;
    constexpr unsigned map_mask = 7;
    const unsigned operations = checked_item(rule, 2);
    if ((operations & scale) != 0) {
        const auto factor = static_cast<std::int32_t>(be_read32(&checked_item(rule, multiplier))) / percent;
        value = value * static_cast<short>(factor) / percent;
    }
    if ((operations & add) != 0)
        value = static_cast<short>(value + static_cast<short>(be_read16(&checked_item(rule, increment))));
    if ((operations & lookup) != 0) {
        const auto number = checked_item(rule, map_number) & map_mask;
        const auto index = std::min(static_cast<unsigned>(value), song::data_mask);
        const auto offset = maps + number * (song::data_mask + 1) + index;
        if (offset < settings.size())
            value = checked_item(settings, offset);
    }
    return value;
}

/* Source -1 leaves the original field intact. Codes -2..-4 select from
   the working copy after its arithmetic or table lookup. */
Message remap(Message input, Bytes rule, Bytes settings, bool &needs_release)
{
    constexpr std::size_t filter_status = 0x18;
    constexpr std::size_t new_status = 0x1F;
    constexpr unsigned first_bank = 5;
    constexpr unsigned last_bank = 12;
    constexpr unsigned value_high_bit = 8;
    int channel = static_cast<int>(input.channel);
    int note = static_cast<int>(input.note);
    int velocity = static_cast<int>(input.velocity);
    switch (checked_item(rule, operation_field)) {
    case 1: channel = modify(channel, rule, settings); break;
    case 2: note = modify(note, rule, settings); break;
    case 3: velocity = modify(velocity, rule, settings); break;
    default: break;
    }
    const auto source = [&](std::size_t offset) {
        return static_cast<short>(be_read16(&checked_item(rule, offset)));
    };
    const auto mapped = [&](short code, unsigned original) {
        switch (code) {
        case -2: return channel;
        case -3: return note;
        case -4: return velocity;
        default: return code < 0 ? static_cast<int>(original) : static_cast<int>(code);
        }
    };
    Message result = input;
    if ((checked_item(rule, 0) & 1U) != 0 &&
        (input.status != song::status_note_off || checked_item(rule, filter_status) == song::status_note_off))
        result.status = checked_item(rule, new_status);
    needs_release = input.status > song::status_note_on && result.status == song::status_note_on;
    result.channel = static_cast<unsigned>(mapped(source(channel_source), input.channel)) & song::channel_mask;
    result.note = static_cast<unsigned>(std::clamp(mapped(source(note_source), input.note), 0, max_data));
    const auto code = source(value_source);
    if (code == -1 || (result.status == song::status_note_on && input.velocity == 0 && !needs_release))
        return result;
    const int value = mapped(code, input.velocity);
    const int minimum = result.status == song::status_note_on && input.velocity != 0 ? 1 : 0;
    if (result.status == song::status_pseudo && (result.note < first_bank || result.note > last_bank)) {
        result.channel = (static_cast<unsigned>(std::max(value, 0)) & top_bit) != 0 ? value_high_bit : 0;
        result.velocity = static_cast<unsigned>(std::max(value, 0)) & song::data_mask;
    } else {
        result.velocity = static_cast<unsigned>(std::clamp(value, minimum, max_data));
    }
    return result;
}

void store_message(Event target, std::uint32_t position, Message message)
{
    constexpr unsigned note_shift = 24;
    constexpr unsigned status_shift = 16;
    constexpr unsigned velocity_shift = 9;
    constexpr unsigned recorded_bit = 0x100;
    target.set_raw((message.note << note_shift) | (message.status << status_shift) | position);
    target.set_tail(static_cast<unsigned short>((message.velocity << velocity_shift) | recorded_bit | message.channel));
}

/* 0x411B0 calls the same bounded append routine as the recorder. */
void append_message(Event original, Message message)
{
    if (loader_word(loader_var::not_recording) != 0 || !write_position_below_limit())
        return;
    const Event target = write_position();
    if (!target.valid())
        return;
    target.next().set_raw(never);
    set_loader_pointer(loader_var::write_pointer, target.next().address());
    store_message(target, original.position(), message);
}

/* 0x4101C: the upper selector range decodes hardware control messages
   carried by pitch bend before trying the ordinary Transform conditions. */
bool decode_control(Event event)
{
    constexpr unsigned kind_mask = 0x30;
    constexpr unsigned switch_kind = 0x30;
    constexpr unsigned low_bit = 0x40;
    constexpr unsigned switch_bit = 6;
    const unsigned kind = event.data1() & kind_mask;
    if (kind != 0 && (kind != switch_kind || event.data2() != 0))
        return false;
    const auto number = ((event.data1() & 3U) << 4) + event.channel() + 1;
    const unsigned bit = (event.data1() & low_bit) != 0 ? 1 : 0;
    store_message(event, event.position(), {kind == 0 ? song::status_hardware : song::status_marker,
                                            bit, number, kind == 0 ? static_cast<unsigned>(event.data2()) : switch_bit});
    return true;
}

void apply_rule(Event event, Bytes settings, unsigned selector)
{
    constexpr unsigned selector_mask = 0x3C;
    constexpr unsigned last_standard = 0x28;
    constexpr unsigned remove_event = 1;
    constexpr unsigned copy_event = 2;
    selector &= selector_mask;
    if (selector == 0 || event.is_continuation())
        return;
    const auto offset = loader_long(loader_var::transform_offsets + selector);
    if (offset == 0 || offset > settings.size() || settings.size() - offset < rule_size)
        return;
    const auto rule = settings.subspan(offset, rule_size);
    const Message input{event.status(), event.channel(), event.data1(), static_cast<unsigned>(event.data2())};
    if (selector > last_standard && input.status == song::status_bend && decode_control(event))
        return;
    if (!transform::matches(rule.data(), input))
        return;
    if (checked_item(rule, action) == remove_event) {
        mark_deleted(event);
        return;
    }
    bool needs_release = false;
    auto output = remap(input, rule, settings, needs_release);
    if (checked_item(rule, action) == copy_event)
        append_message(event, output);
    else
        store_message(event, event.position(), output);
    if (needs_release && output.velocity != 0 && (checked_item(rule, 1) & top_bit) == 0) {
        output.velocity = 0;
        append_message(event, output);
    }
}

}  // namespace

void transform_input(Event event, unsigned port)
{
    constexpr short settings_object = 7;
    constexpr std::size_t input_rules = 0x2A;
    if (event.status() == song::status_sysex)
        set_loader_pointer(loader_var::incoming_sysex, event.address());
    if (port == 0 || port > 3)
        return;
    const auto offset = input_rules + 4 * port;
    const auto length = svc_3A(settings_object);
    if (length <= 0 || static_cast<std::size_t>(length) < offset + 2)
        return;
    const Bytes settings{song::object(settings_object).data(0), static_cast<std::size_t>(length)};
    const unsigned selectors = be_read16(&checked_item(settings, offset));
    apply_rule(event, settings, selectors);
    constexpr unsigned second_selector_shift = 8;
    apply_rule(event, settings, selectors >> second_selector_shift);
}

}  // namespace slot_midi
