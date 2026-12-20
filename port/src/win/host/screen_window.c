/* The ST screen in a Windows window. The program draws into ST-format screen memory: 640x400,
   one plane, 80 bytes per line, bit 7 of a byte = leftmost pixel, 1 = black - the layout of a Windows
   1-bit top-down bitmap with a white/black palette. display.c scales and paints each frame.
   Which memory is shown follows XBIOS Setscreen (the program flips between two screens).

   The window runs in its own thread and is redrawn 50 times a second; display.c places the picture. Closing
   it asks whether to save the song first; the title shows the song file loaded or saved last.
   Test runs: CREATOR_HIDDEN=1 creates no window (nothing on top, no focus taken); CREATOR_SCREENSHOT=file.bmp
   writes the shown screen to a BMP file when the program ends; CREATOR_INPUT_SCRIPT runs an input script
   (input_script.c). Mouse and keys go to the input queue (input_queue.c). */
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include "creator.h"
#include "st_screen.h"
#include "input.h"
#include "tutorial.hpp"
#include "st_cursor.hpp"
#include "stubs.h"

/* display.c: picture placement, CRT filter, full screen, saved window placement */
void display_paint(HDC device_context, RECT client, const unsigned char *screen, bool invert);
bool display_map_mouse(RECT client, int pixel_x, int pixel_y, int *x_position, int *y_position);
POINT display_unmap(RECT client, int x_position, int y_position);
RECT display_start_rect(DWORD style, bool *maximized, bool *start_full);
void display_save(HWND window);
void display_show(HWND window, bool maximized, bool start_full);
void display_monitor_changed(HWND window, const RECT *suggested);
void display_toggle_full_screen(HWND window);
bool display_full_screen();
void display_dpi_aware();
void aes_request_menu(const char *text);           /* gem_events.c */
void input_script_start(const char *path);         /* input_script.c */
void midi_ports_dialog(HWND owner);                /* midi_ports_dialog.c */
int screen_write_bmp(const char *path);

namespace {

constexpr int screen_width = 640;
constexpr int screen_height = 400;
constexpr int line_bytes = screen_width / 8;
constexpr std::size_t screen_bytes = std::size_t{line_bytes} * screen_height;
constexpr const char *window_title = "C-Lab Creator";
constexpr const char *window_class = "CreatorScreen";
constexpr UINT_PTR menu_full_screen = 0x1020;      /* system menu entries (multiples of 16) */
constexpr UINT_PTR menu_tutorial = 0x1030;
constexpr UINT message_tutorial = WM_APP + 5;
constexpr UINT message_cursor = WM_APP + 6;       /* apply the current GEM shape on the window thread */
constexpr UINT message_title = WM_APP + 1;         /* lparam: a new[] title text (taken over) */
constexpr UINT message_close_now = WM_APP + 2;     /* the song was saved after the close question */
constexpr UINT message_save_failed = WM_APP + 3;   /* "Save Song" could not be started */
constexpr UINT message_midi_ports = WM_APP + 4;    /* Desk > MIDI Ports... was chosen */
constexpr UINT frame_milliseconds = 20;            /* redraw 50 times a second */
constexpr int hide_cursor = 256;                   /* graf_mouse M_OFF / M_ON */
constexpr int show_cursor = 257;

/* Kbshift bits */
constexpr int right_shift = 1;
constexpr int left_shift = 2;
constexpr int control_key = 4;
constexpr int alternate_key = 8;
constexpr int shift_keys = right_shift | left_shift;

constexpr LPARAM repeat_flag = LPARAM{1} << 30;    /* WM_KEYDOWN: the key was already down */
constexpr LPARAM extended_flag = LPARAM{1} << 24;
constexpr int scan_shift = 16;

struct WindowState {
    std::atomic<unsigned char *> shown{ &st_screen[0] };
    std::atomic<HWND> handle{ nullptr };
    std::atomic<bool> close_after_save{ false };
    std::atomic<int> cursor_shape{ 0 };
    std::atomic<bool> cursor_hidden{ false };
    int keyboard_buttons = 0;                      /* Alternate + Insert / Clr Home (window thread only) */
};

WindowState &window_state()
{
    static WindowState state;
    return state;
}

HWND window() { return window_state().handle.load(); }

/* bit 0 = white, bit 1 = black, as on the ST */
struct ScreenFormat {
    BITMAPINFOHEADER header;
    std::array<RGBQUAD, 2> colors;
};
constexpr BYTE white = 0xFF;
const ScreenFormat screen_format = {
    { sizeof(BITMAPINFOHEADER), screen_width, -screen_height, 1, 1, BI_RGB, 0, 0, 0, 2, 2 },
    { { { white, white, white, 0 }, { 0, 0, 0, 0 } } },
};

int pointer_shape()
{
    return window_state().cursor_hidden ? -1 : window_state().cursor_shape.load();
}

int shift_bits()                                    /* Kbshift: 1 right shift, 2 left shift, 4 Control, 8 Alternate */
{
    return (GetKeyState(VK_RSHIFT) < 0 ? right_shift : 0) | (GetKeyState(VK_LSHIFT) < 0 ? left_shift : 0) |
           (GetKeyState(VK_CONTROL) < 0 ? control_key : 0) | (GetKeyState(VK_MENU) < 0 ? alternate_key : 0);
}

constexpr int low_byte_mask = 0xFF;
constexpr int st_scan_mask = 0x7F;
constexpr unsigned st_scan_shift = 8;             /* a key for the program: scan << st_scan_shift | ASCII */
constexpr WPARAM system_command_mask = 0xFFF0;    /* WM_SYSCOMMAND: the low four bits are Windows' own */
int scan_of(LPARAM lparam) { return static_cast<int>((lparam >> scan_shift) & low_byte_mask); }

/* WM_CHAR of keys st_key already sent (keypad digits and operators, keypad Enter) */
bool sent_by_keydown(LPARAM lparam)
{
    constexpr int keypad_divide = 0x35;
    constexpr int keypad_enter = 0x1C;
    constexpr int keypad_first = 0x47;
    constexpr int keypad_last = 0x53;
    constexpr int keypad_multiply = 0x37;
    const int scan = scan_of(lparam);
    if ((lparam & extended_flag) != 0) {
        return scan == keypad_divide || scan == keypad_enter;
    }
    return (scan >= keypad_first && scan <= keypad_last) || scan == keypad_multiply;
}

/* The ST's keyboard mouse (TOS, manual 3.1): Alternate + arrows move the pointer 8 pixels (1 with Shift),
   Alternate + Insert / Clr Home are the left / right button. Returns true when the key was used. */
bool keyboard_mouse(HWND handle, WPARAM key, bool down)
{
    constexpr int big_step = 8;
    int &held = window_state().keyboard_buttons;
    const int button = key == VK_INSERT ? 1 : key == VK_HOME ? 2 : 0;
    MouseState mouse = input_mouse();
    if (button != 0 && (down || (held & button) != 0)) {
        if (down == ((held & button) != 0)) {
            return true;                           /* auto-repeat */
        }
        held ^= button;
        const int buttons = (mouse.buttons & ~button) | (held & button);
        input_set_buttons(buttons);
        input_from_window(input_button, buttons);
        return true;
    }
    if (!down || (key != VK_LEFT && key != VK_RIGHT && key != VK_UP && key != VK_DOWN)) {
        return false;
    }
    const int step = (mouse.shift & shift_keys) != 0 ? 1 : big_step;
    const int x_position = std::clamp(mouse.x_position + (key == VK_LEFT ? -step : key == VK_RIGHT ? step : 0), 0, screen_width - 1);
    const int y_position = std::clamp(mouse.y_position + (key == VK_UP ? -step : key == VK_DOWN ? step : 0), 0, screen_height - 1);
    RECT client{};
    GetClientRect(handle, &client);
    POINT point = display_unmap(client, x_position, y_position);
    ClientToScreen(handle, &point);
    SetCursorPos(point.x, point.y);                /* the WM_MOUSEMOVE that follows sets the position */
    return true;
}

void post_title(const std::string &title)
{
    if (window() == nullptr) {
        return;
    }
    auto text = std::make_unique<char[]>(title.size() + 1);   // NOLINT(cppcoreguidelines-avoid-c-arrays): handed to the window thread
    title.copy(text.get(), title.size());
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): message parameter
    if (PostMessage(window(), message_title, 0, reinterpret_cast<LPARAM>(text.get())) != 0) {
        static_cast<void>(text.release());          /* the window procedure deletes it */
    }
}

/* ---- window messages ---- */

LRESULT on_mouse(HWND handle, UINT message, WPARAM wparam, LPARAM lparam)
{
    RECT client{};
    GetClientRect(handle, &client);
    int x_position = 0;
    int y_position = 0;
    /* letterbox: a point outside the picture is clamped to its edge */
    display_map_mouse(client, static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam)), &x_position,
                      &y_position);
    input_set_mouse(x_position, y_position);
    const int buttons = ((wparam & MK_LBUTTON) != 0 ? 1 : 0) | ((wparam & MK_RBUTTON) != 0 ? 2 : 0) |
                        window_state().keyboard_buttons;
    input_set_shift(shift_bits());
    if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) {
        SetCapture(handle);
    }
    if (buttons == 0) {
        ReleaseCapture();
    }
    if (buttons != input_mouse().buttons) {
        input_set_buttons(buttons);
        input_from_window(input_button, buttons);
    } else {
        input_wake();                              /* movement wakes waiting rectangle events */
    }
    return 0;
}

int st_key_of(WPARAM key, LPARAM lparam);

LRESULT on_key_down(HWND handle, UINT message, WPARAM wparam, LPARAM lparam)
{
    const int shift = shift_bits();
    input_set_shift(shift);
    if (message == WM_SYSKEYDOWN && wparam == VK_F4) {
        return DefWindowProc(handle, message, wparam, lparam);   /* Alt+F4 closes the window */
    }
    if (message == WM_SYSKEYDOWN && wparam == VK_RETURN) {      /* Alt+Enter: full screen */
        if ((lparam & repeat_flag) == 0) {
            display_toggle_full_screen(handle);
        }
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == VK_F1 && shift == control_key) {
        if ((lparam & repeat_flag) == 0) {
            input_set_shift(0);             /* the browser can receive the Ctrl key release */
            tutorial_open(handle);
        }
        return 0;
    }
    if ((shift & alternate_key) != 0 && keyboard_mouse(handle, wparam, true)) {
        return 0;
    }
    const int key = st_key_of(wparam, lparam);
    if (key >= 0) {
        input_from_window(input_key, key);
    }
    return 0;                                      /* no system menu on Alt (Alternate is an ST modifier) */
}

LRESULT on_close(HWND handle)                      /* close box, Alt+F4: offer to save the song first */
{
    const int answer = MessageBoxA(handle, "Save the song before closing Creator?\n\n"
                                   "Yes starts the program's Save Song; the window closes when the song is saved.",
                                   window_title, MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDNO) {
        DestroyWindow(handle);
    } else if (answer == IDYES) {
        window_state().close_after_save = true;
        aes_request_menu("Save Song");              /* the program's next evnt_multi chooses it */
    }
    return 0;
}

LRESULT CALLBACK window_procedure(HWND handle, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC device_context = BeginPaint(handle, &paint);
        RECT client{};
        GetClientRect(handle, &client);
        display_paint(device_context, client, window_state().shown.load(), screen_macro_recording());    /* inverted while a macro records */
        EndPaint(handle, &paint);
        return 0;
    }
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
        return on_mouse(handle, message, wparam, lparam);
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        return on_key_down(handle, message, wparam, lparam);
    case WM_SYSCHAR:
        return 0;                                  /* Alternate combinations went out in WM_SYSKEYDOWN */
    case WM_KEYUP:
    case WM_SYSKEYUP:
        input_set_shift(shift_bits());
        if (keyboard_mouse(handle, wparam, false)) {
            return 0;
        }
        return DefWindowProc(handle, message, wparam, lparam);
    case WM_CHAR:
        if (!sent_by_keydown(lparam)) {
            input_from_window(input_key, (scan_of(lparam) & st_scan_mask) << st_scan_shift | static_cast<int>(wparam & low_byte_mask));
        }
        return 0;
    case WM_TIMER:
        InvalidateRect(handle, nullptr, FALSE);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT && reinterpret_cast<HWND>(wparam) == handle) {
            st_cursor_set(handle, pointer_shape());
            return TRUE;
        }
        break;
    case message_cursor:
        st_cursor_refresh(handle, pointer_shape());
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case message_tutorial:
        tutorial_open(handle);
        return 0;
    case WM_SYSCOMMAND:
        if ((wparam & system_command_mask) == menu_tutorial) {
            tutorial_open(handle);
            return 0;
        }
        if ((wparam & system_command_mask) == menu_full_screen) {
            display_toggle_full_screen(handle);
            return 0;
        }
        break;
    case WM_INITMENUPOPUP: {
        HMENU menu = GetSystemMenu(handle, FALSE);
        CheckMenuItem(menu, menu_full_screen, MF_BYCOMMAND | (display_full_screen() ? MF_CHECKED : MF_UNCHECKED));
        break;
    }
    case WM_EXITSIZEMOVE:
        display_save(handle);
        return 0;
    case WM_SIZE:
        if (wparam == SIZE_MAXIMIZED || wparam == SIZE_RESTORED) {
            display_save(handle);
            st_cursor_refresh(handle, pointer_shape());
        }
        InvalidateRect(handle, nullptr, FALSE);
        return 0;
    case WM_DISPLAYCHANGE:
        display_monitor_changed(handle, nullptr);
        return 0;
    case WM_DPICHANGED:
        display_monitor_changed(handle, reinterpret_cast<const RECT *>(lparam));
        return 0;
    case WM_CLOSE:
        return on_close(handle);
    case message_close_now:
        DestroyWindow(handle);
        return 0;
    case message_save_failed:
        MessageBoxA(handle, "Save Song could not be started now (a dialog or an editor may be open).\n"
                    "Save the song from the File menu, then close the window again.", window_title,
                    MB_OK | MB_ICONINFORMATION);
        return 0;
    case message_midi_ports:
        midi_ports_dialog(handle);                 /* modal: the program keeps running meanwhile */
        return 0;
    case message_title: {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,cppcoreguidelines-avoid-c-arrays,performance-no-int-to-ptr)
        const std::unique_ptr<char[]> text(reinterpret_cast<char *>(lparam));
        SetWindowTextA(handle, text.get());
        return 0;
    }
    case WM_DESTROY:
        display_save(handle);
        ExitProcess(0);
    default:
        break;
    }
    return DefWindowProc(handle, message, wparam, lparam);
}

void window_thread()
{
    WNDCLASSA type{};
    type.lpfnWndProc = window_procedure;
    type.hInstance = GetModuleHandle(nullptr);
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.lpszClassName = window_class;
    type.hIcon = LoadIconA(type.hInstance, MAKEINTRESOURCEA(1));
    type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassA(&type);
    display_dpi_aware();
    const DWORD style = WS_OVERLAPPEDWINDOW;       /* resizable; the picture is letterboxed */
    bool maximized = false;
    bool start_full = false;
    const RECT rect = display_start_rect(style, &maximized, &start_full);
    HWND handle = CreateWindowA(window_class, window_title, style, rect.left, rect.top, rect.right - rect.left,
                                rect.bottom - rect.top, nullptr, nullptr, type.hInstance, nullptr);
    window_state().handle = handle;
    HMENU menu = GetSystemMenu(handle, FALSE);
    AppendMenuA(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuA(menu, MF_STRING, menu_full_screen, "Full screen\tAlt+Enter");
    AppendMenuA(menu, MF_STRING, menu_tutorial, "Creator tutorial...\tCtrl+F1");
    display_show(handle, maximized, start_full);
    st_cursor_refresh(handle, pointer_shape());
    SetTimer(handle, 1, frame_milliseconds, nullptr);
    MSG message{};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }
}

void write_screenshot()
{
    const char *path = std::getenv("CREATOR_SCREENSHOT");    // NOLINT(concurrency-mt-unsafe): read at exit
    if (path == nullptr || *path == 0) {
        return;
    }
    const bool start_up = window_state().shown.load() == static_cast<unsigned char *>(st_screen);
    if (screen_write_bmp(path) != 0) {
        log_note("screenshot {} ({})", path, start_up ? "start-up screen" : "screen set by Setscreen");
    } else {
        log_note("screenshot {}: cannot write", path);
    }
}

bool environment_set(const char *name)
{
    const char *value = std::getenv(name);           // NOLINT(concurrency-mt-unsafe): read at start-up
    return value != nullptr && *value != 0 && *value != '0';
}

}  // namespace

/* ---- keys ----
   The ST's scan codes are the PC set-1 codes for the main block, so letters, digits and punctuation come
   through WM_CHAR with their scan code. The rest is translated in WM_KEYDOWN: the ST keypad has its own codes
   (0x63-0x72; on the PC they collide with Clr/Home, the arrows and Insert, so keypad 8 was taken for cursor
   up), the PC has no Undo/Help (F11/F12), Shift+F1-F10 are 0x54-0x5D, and Alternate gives the scan code with
   ASCII 0 (Alternate+1..0, -, = are 0x78-0x83). PageUp/PageDown stand for the keypad's ( and ) keys, which the
   PC lacks. Returns scan << st_scan_shift | ascii, or -1 when WM_CHAR brings the key. */
int st_key(WPARAM key, LPARAM lparam, bool alternate, bool control, bool shift)   /* tests: key_check */
{
    constexpr int function_keys = 0x3B;
    constexpr int shifted_function_keys = 0x54;
    constexpr std::array<int, 10> numpad_scan = { 0x70, 0x6D, 0x6E, 0x6F, 0x6A, 0x6B, 0x6C, 0x67, 0x68, 0x69 };
    constexpr int keypad_first = 0x47;              /* NumLock off: PC keypad scan codes 0x47-0x53 */
    constexpr std::array<int, 13> keypad_scan = { 0x67, 0x68, 0x69, 0, 0x6A, 0x6B, 0x6C, 0, 0x6D, 0x6E, 0x6F, 0x70, 0x71 };
    constexpr std::array<char, 13> keypad_char = { '7', '8', '9', 0, '4', '5', '6', 0, '1', '2', '3', '0', '.' };
    constexpr int alternate_digits = 0x78;           /* Alternate + 1..0, -, = */
    /* the ST's key codes (scan << st_scan_shift | ASCII) and scan codes */
    constexpr int key_undo = 0x6100;
    constexpr int key_help = 0x6200;
    constexpr int keypad_open = 0x6328;
    constexpr int keypad_close = 0x6429;
    constexpr int keypad_divide = 0x652F;
    constexpr int keypad_multiply = 0x662A;
    constexpr int keypad_minus = 0x4A2D;
    constexpr int keypad_plus = 0x4E2B;
    constexpr int keypad_point = 0x712E;
    constexpr int key_delete = 0x537F;
    constexpr int keypad_enter = 0x720D;
    constexpr int alternate_space = 0x3920;
    constexpr int scan_digit_1 = 0x02;               /* the digit row: 1 .. 0, -, = */
    constexpr int scan_equals = 0x0D;
    constexpr int scan_q = 0x10;                     /* the letter rows up to / */
    constexpr int scan_slash = 0x35;
    constexpr int scan_space = 0x39;
    constexpr int keypad_last = keypad_first + static_cast<int>(keypad_scan.size()) - 1;
    const int scan = scan_of(lparam);
    const bool extended = (lparam & extended_flag) != 0;
    if (key >= VK_F1 && key <= VK_F10) {
        return ((shift ? shifted_function_keys : function_keys) + static_cast<int>(key - VK_F1)) << st_scan_shift;
    }
    switch (key) {
    case VK_F11: return key_undo;                     /* Undo */
    case VK_F12: return key_help;                     /* Help */
    case VK_PRIOR: return keypad_open;                  /* keypad ( */
    case VK_NEXT: return keypad_close;                   /* keypad ) */
    case VK_DIVIDE: return keypad_divide;
    case VK_MULTIPLY: return keypad_multiply;
    case VK_SUBTRACT: return keypad_minus;
    case VK_ADD: return keypad_plus;
    case VK_DECIMAL: return keypad_point;
    case VK_DELETE:
        if (extended) {
            return key_delete;
        }
        break;
    case VK_RETURN:
        if (extended) {
            return keypad_enter;                         /* keypad Enter */
        }
        break;
    default:
        break;
    }
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) {   /* NumLock on */
        const auto digit = static_cast<std::size_t>(key - VK_NUMPAD0);
        return numpad_scan.at(digit) << st_scan_shift | static_cast<int>('0' + digit);
    }
    if (!extended && scan >= keypad_first && scan <= keypad_last && keypad_scan.at(static_cast<std::size_t>(scan - keypad_first)) != 0) {
        const auto index = static_cast<std::size_t>(scan - keypad_first);   /* NumLock off: keypad */
        return keypad_scan.at(index) << st_scan_shift | keypad_char.at(index);
    }
    if (extended && (key == VK_HOME || key == VK_UP || key == VK_DOWN || key == VK_LEFT || key == VK_RIGHT ||
                     key == VK_INSERT)) {
        return scan << st_scan_shift;                          /* Clr/Home, arrows, Insert: the same codes as the ST */
    }
    if (alternate && scan >= scan_digit_1 && scan <= scan_equals) {
        return (alternate_digits + scan - scan_digit_1) << st_scan_shift;
    }
    if (alternate && scan >= scan_q && scan <= scan_slash) {
        return scan << st_scan_shift;                          /* Alternate + letter: ASCII 0 */
    }
    if (alternate && scan == scan_space) {
        return alternate_space;                             /* Alternate + Spacebar: macro recording (manual 3.2.1) */
    }
    if (control && key >= '0' && key <= '9') {
        return scan << st_scan_shift | static_cast<int>(key);  /* Windows sends no character for Control + digit */
    }
    return -1;                                     /* WM_CHAR brings it */
}

namespace {
int st_key_of(WPARAM key, LPARAM lparam)
{
    const int shift = shift_bits();
    return st_key(key, lparam, (shift & alternate_key) != 0, (shift & control_key) != 0, (shift & shift_keys) != 0);
}
}  // namespace

/* ---- what other files tell the window ---- */

void screen_set_physical(void *address)             /* Setscreen's physical address */
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): TOS's "no change"
    if (address != reinterpret_cast<void *>(std::intptr_t{-1}) && address != nullptr) {
        window_state().shown = static_cast<unsigned char *>(address);
    }
}

const unsigned char *screen_shown() { return window_state().shown.load(); }

void screen_invalidate()
{
    if (window() != nullptr) {
        InvalidateRect(window(), nullptr, FALSE);
    }
}

/* gemdos.c: a song file was loaded or saved - its name goes into the title bar */
void screen_song_file(const char *atari_name)
{
    const std::string_view name(atari_name);
    std::string_view file = name;
    if (const std::size_t slash = name.rfind('\\'); slash != std::string_view::npos) {
        file = name.substr(slash + 1);
    } else if (name.size() >= 2 && name.at(1) == ':') {
        file = name.substr(2);
    }
    const std::string title = std::string(file) + " - " + window_title;
    log_note("window title: {}", title);
    post_title(title);
}

/* gemdos.c: the song file written by Fcreate is closed - if the close question asked for it, close now */
void screen_song_saved()
{
    if (window_state().close_after_save && window() != nullptr) {
        PostMessage(window(), message_close_now, 0, 0);
    }
}

/* gem_windows.c: the file selector was cancelled - the save (and the close) is off */
void screen_save_cancelled() { window_state().close_after_save = false; }

/* Desk > Tutorial... opens on the window thread. */
void screen_open_tutorial()
{
    if (HWND handle = window()) {
        PostMessage(handle, message_tutorial, 0, 0);
    }
}

/* Desk > MIDI Ports...: the dialog opens in the window's thread (the program's thread goes on); runs
   without a window only log it. */
void screen_open_midi_ports()
{
    HWND handle = window();
    if (handle == nullptr) {
        log_note("MIDI Ports: no window (test run), no dialog");
        return;
    }
    PostMessage(handle, message_midi_ports, 0, 0);
}

/* gem_events.c: a menu request (aes_request_menu) was handled; when the close question's Save Song could not
   be chosen, the close is off and the user is told */
void screen_menu_request_done([[maybe_unused]] const char *text, bool found)
{
    if (!found && window_state().close_after_save) {
        window_state().close_after_save = false;
        if (window() != nullptr) {
            PostMessage(window(), message_save_failed, 0, 0);
        }
    }
}

/* Keep the selected form while GEM hides the pointer during a redraw. */
void screen_set_cursor(int shape)
{
    auto &state = window_state();
    if (shape == hide_cursor || shape == show_cursor) {
        const bool hidden = shape == hide_cursor;
        if (state.cursor_hidden.exchange(hidden) == hidden) return;
    } else {
        const int next = shape >= 0 && shape < 8 ? shape : 0;   /* GEM forms 0-7; others (USER_DEF) show the arrow */
        if (state.cursor_shape.exchange(next) == next) return;
    }
    if (HWND handle = window()) {
        PostMessage(handle, message_cursor, 0, 0);
    }
}

void *screen_window_handle() { return window(); }

/* BMP file of the shown screen (1 bit per pixel; BMP rows run bottom-up). */
int screen_write_bmp(const char *path)
{
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return 0;
    }
    constexpr WORD bitmap_magic = 0x4D42;          /* "BM" */
    BITMAPINFOHEADER info = screen_format.header;
    info.biHeight = screen_height;
    BITMAPFILEHEADER file_header{};
    file_header.bfType = bitmap_magic;
    file_header.bfOffBits = sizeof file_header + sizeof info + sizeof screen_format.colors;
    file_header.bfSize = file_header.bfOffBits + static_cast<DWORD>(screen_bytes);
    const auto write = [&file](const void *bytes, std::size_t size) {
        file.write(static_cast<const char *>(bytes), static_cast<std::streamsize>(size));
    };
    write(&file_header, sizeof file_header);
    write(&info, sizeof info);
    write(screen_format.colors.data(), sizeof screen_format.colors);
    const std::span<const unsigned char> screen(window_state().shown.load(), screen_bytes);
    for (int line = screen_height - 1; line >= 0; line--) {
        write(screen.subspan(static_cast<std::size_t>(line) * line_bytes, line_bytes).data(), line_bytes);
    }
    return file ? 1 : 0;
}

namespace {

/* Started from the Explorer the program gets a console window of its own beside the screen window: it is let
   go. A console shared with a shell or a test run (more processes on it) stays. */
void release_own_console()
{
    std::array<DWORD, 2> processes{};
    if (GetConsoleProcessList(processes.data(), static_cast<DWORD>(processes.size())) == 1) {
        FreeConsole();
    }
}

}  // namespace

void screen_window_start()
{
    static_cast<void>(std::atexit(write_screenshot));
    static_cast<void>(std::at_quick_exit(write_screenshot));
    if (environment_set("CREATOR_HIDDEN")) {
        const char *script = std::getenv("CREATOR_INPUT_SCRIPT");   // NOLINT(concurrency-mt-unsafe): read at start-up
        if (script != nullptr && *script != 0) {
            input_script_start(script);
        }
        return;
    }
    release_own_console();
    input_start_window();
    std::thread(window_thread).detach();
}
