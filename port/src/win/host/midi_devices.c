/* Windows MIDI devices for the loader's six MIDI ports A-F.

   Output: the loader sends single bytes per port (on the ST into ring buffers that interrupts empty). Here
   each port has a small parser that turns the byte stream (running status, real-time bytes, SysEx) into
   messages for winmm (midiOutShortMsg / midiOutLongMsg).
   Input: winmm messages are cut back into bytes and handed, in order and under interrupt_lock, to the
   routine the loader would run in its MIDI interrupt (midi_set_input_routine).

   Which Windows device a port uses: settings midi_out / midi_in in creator.ini (settings.c), or the
   environment variables CREATOR_MIDI_OUT / CREATOR_MIDI_IN = devices for ports A, B, ... separated by
   commas: a device name (as Windows lists it, case ignored), a device number, or "-" for none (for example
   "0,1", "-,0" or "UM-ONE,-"). Without the variable port A uses device 0 and the other ports none; test runs
   without a window (CREATOR_HIDDEN) use no devices unless the variable is set. Desk > MIDI Ports...
   (midi_ports_dialog.c) chooses the devices by name while the program runs: midi_use_devices closes the
   ports and opens the new devices at once (outputs at their next byte),
   and the dialog saves the lists. CREATOR_MIDI_LOG=file writes every message sent and received ("out A 90 3C 64"). */
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <windows.h>
#include <mmsystem.h>

#include "creator.h"
#include "midi_log.h"
#include "stubs.h"

void interrupt_lock();                            /* clock.c */
void interrupt_unlock();

namespace {

constexpr std::size_t midi_ports = 6;
constexpr std::size_t sysex_max = 0x10000;        /* bytes of an outgoing SysEx beyond 64 KB are dropped */
constexpr long input_queue_size = 4096;           /* received bytes waiting for the input thread */
constexpr std::size_t sysex_buffer_count = 4;     /* winmm SysEx input buffers per port */
constexpr std::size_t sysex_buffer_size = 1024;
constexpr int sysex_wait_ms = 2000;               /* longest wait for winmm to finish sending a SysEx */

/* MIDI bytes */
constexpr unsigned char first_status = 0x80;
constexpr unsigned char first_program = 0xC0;
constexpr unsigned char first_bend = 0xE0;
constexpr unsigned char sysex_start = 0xF0;
constexpr unsigned char time_code = 0xF1;
constexpr unsigned char song_position = 0xF2;
constexpr unsigned char song_select = 0xF3;
constexpr unsigned char first_single = 0xF4;      /* F4-FF arrive as one byte from winmm */
constexpr unsigned char sysex_end = 0xF7;
constexpr unsigned char first_real_time = 0xF8;
constexpr unsigned byte_bits = 8;
constexpr unsigned word_bits = 16;
constexpr unsigned byte_mask = 0xFF;

/* OutputPort::have while a system common message's data comes in */
constexpr int common_first = -1;
constexpr int common_second = -2;

using InputRoutine = void (*)(int port, unsigned char byte);

struct OutputPort {
    HMIDIOUT device = nullptr;
    bool opened = false;                          /* tried to open (device may still be null) */
    unsigned char status = 0;                     /* running status, 0 = none */
    std::array<unsigned char, 2> data{};
    int have = 0;
    int need = 0;
    std::vector<unsigned char> sysex;
    bool in_sysex = false;
};

struct MidiState {
    std::array<OutputPort, midi_ports> outputs;
    std::recursive_mutex output_mutex;
    std::mutex choice_mutex;                      /* the lists below */
    bool chosen = false;                          /* midi_use_devices was called: its lists win over the settings */
    std::string chosen_out;
    std::string chosen_in;
    bool logging = false;

    std::atomic<InputRoutine> input_routine{nullptr};
    std::array<std::uint16_t, input_queue_size> input_queue{};   /* port << 8 | byte */
    std::atomic<long> input_head{0};
    std::atomic<long> input_tail{0};
    std::atomic<long> lost_bytes{0};
    HANDLE input_event = nullptr;
    HANDLE reply_event = CreateEvent(nullptr, FALSE, FALSE, nullptr);   /* SysEx end, P_USER 125 */
    std::mutex input_device_mutex;                /* opening and closing input devices */
    std::array<HMIDIIN, midi_ports> input_devices{};
    std::array<std::array<MIDIHDR, sysex_buffer_count>, midi_ports> sysex_headers{};
    std::array<std::array<std::array<char, sysex_buffer_size>, sysex_buffer_count>, midi_ports> sysex_buffers{};

    MidiState()
    {
        const char *name = setting("midi_log");
        if (name != nullptr && *name != 0) {
            const char *timing = setting("midi_log_time");
            logging = midi_log_open(name, timing != nullptr && *timing == '1');
            if (logging) {
                std::at_quick_exit(midi_log_close);
            } else {
                log_note("Cannot start MIDI log {}", name);
            }
        }
    }

    MidiState(const MidiState &) = delete;
    MidiState &operator=(const MidiState &) = delete;
    MidiState(MidiState &&) = delete;
    MidiState &operator=(MidiState &&) = delete;

    ~MidiState()
    {
        if (logging) {
            midi_log_close();
        }
    }
};

MidiState &midi()
{
    static MidiState state;                       /* (set up once, also when several threads ask) */
    return state;
}

char port_letter(int port) { return static_cast<char>('A' + port); }

/* the item of `port` in a list like "0,UM-ONE,-", spaces around it removed */
std::string list_item(std::string_view list, int port)
{
    for (int index = 0;; index++) {
        const std::size_t comma = list.find(',');
        if (index == port) {
            std::string_view item = list.substr(0, comma);
            while (!item.empty() && item.front() == ' ') {
                item.remove_prefix(1);
            }
            while (!item.empty() && item.back() == ' ') {
                item.remove_suffix(1);
            }
            return std::string(item);
        }
        if (comma == std::string_view::npos) {
            return {};
        }
        list.remove_prefix(comma + 1);
    }
}

/* the list for inputs or outputs: from midi_use_devices, else setting midi_in / midi_out, else the default */
std::string device_list(bool input)
{
    MidiState &state = midi();
    {
        const std::lock_guard<std::mutex> lock(state.choice_mutex);
        if (state.chosen) {
            return input ? state.chosen_in : state.chosen_out;
        }
    }
    const char *list = setting(input ? "midi_in" : "midi_out");
    if (list != nullptr) {
        return list;
    }
    return settings_hidden_run() ? "-" : "0";     /* port A: device 0 */
}

std::string lower_case(std::string_view text)
{
    std::string lower;
    for (const char character : text) {
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return lower;
}

std::string device_name(bool input, UINT number)
{
    if (input) {
        MIDIINCAPSA caps = {};
        return midiInGetDevCapsA(number, &caps, sizeof caps) == MMSYSERR_NOERROR ? std::string(&caps.szPname[0]) : std::string();
    }
    MIDIOUTCAPSA caps = {};
    return midiOutGetDevCapsA(number, &caps, sizeof caps) == MMSYSERR_NOERROR ? std::string(&caps.szPname[0]) : std::string();
}

/* Device number for `port`; -1 = none, or a name or number that Windows does not list now. */
int device_for(bool input, int port)
{
    const std::string item = list_item(device_list(input), port);
    if (item.empty() || item == "-") {
        return -1;
    }
    const UINT count = input ? midiInGetNumDevs() : midiOutGetNumDevs();
    int number = -1;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars takes a pointer range
    const auto parsed = std::from_chars(item.data(), item.data() + item.size(), number);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the item's end
    if (parsed.ec == std::errc() && parsed.ptr == item.data() + item.size()) {
        return number >= 0 && static_cast<UINT>(number) < count ? number : -1;
    }
    const std::string wanted = lower_case(item);
    for (UINT index = 0; index < count; index++) {
        if (lower_case(device_name(input, index)) == wanted) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void open_output(int port)
{
    OutputPort &out = midi().outputs.at(static_cast<std::size_t>(port));
    out.opened = true;
    const int number = device_for(false, port);
    if (number < 0) {
        const std::string item = list_item(device_list(false), port);
        if (!item.empty() && item != "-") {
            log_note("MIDI out {}: device \"{}\" not there ({} devices)", port_letter(port), item, midiOutGetNumDevs());
        }
        return;
    }
    const std::string name = device_name(false, static_cast<UINT>(number));
    if (midiOutOpen(&out.device, static_cast<UINT>(number), 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        out.device = nullptr;
        log_note("MIDI out {}: cannot open device {} ({})", port_letter(port), number, name);
        return;
    }
    log_note("MIDI out {}: device {} ({})", port_letter(port), number, name);
}

void send_short(int port, std::span<const unsigned char> bytes)
{
    if (midi().logging) {
        midi_log_output(port, bytes.data(), bytes.size());
    }
    const OutputPort &out = midi().outputs.at(static_cast<std::size_t>(port));
    if (out.device == nullptr) {
        return;
    }
    DWORD message = 0;
    unsigned shift = 0;
    for (const unsigned char byte : bytes) {
        message |= static_cast<DWORD>(byte) << shift;
        shift += byte_bits;
    }
    midiOutShortMsg(out.device, message);
}

/* sends the collected SysEx (with its F7) and waits until winmm is done with the buffer */
void send_sysex(int port)
{
    OutputPort &out = midi().outputs.at(static_cast<std::size_t>(port));
    if (midi().logging) {
        midi_log_output(port, out.sysex.data(), out.sysex.size());
    }
    if (out.device == nullptr) {
        return;
    }
    MIDIHDR header = {};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): winmm takes the bytes as chars
    header.lpData = reinterpret_cast<LPSTR>(out.sysex.data());
    header.dwBufferLength = static_cast<DWORD>(out.sysex.size());
    if (midiOutPrepareHeader(out.device, &header, sizeof header) != MMSYSERR_NOERROR) {
        return;
    }
    if (midiOutLongMsg(out.device, &header, sizeof header) == MMSYSERR_NOERROR) {
        for (int wait = 0; (header.dwFlags & MHDR_DONE) == 0 && wait < sysex_wait_ms; wait++) {
            Sleep(1);
        }
    }
    midiOutUnprepareHeader(out.device, &header, sizeof header);
}

/* data bytes that follow a status byte: 2 for 8x-Bx, Ex and F2; 1 for Cx, Dx, F1 and F3; else 0 */
int data_bytes(unsigned char status)
{
    if (status < first_program || (status >= first_bend && status < sysex_start) || status == song_position) {
        return 2;
    }
    if (status < first_bend || status == time_code || status == song_select) {
        return 1;
    }
    return 0;
}

void add_sysex_byte(OutputPort &out, unsigned char byte)
{
    if (out.sysex.size() < sysex_max) {
        out.sysex.push_back(byte);
    }
}

/* a status byte (not real-time) on an output port */
void status_out(int port, OutputPort &out, unsigned char byte)
{
    if (out.in_sysex) {                           /* F7 or any status ends a SysEx */
        add_sysex_byte(out, sysex_end);
        send_sysex(port);
        out.in_sysex = false;
        if (byte == sysex_end) {
            return;
        }
    }
    if (byte == sysex_start) {
        out.sysex.assign(1, sysex_start);
        out.in_sysex = true;
        out.status = 0;
    } else if (byte != sysex_end) {
        out.need = data_bytes(byte);
        out.have = 0;
        out.status = byte < sysex_start ? byte : 0;   /* system common messages cancel running status */
        if (out.need == 0) {
            send_short(port, std::span<const unsigned char>(&byte, 1));
        } else if (byte >= sysex_start) {
            out.data.front() = byte;              /* (kept in data: status 0 means "system common") */
            out.have = common_first;
        }
    }
}

/* a data byte on an output port */
void data_out(int port, OutputPort &out, unsigned char byte)
{
    if (out.have == common_first) {               /* data of a system common message */
        if (out.need == 1) {
            const std::array<unsigned char, 2> message{out.data.front(), byte};
            send_short(port, message);
            out.have = 0;
            out.need = 0;
        } else {
            out.data.back() = byte;
            out.have = common_second;
            out.need = 1;
        }
    } else if (out.have == common_second) {
        const std::array<unsigned char, 3> message{out.data.front(), out.data.back(), byte};
        send_short(port, message);
        out.have = 0;
        out.need = 0;
    } else if (out.status != 0) {                 /* channel data, with running status */
        out.data.at(static_cast<std::size_t>(out.have)) = byte;
        out.have++;
        if (out.have >= out.need) {
            const std::array<unsigned char, 3> message{out.status, out.data.front(), out.data.back()};
            send_short(port, std::span<const unsigned char>(message).first(static_cast<std::size_t>(out.need) + 1));
            out.have = 0;
        }
    }
}

/* ---- input ---- */

/* one received byte into the ring buffer (winmm callback or tests); an F7 on ports A-C also wakes
   midi_wait_for_reply */
void queue_byte(int port, unsigned char byte)
{
    MidiState &state = midi();
    const long head = state.input_head;
    const long next = (head + 1) % input_queue_size;
    if (next == state.input_tail) {               /* full: the byte is lost, as on an overrun ACIA */
        state.lost_bytes++;
        return;
    }
    state.input_queue.at(static_cast<std::size_t>(head)) = static_cast<std::uint16_t>(static_cast<unsigned>(port) << byte_bits | byte);
    state.input_head = next;
    if (byte == sysex_end && port < 3 && state.reply_event != nullptr)
        SetEvent(state.reply_event);
}

/* winmm input callback (winmm's thread): short messages and SysEx buffers cut back into bytes for the queue */
void CALLBACK input_callback(HMIDIIN device, UINT message, DWORD_PTR instance, DWORD_PTR first, DWORD_PTR /*second*/)
{
    MidiState &state = midi();
    const int port = static_cast<int>(instance);
    if (message == MIM_DATA) {
        const std::array<unsigned char, 3> bytes{static_cast<unsigned char>(first & byte_mask),
                                                 static_cast<unsigned char>((first >> byte_bits) & byte_mask),
                                                 static_cast<unsigned char>((first >> word_bits) & byte_mask)};
        const std::size_t length = bytes.front() >= first_single ? 1 : 1 + static_cast<std::size_t>(data_bytes(bytes.front()));
        for (const unsigned char byte : std::span<const unsigned char>(bytes).first(length)) {
            queue_byte(port, byte);
        }
        SetEvent(state.input_event);
    } else if (message == MIM_LONGDATA) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): winmm passes the header as a number
        auto *header = reinterpret_cast<MIDIHDR *>(first);
        for (const char byte : std::span<const char>(header->lpData, header->dwBytesRecorded)) {
            queue_byte(port, static_cast<unsigned char>(byte));
        }
        SetEvent(state.input_event);
        if (header->dwBytesRecorded != 0) {       /* (0 bytes: the device is being closed) */
            midiInAddBuffer(device, header, sizeof *header);
        }
    }
}

/* hands every queued byte to the loader's input routine, one at a time under the interrupt lock */
void deliver_queued()
{
    MidiState &state = midi();
    while (state.input_tail != state.input_head) {
        const long tail = state.input_tail;
        const unsigned entry = state.input_queue.at(static_cast<std::size_t>(tail));
        state.input_tail = (tail + 1) % input_queue_size;
        const auto byte = static_cast<unsigned char>(entry & byte_mask);
        const int port = static_cast<int>(entry >> byte_bits);
        if (state.logging) {
            midi_log_input(port, byte);
        }
        const InputRoutine routine = state.input_routine;
        if (routine != nullptr) {
            interrupt_lock();                     /* the ACIA / Unitor interrupt */
            routine(port, byte);
            interrupt_unlock();
        }
    }
}

void input_thread()
{
    for (;;) {
        WaitForSingleObject(midi().input_event, INFINITE);
        deliver_queued();
    }
}

/* opens the input device of `port` (from the list) and starts it; under input_device_mutex */
void open_input(int port)
{
    MidiState &state = midi();
    const int number = device_for(true, port);
    if (number < 0) {
        const std::string item = list_item(device_list(true), port);
        if (!item.empty() && item != "-") {
            log_note("MIDI in {}: device \"{}\" not there ({} devices)", port_letter(port), item, midiInGetNumDevs());
        }
        return;
    }
    const auto index = static_cast<std::size_t>(port);
    HMIDIIN &device = state.input_devices.at(index);
    const std::string name = device_name(true, static_cast<UINT>(number));
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): winmm takes the callback as a number
    if (midiInOpen(&device, static_cast<UINT>(number), reinterpret_cast<DWORD_PTR>(&input_callback),
                   static_cast<DWORD_PTR>(port), CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
        device = nullptr;
        log_note("MIDI in {}: cannot open device {} ({})", port_letter(port), number, name);
        return;
    }
    for (std::size_t item_index = 0; item_index < sysex_buffer_count; item_index++) {
        MIDIHDR &header = state.sysex_headers.at(index).at(item_index);
        header.lpData = state.sysex_buffers.at(index).at(item_index).data();
        header.dwBufferLength = sysex_buffer_size;
        midiInPrepareHeader(device, &header, sizeof header);
        midiInAddBuffer(device, &header, sizeof header);
    }
    midiInStart(device);
    log_note("MIDI in {}: device {} ({})", port_letter(port), number, name);
}

/* stops and closes the input device of `port`; under input_device_mutex */
void close_input(int port)
{
    MidiState &state = midi();
    const auto index = static_cast<std::size_t>(port);
    HMIDIIN &device = state.input_devices.at(index);
    if (device == nullptr) {
        return;
    }
    midiInStop(device);
    midiInReset(device);                          /* gives the SysEx buffers back (0 bytes: not added again) */
    for (MIDIHDR &header : state.sysex_headers.at(index)) {
        midiInUnprepareHeader(device, &header, sizeof header);
    }
    midiInClose(device);
    device = nullptr;
}

/* closes the output device of `port` and forgets a message it was in; under output_mutex.
   The next byte opens the device the list names now. */
void close_output(int port)
{
    OutputPort &out = midi().outputs.at(static_cast<std::size_t>(port));
    if (out.device != nullptr) {
        midiOutReset(out.device);                 /* (notes off on the old device) */
        midiOutClose(out.device);
        out.device = nullptr;
    }
    out.opened = false;
    out.status = 0;
    out.have = 0;
    out.need = 0;
    out.sysex.clear();
    out.in_sysex = false;
}

}  // namespace

/* One byte to port A-F (0-5), as the loader's ring buffer would take it. */
void midi_out_byte(int port, unsigned char byte)
{
    if (port < 0 || static_cast<std::size_t>(port) >= midi_ports) {
        return;
    }
    MidiState &state = midi();
    const std::lock_guard<std::recursive_mutex> lock(state.output_mutex);
    OutputPort &out = state.outputs.at(static_cast<std::size_t>(port));
    if (!out.opened) {
        open_output(port);
    }
    if (byte >= first_real_time) {                /* real-time: on its own, between any bytes */
        send_short(port, std::span<const unsigned char>(&byte, 1));
    } else if (out.in_sysex && byte < first_status) {
        add_sysex_byte(out, byte);
    } else if (byte >= first_status) {
        status_out(port, out, byte);
    } else {
        data_out(port, out, byte);
    }
}

/* The sequencer can hold the interrupt lock here. Wait on the WinMM
   queue producer, so the recorder need not take that lock to wake us.
   Only a new F7 can acknowledge this request. */
bool midi_wait_for_reply(unsigned milliseconds)
{
    const HANDLE reply = midi().reply_event;
    if (reply == nullptr || ResetEvent(reply) == FALSE)
        return false;
    return WaitForSingleObject(reply, milliseconds) == WAIT_OBJECT_0;
}

/* The loader's interrupt routine for received bytes; opens the input devices the first time. */
void midi_set_input_routine(void (*routine)(int port, unsigned char byte))
{
    MidiState &state = midi();
    state.input_routine = routine;
    const std::lock_guard<std::mutex> lock(state.input_device_mutex);
    if (state.input_event != nullptr) {
        return;
    }
    state.input_event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    std::thread(input_thread).detach();
    for (int port = 0; static_cast<std::size_t>(port) < midi_ports; port++) {
        open_input(port);
    }
}

/* Desk > MIDI Ports...: new device lists for the outputs and inputs (as setting midi_out / midi_in), used at
   once: the ports' devices are closed, inputs reopened now, outputs at their next byte. */
void midi_use_devices(const char *out_list, const char *in_list)
{
    MidiState &state = midi();
    {
        const std::lock_guard<std::mutex> lock(state.choice_mutex);
        state.chosen = true;
        state.chosen_out = out_list != nullptr ? out_list : "";
        state.chosen_in = in_list != nullptr ? in_list : "";
    }
    log_note("MIDI ports: out \"{}\", in \"{}\"", out_list != nullptr ? out_list : "", in_list != nullptr ? in_list : "");
    {
        const std::lock_guard<std::recursive_mutex> lock(state.output_mutex);
        for (int port = 0; static_cast<std::size_t>(port) < midi_ports; port++) {
            close_output(port);
        }
    }
    const std::lock_guard<std::mutex> lock(state.input_device_mutex);
    if (state.input_event == nullptr) {           /* inputs not started yet: they open with the new list */
        return;
    }
    for (int port = 0; static_cast<std::size_t>(port) < midi_ports; port++) {
        close_input(port);
        open_input(port);
    }
}

int midi_port_device(bool input, int port)
{
    if (port < 0 || static_cast<std::size_t>(port) >= midi_ports) {
        return -1;
    }
    return device_for(input, port);
}

std::string midi_port_item(bool input, int port)
{
    const std::string item = list_item(device_list(input), port);
    return item.empty() ? std::string("-") : item;
}

/* Tests: bytes as if they had come from a device; delivered before the call returns. */
void midi_in_test_bytes(int port, const unsigned char *bytes, int length)
{
    for (const unsigned char byte : std::span<const unsigned char>(bytes, static_cast<std::size_t>(length))) {
        queue_byte(port, byte);
    }
    deliver_queued();
}

long midi_in_lost_bytes() { return midi().lost_bytes; }
