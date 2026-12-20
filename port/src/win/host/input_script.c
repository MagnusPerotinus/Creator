/* CREATOR_INPUT_SCRIPT=file (test runs without a window): input from a script, one command per line -
   wait ms | move x y | press x y | release x y | click x y | key scan<<8|char (hex) | shot file.bmp |
   shotcrt file.bmp w h | dump file (song memory from song_base to events_end) | dumploader file |
   watch hex-offset (song memory byte: every write is logged with its return chain) | watchaddr hex-address |
   peek hex-address (logs the word there) | poke hex-address hex-word | trace n (the next n VDI calls) |
   menu text (chooses a menu item) | midiin port hex-bytes | button n x y (n: 1 left, 2 right, 3 both, 0 released) |
   startup | menuwait text | loadsong | savesong new | savesong backup (wait for the main page) |
   menuclick title-x item-x item-y object [wait|disabled] |
   shift hex (Kbshift bits: 4 Control, 8 Alternate) | quit. Lines starting with # are comments. */
#include <windows.h>

#include <cstdlib>
#include <fstream>
#include <ios>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "creator.h"
#include "input.h"
#include "script_wait.h"
#include "stubs.h"

bool song_memory_dump(const char *path);                          /* song_memory.c */
void startup_watch_writes(void *address) __attribute__((weak));   /* startup.c (not in the unit tests) */
LOADER_VARS *loader_variables();
int screen_write_bmp(const char *path);                           /* screen_window.c */
const unsigned char *screen_shown();                              /* screen_window.c */
bool display_write_crt_bmp(const char *path, const unsigned char *screen, int width, int height);   /* display.c */
void aes_request_menu(const char *text);                          /* gem_events.c */
void midi_in_test_bytes(int port, const unsigned char *bytes, int length);   /* midi_devices.c */
void vdi_trace_start(int calls);                                  /* gem_vdi.c */

namespace {

constexpr int click_milliseconds = 50;
constexpr std::size_t midi_bytes_limit = 64;

/* peek/poke address: low memory, the loader's variables (0x40000-0x4BFFF) or program memory */
unsigned char *script_address(std::uint32_t address)
{
    if (address >= loader_base && address < loader_base + loader_size) {
        return loader_address(address);
    }
    if (address < ATARI_SYSVARS_SIZE) {
        return &atari_sysvars[address];  // NOLINT(cppcoreguidelines-pro-bounds-constant-array-index): checked against the size
    }
    return static_cast<unsigned char *>(ATARI_PTR(address));
}

std::uint32_t read_hex(std::istringstream &words)
{
    std::uint32_t value = 0;
    words >> std::hex >> value >> std::dec;
    return value;
}

void log_result(bool succeeded, std::string_view done, const std::string &file)
{
    if (succeeded) {
        log_note("script: {} {}", done, file);
    } else {
        log_note("script: cannot write {}", file);
    }
}

class Script {
public:
    void run(const std::string &line)
    {
        std::istringstream words(line);
        std::string command;
        if (!(words >> command) || command.front() == '#') {
            return;
        }
        if (command == "wait") {
            int milliseconds = 0;
            if (words >> milliseconds) {
                Sleep(static_cast<DWORD>(milliseconds));
            }
        } else if (command == "menuclick") {
            click_menu(words);
        } else if (command == "startup" || command == "menuwait" || command == "loadsong" || command == "savesong") {
            run_synchronized(command, words);
        } else if (command == "move" || command == "press" || command == "release" || command == "click") {
            if (!(words >> mouse_x_ >> mouse_y_)) {
                return;
            }
            if (command == "move") {
                input_test_event(input_move, 0, mouse_x_, mouse_y_);
            }
            if (command == "press" || command == "click") {
                input_test_event(input_button, 1, mouse_x_, mouse_y_);
            }
            if (command == "click") {
                Sleep(click_milliseconds);
            }
            if (command == "release" || command == "click") {
                input_test_event(input_button, 0, mouse_x_, mouse_y_);
            }
        } else if (command == "button") {           /* 1 left, 2 right, 3 both, 0 up */
            int buttons = 0;
            if (words >> buttons >> mouse_x_ >> mouse_y_) {
                input_test_event(input_button, buttons, mouse_x_, mouse_y_);
            }
        } else if (command == "key") {
            input_test_event(input_key, static_cast<int>(read_hex(words)), mouse_x_, mouse_y_);
        } else if (command == "shift") {            /* Kbshift bits held from now on */
            input_set_shift(static_cast<int>(read_hex(words)));
        } else {
            run_tool(command, words);
        }
    }

private:
    static constexpr unsigned timeout_ms = 10000;

    static void expect_menu_action(script_action expected)
    {
        const char *error = nullptr;
        if (script_wait(timeout_ms, &error) != expected) {
            log_note("script: menuclick failed at {}", error != nullptr ? error : "unexpected action");
            std::quick_exit(1);
        }
    }

    /* menuclick: point at the title, then the item, then click it; each step waits until the AES
       (script_wait.c) reports that it got there, and any other outcome ends the run with exit code 1. */
    void click_menu(std::istringstream &words)
    {
        constexpr int title_y = 8;                  /* a row inside the menu bar */
        int title_x = 0;
        int item = 0;
        std::string option;
        std::string extra;
        if (!(words >> title_x >> mouse_x_ >> mouse_y_ >> item) || item <= 0 ||
            ((words >> option) && option != "wait" && option != "disabled") || words >> extra) {
            log_note("script: invalid menuclick arguments");
            std::quick_exit(1);
        }
        script_click_mode mode = script_select;
        if (option == "disabled") {
            mode = script_disabled;
        } else if (option == "wait") {
            mode = script_finish;
        }
        script_begin_click(item, mode);
        input_test_event(input_move, 0, title_x, title_y);
        input_wake();
        expect_menu_action(script_move_item);
        input_test_event(input_move, 0, mouse_x_, mouse_y_);
        input_wake();
        expect_menu_action(script_click_item);
        input_test_event(input_button, 1, mouse_x_, mouse_y_);
        Sleep(click_milliseconds);
        input_test_event(input_button, 0, mouse_x_, mouse_y_);
        expect_menu_action(script_ready);
        log_note("script: {} menu item {}", mode == script_disabled ? "disabled" : "selected", item);
    }

    /* startup, menuwait, loadsong, savesong: start the operation and answer what the program asks for
       (close the NOTEPAD, confirm the backup) until script_wait reports it ready. */
    void run_synchronized(const std::string &command, std::istringstream &words)
    {
        script_operation operation = script_startup;
        std::string item;
        const char *argument = "main";
        if (command == "menuwait") {
            operation = script_menu;
            std::getline(words >> std::ws, item);
            argument = item.c_str();
        } else if (command == "loadsong" || command == "savesong") {
            // NOLINTNEXTLINE(concurrency-mt-unsafe): the hidden process has a fixed selector answer
            argument = std::getenv("CREATOR_FSEL");
            if (command == "loadsong") {
                operation = script_load;
                item = "Load Song";
            } else {
                std::string mode;
                words >> mode;
                if (mode != "backup" && mode != "new") {
                    log_note("script: invalid savesong mode");
                    std::quick_exit(1);
                }
                operation = mode == "backup" ? script_save_backup : script_save_new;
                item = "Save Song";
            }
        }
        std::string extra;
        if (words >> extra) {
            log_note("script: invalid {} arguments", command);
            std::quick_exit(1);
        }
        script_begin(operation, argument);
        if (!item.empty() && argument != nullptr && *argument) {
            aes_request_menu(item.c_str());
            input_wake();
        }
        constexpr int exit_x = 527;                 /* where the script clicks to close the NOTEPAD */
        constexpr int exit_y = 353;
        constexpr int return_key = 0x1C0D;          /* scan code 0x1C, ASCII CR */
        const char *error = nullptr;
        for (;;) {
            switch (script_wait(timeout_ms, &error)) {
            case script_press_exit:
                mouse_x_ = exit_x;
                mouse_y_ = exit_y;
                input_test_event(input_move, 0, mouse_x_, mouse_y_);
                input_test_event(input_button, 1, mouse_x_, mouse_y_);
                break;
            case script_release_exit:
                input_test_event(input_button, 0, mouse_x_, mouse_y_);
                log_note("script: NOTEPAD closed");
                break;
            case script_confirm_backup:
                input_test_event(input_key, return_key, mouse_x_, mouse_y_);
                break;
            case script_ready:
                log_note("script: ready {} {}", command, argument);
                return;
            case script_move_item:
            case script_click_item:
            case script_failed:
                log_note("script: {} failed at {}", command, error != nullptr ? error : "unexpected action");
                std::quick_exit(1);
            }
        }
    }

    static void run_tool(const std::string &command, std::istringstream &words)
    {
        std::string file;
        if (command == "shot" && words >> file) {
            log_result(screen_write_bmp(file.c_str()) != 0, "screenshot", file);
        } else if (command == "shotcrt") {          /* the CRT filter's picture at w x h */
            int width = 0;
            int height = 0;
            if (words >> file >> width >> height) {
                log_result(display_write_crt_bmp(file.c_str(), screen_shown(), width, height), "CRT screenshot", file);
            }
        } else if (command == "dump" && words >> file) {
            log_result(song_memory_dump(file.c_str()), "song memory written to", file);
        } else if (command == "dumploader" && words >> file) {   /* 0x40000-0x4BFFF */
            std::ofstream out(file, std::ios::binary);
            const auto &memory = loader_memory();
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes char
            out.write(reinterpret_cast<const char *>(memory.data()), static_cast<std::streamsize>(memory.size()));
            log_result(static_cast<bool>(out), "loader memory written to", file);
        } else if (command == "watch" && startup_watch_writes != nullptr) {
            auto *song = static_cast<unsigned char *>(static_cast<void *>(loader_variables()->song_base));
            // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): an offset in song memory
            startup_watch_writes(&song[read_hex(words)]);
        } else if (command == "watchaddr" && startup_watch_writes != nullptr) {
            startup_watch_writes(script_address(read_hex(words)));   /* Atari address (loader, low memory, program) */
        } else if (command == "peek") {             /* word at an Atari address */
            const std::uint32_t address = read_hex(words);
            log_note("script: peek 0x{:06X} = 0x{:04X}", address, be_read16(script_address(address)));
        } else if (command == "poke") {             /* word at an Atari address */
            const std::uint32_t address = read_hex(words);
            const auto value = static_cast<std::uint16_t>(read_hex(words));
            be_write16(script_address(address), value);
            log_note("script: poke 0x{:06X} = 0x{:04X}", address, value);
        } else if (command == "trace") {            /* log the next n VDI calls */
            int calls = 0;
            if (words >> calls) {
                vdi_trace_start(calls);
                log_note("script: trace {}", calls);
            }
        } else if (command == "menu") {             /* choose a menu item */
            std::string text;
            std::getline(words >> std::ws, text);
            aes_request_menu(text.c_str());
        } else if (command == "midiin") {           /* port (0 = A) + hex bytes */
            int port = 0;
            words >> port;
            std::vector<unsigned char> bytes;
            unsigned value = 0;
            while (bytes.size() < midi_bytes_limit && words >> std::hex >> value) {
                bytes.push_back(static_cast<unsigned char>(value));
            }
            midi_in_test_bytes(port, bytes.data(), static_cast<int>(bytes.size()));
            log_note("script: midiin {}, {} bytes", port, bytes.size());
        } else if (command == "quit") {
            log_note("script: quit");
            // Script workers must not destroy shared objects while the UI or timer still uses them.
            std::quick_exit(0);
        }
    }

    int mouse_x_ = 320;
    int mouse_y_ = 200;
};

void run_script(const std::string &path)
{
    std::ifstream file(path);
    if (!file) {
        log_note("input script {} not found", path);
        return;
    }
    Script script;
    std::string line;
    while (std::getline(file, line)) {
        script.run(line);
    }
}

}  // namespace

void input_script_start(const char *path)
{
    script_wait_enable();
    input_test_start();
    std::thread(run_script, std::string(path)).detach();
}
