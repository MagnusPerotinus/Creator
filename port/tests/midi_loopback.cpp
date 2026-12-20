/* Dedicated MIDI cable test. CTest only runs --self-test, with both ports
   disabled. A physical loopback must echo the first clock before any notes. */
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <mmsystem.h>
#include "creator.h"
#include "stubs.h"

void midi_out_byte(int port, unsigned char byte);
void midi_set_input_routine(void (*routine)(int port, unsigned char byte));
void midi_in_test_bytes(int port, const unsigned char *bytes, int length);
long midi_in_lost_bytes();

namespace {

using namespace std::chrono_literals;
using Bytes = std::vector<unsigned char>;
constexpr auto timeout = 3s;
constexpr unsigned char clock_byte = 0xF8;
constexpr std::size_t buffer_size = 1024;
constexpr std::size_t payload_size = 2 * buffer_size + 1;
constexpr std::size_t capture_limit = 3 * buffer_size;

struct Capture {
    std::mutex lock;
    std::condition_variable changed;
    Bytes bytes;
};

Capture &capture()
{
    static Capture result;
    return result;
}

void receive(int port, unsigned char byte)
{
    auto &result = capture();
    const std::lock_guard guard(result.lock);
    if (port == 0 && result.bytes.size() < capture_limit) {
        result.bytes.push_back(byte);
        result.changed.notify_one();
    }
}

bool check_echo(std::span<const unsigned char> bytes, bool simulate)
{
    for (auto byte : bytes) {
        midi_out_byte(0, byte);
    }
    if (simulate) {
        for (auto rest = bytes; !rest.empty();) {
            auto chunk = rest.first(std::min(rest.size(), buffer_size));
            midi_in_test_bytes(0, chunk.data(), static_cast<int>(chunk.size()));
            rest = rest.subspan(chunk.size());
        }
    }

    auto &result = capture();
    std::unique_lock guard(result.lock);
    result.changed.wait_for(guard, timeout, [&] { return result.bytes.size() >= bytes.size(); });
    if (!std::ranges::equal(result.bytes, bytes) || midi_in_lost_bytes() != 0) {
        std::cerr << "Loopback failed. Expected " << bytes.size() << " bytes, received "
                  << result.bytes.size() << ", lost " << midi_in_lost_bytes() << '\n';
        return false;
    }
    result.bytes.clear();
    return true;
}

bool run_checks(bool simulate)
{
    constexpr std::array<unsigned char, 1> clock{clock_byte};
    if (!check_echo(clock, simulate)) {
        return false;
    }
    // Send the release before waiting for a response.
    constexpr std::array<unsigned char, 6> note{0x90, 60, 32, 0x80, 60, 0};
    if (!check_echo(note, simulate)) {
        return false;
    }
    // One non-commercial test message spanning three WinMM input buffers.
    Bytes message{0xF0, 0x7D};
    for (std::size_t index = 0; index < payload_size; ++index) {
        message.push_back(static_cast<unsigned char>(index & 0x7F));
    }
    message.push_back(0xF7);
    return check_echo(message, simulate);
}

bool index_of(std::string_view text, unsigned &number)
{
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

int list_ports()
{
    MIDIINCAPSA input{};
    MIDIOUTCAPSA output{};
    std::cout << midiInGetNumDevs() << " MIDI inputs, " << midiOutGetNumDevs() << " outputs\n";
    for (unsigned index = 0; index < midiInGetNumDevs(); ++index) {
        if (midiInGetDevCapsA(index, &input, sizeof input) == MMSYSERR_NOERROR) {
            std::cout << "In " << index << "  " << input.szPname << '\n';
        }
    }
    for (unsigned index = 0; index < midiOutGetNumDevs(); ++index) {
        if (midiOutGetDevCapsA(index, &output, sizeof output) == MMSYSERR_NOERROR) {
            std::cout << "Out " << index << "  " << output.szPname
                      << (output.wTechnology == MOD_MIDIPORT ? "" : " (not a cable port)") << '\n';
        }
    }
    return 0;
}

bool select_cable(std::string_view out_text, std::string_view in_text)
{
    unsigned out_id = 0;
    unsigned in_id = 0;
    MIDIOUTCAPSA output{};
    MIDIINCAPSA input{};
    if (!index_of(out_text, out_id) || !index_of(in_text, in_id) ||
        out_id >= midiOutGetNumDevs() || in_id >= midiInGetNumDevs() ||
        midiOutGetDevCapsA(out_id, &output, sizeof output) != MMSYSERR_NOERROR ||
        output.wTechnology != MOD_MIDIPORT || midiInGetDevCapsA(in_id, &input, sizeof input) != MMSYSERR_NOERROR) {
        std::cerr << "Select a valid cable output and input with --list. No test sent.\n";
        return false;
    }
    std::cout << output.szPname << " -> " << input.szPname << '\n';
    midi_use_devices(std::to_string(out_id).c_str(), std::to_string(in_id).c_str());
    return midi_port_device(false, 0) == static_cast<int>(out_id) && midi_port_device(true, 0) == static_cast<int>(in_id);
}

} // namespace

int main(int argc, char **argv)
{
    const std::span<char *> arguments(argv, static_cast<std::size_t>(argc));
    const std::vector<std::string_view> args(arguments.begin(), arguments.end());
    if (argc == 1 || (argc == 2 && args.at(1) == "--list")) {
        return list_ports();
    }
    const bool simulate = argc == 2 && args.at(1) == "--self-test";
    if (!simulate && (argc != 4 || args.at(1) != "--loopback")) {
        std::cerr << "Use --list, --self-test or --loopback OUT_INDEX IN_INDEX on a dedicated cable.\n";
        return 2;
    }
    // Do not read device defaults, create settings or overwrite an existing MIDI log.
    if (_putenv_s("CREATOR_HIDDEN", "1") != 0 || _putenv_s("CREATOR_MIDI_LOG", "") != 0) {
        return 2;
    }
    if (simulate) {
        midi_use_devices("-", "-");
    } else if (!select_cable(args.at(2), args.at(3))) {
        return 2;
    }
    midi_set_input_routine(receive);
    const bool passed = run_checks(simulate);
    midi_use_devices("-", "-");
    if (passed) {
        std::cout << (simulate ? "Simulated input" : "WinMM loopback")
                  << " passed for clock, note on/off and " << payload_size + 3 << " SysEx bytes\n";
    }
    return passed ? 0 : 1;
}
