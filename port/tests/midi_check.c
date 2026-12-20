/* Checks MIDI out and in (src/win/host/midi_devices.c, src/win/loader/loader_midi.c) without devices: CREATOR_MIDI_OUT and
   CREATOR_MIDI_IN are "-" and CREATOR_MIDI_LOG names the log the messages go to (set by CMakeLists). */
#include <cstdio>
#include "check_midi.hpp"
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include <windows.h>
#include <mmsystem.h>

#include "creator.h"
#include "stubs.h"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"
#include "song_format.hpp"

void slots_reset();
void slots_play_tick();
void play_routine();

void midi_out_byte(int port, unsigned char byte);
void loader_send_status(unsigned char status, unsigned char port_channel);
void loader_send_byte(unsigned char byte);
void midi_all_notes_off();
void midi_set_input_routine(void (*routine)(int port, unsigned char byte));
void midi_in_test_bytes(int port, const unsigned char *bytes, int length);
HWND midi_ports_dialog_create();
std::string midi_ports_dialog_list(HWND dialog, bool input);


// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): filled by the input routine the test installs
static char received[64];
static int received_count, received_port;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

static void test_input(int port, unsigned char byte)
{
    received_port = port;
    if (received_count < (int)sizeof received) {
        received[received_count++] = (char)byte;
    }
}

static void send(int port, const unsigned char *bytes, int length)
{
    for (int index = 0; index < length; index++) {
        midi_out_byte(port, bytes[index]);
    }
}

/* CREATOR_DIALOG_SHOT=file.bmp: a picture of the MIDI Ports dialog, drawn off the screen (no focus taken) */
static void dialog_picture(const char *path)
{
    HWND dialog = midi_ports_dialog_create();
    if (dialog == nullptr) {
        return;
    }
    SetWindowLongPtrA(dialog, GWL_EXSTYLE, GetWindowLongPtrA(dialog, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    SetWindowPos(dialog, HWND_BOTTOM, -20000, -20000, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RECT frame{};
    GetWindowRect(dialog, &frame);
    const int width = frame.right - frame.left;
    const int height = frame.bottom - frame.top;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO format{};
    format.bmiHeader = { sizeof(BITMAPINFOHEADER), width, height, 1, 24, BI_RGB, 0, 0, 0, 0, 0 };
    void *pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &format, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HGDIOBJ previous = SelectObject(memory, bitmap);
    MSG message{};
    for (int round = 0; round < 20; round++) {       /* let the dialog and its controls paint */
        while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
            if (IsDialogMessageA(dialog, &message) == 0) {
                DispatchMessageA(&message);
            }
        }
        Sleep(10);
    }
    PrintWindow(dialog, memory, 0);
    GdiFlush();
    const DWORD row_bytes = ((DWORD)width * 3 + 3) & ~3UL;
    const DWORD image_bytes = row_bytes * (DWORD)height;
    BITMAPFILEHEADER file{ 0x4D42, (DWORD)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + image_bytes), 0, 0,
                           (DWORD)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) };
    std::ofstream output(path, std::ios::binary);
    output.write(static_cast<const char *>(static_cast<const void *>(&file)), sizeof file);
    output.write(static_cast<const char *>(static_cast<const void *>(&format.bmiHeader)), sizeof format.bmiHeader);
    output.write(static_cast<const char *>(pixels), static_cast<std::streamsize>(image_bytes));
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    DestroyWindow(dialog);
}

/* Reproduce STOP between a Note On and its Note Off without a timer or
   an external song. The loader releases each held note before CC 123. */
static void check_stop(const char *log_path)
{
    constexpr short first_track = 16;
    constexpr unsigned char started = 2;
    svc_0D();
    svc_17(first_track);
    const auto event = song::object(first_track).events();
    check(svc_21(event.address(), event.next().address()) == 0);
    event.set_raw(0x41900000U | song::first_bar);  /* note 65 */
    event.set_tail(0xB204);                        /* velocity 89, MIDI channel 5 */
    loader_word(loader_var::current_pattern) = 0;
    loader_long(loader_var::play_position) = song::first_bar;
    slots_reset();
    slots_play_tick();

    loader_byte(loader_var::relocate_flags) = 0;
    loader_word(loader_var::play_disabled) = 0;
    loader_byte(loader_var::run_flags) = started;
    play_routine();
    const auto log = test::read_midi_log(log_path);
    const auto start = log.find("out A 94 41 59\n");
    const auto release = log.find("out A 94 41 00\n", start);
    const auto all_off = log.find("out A B0 7B 00\n", start);
    check(start < release && release < all_off && all_off != std::string::npos);

    slots_reset();
    check(test::read_midi_log(log_path).rfind("out A 94 41 00\n") == release);
}

int main()
{
    const char *log_path = getenv("CREATOR_MIDI_LOG");
    check(log_path != nullptr);
    svc_0E();

    static const unsigned char notes[] = { 0x90, 0x3C, 0x64, 0xF8, 0x3E, 0x64 };   /* running status, clock */
    send(0, notes, sizeof notes);
    static const unsigned char sysex[] = { 0xF0, 0x41, 0x10, 0xF7 };
    send(1, sysex, sizeof sysex);
    static const unsigned char song_position[] = { 0xF2, 0x10, 0x02 };
    send(2, song_position, sizeof song_position);
    loader_send_status(0x90, 0x12);                   /* port B, channel 3 */
    loader_send_byte(0x40);
    loader_send_byte(0x7F);
    midi_all_notes_off();
    static const unsigned char program[] = { 0xC0, 0x05 };
    Midiws(1, (void *)program);                       /* XBIOS: count + 1 bytes, port A */

    static const unsigned char input_bytes[] = { 0x90, 60, 100 };   /* input: bytes reach the routine in order */
    midi_set_input_routine(test_input);
    midi_in_test_bytes(1, input_bytes, 3);
    check(received_count == 3 && received_port == 1 && (unsigned char)received[0] == 0x90 && received[2] == 100);

    const std::string contents = test::read_midi_log(log_path);
    check(!contents.empty());
    const char *text = contents.c_str();
    check(strstr(text, "out A 90 3C 64\nout A F8\nout A 90 3E 64\n") != nullptr);
    check(strstr(text, "out B F0 41 10 F7\n") != nullptr);
    check(strstr(text, "out C F2 10 02\n") != nullptr);
    check(strstr(text, "out B 92 40 7F\n") != nullptr);
    check(strstr(text, "out A B0 7B 00\n") != nullptr && strstr(text, "out F BF 7B 00\n") != nullptr);
    check(strstr(text, "out A C0 05\n") != nullptr);
    check(strstr(text, "in B 90 3C 64") != nullptr);
    int notes_off = 0;
    for (const char *found = text; (found = strstr(found, " 7B 00\n")) != nullptr; found++) {
        notes_off++;
    }
    check(notes_off == 96);                           /* 16 channels on 6 ports */

    check_stop(log_path);

    /* Desk > MIDI Ports...: device lists by name or number; nothing is sent while they are set */
    check(midi_port_device(false, 0) == -1 && midi_port_item(false, 0) == "-");   /* CREATOR_MIDI_OUT=- */
    midi_use_devices("no such device,-", "-");
    check(midi_port_device(false, 0) == -1 && midi_port_item(false, 0) == "no such device");
    check(midi_port_item(false, 1) == "-" && midi_port_item(false, 5) == "-");
    if (midiOutGetNumDevs() > 0) {                    /* a name finds its device, case ignored */
        MIDIOUTCAPSA caps = {};
        midiOutGetDevCapsA(0, &caps, sizeof caps);
        std::string name = caps.szPname;
        for (char &letter : name) {
            letter = (char)toupper((unsigned char)letter);
        }
        midi_use_devices((std::string("-, ") + name).c_str(), "-");
        check(midi_port_device(false, 1) == 0 && midi_port_device(false, 0) == -1);
        midi_use_devices("0", "-");
        check(midi_port_device(false, 0) == 0);
    }
    midi_use_devices("-,missing out", "-,-,missing in");
    HWND dialog = midi_ports_dialog_create();         /* never shown */
    check(dialog != nullptr && IsWindowVisible(dialog) == FALSE);
    if (dialog != nullptr) {                          /* a saved device that is not there is kept */
        check(midi_ports_dialog_list(dialog, false) == "-,missing out,-,-,-,-");
        check(midi_ports_dialog_list(dialog, true) == "-,-,missing in,-,-,-");
        const LRESULT entries = SendMessageA(GetDlgItem(dialog, 100), CB_GETCOUNT, 0, 0);
        check(entries == (LRESULT)midiOutGetNumDevs() + 1);   /* "(none)" and the devices */
        DestroyWindow(dialog);
    }
    const char *picture = getenv("CREATOR_DIALOG_SHOT");
    if (picture != nullptr) {
        midi_use_devices("0,-,missing out", "0");
        dialog_picture(picture);
    }
    midi_use_devices("-", "-");

    return check_result("midi_check");
}
