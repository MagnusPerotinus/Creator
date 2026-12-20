/* The settings file (step 73): %APPDATA%\CreatorPort\creator.ini. Section [settings] holds what used to need
   environment variables (data folder, MIDI devices, window scale); section [window] is written by
   display.c (placement and full screen). An environment variable CREATOR_<NAME> still wins over the
   file, and test runs without a window (CREATOR_HIDDEN=1) read only the environment, so they do not depend on
   what is in the file. The first start with a window writes a commented file to fill in. */
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>

#include <windows.h>

namespace {

constexpr std::string_view settings_template =
    "; C-Lab Creator port settings. An environment variable CREATOR_<NAME> overrides an entry here.\r\n"
    "; Remove the ';' in front of an entry to use it.\r\n"
    "[settings]\r\n"
    "; Folder for songs and settings on drive C. Default: the current folder.\r\n"
    ";data=C:\\Music\\Songs\r\n"
    "; Windows MIDI output and input devices for the ports A, B, ... F: device names or numbers, '-' = none.\r\n"
    "; Desk > MIDI Ports... in the program writes these two entries.\r\n"
    "; Default: port A uses device 0 (output and input), the other ports none.\r\n"
    ";midi_out=0,1\r\n"
    ";midi_in=0\r\n"
    "; Log file of all MIDI messages sent and received.\r\n"
    ";midi_log=midi.log\r\n"
    "; 1 = each log line starts with the milliseconds since the first line (and SysEx is logged whole).\r\n"
    ";midi_log_time=1\r\n"
    "; Use the built-in GEM picker instead of the default Windows dialog.\r\n"
    ";file_selector=gem\r\n"
    "; Window scale at the start (1-8): ignores the remembered window placement.\r\n"
    ";scale=2\r\n"
    "; Metronome clicks of the ST's sound chip: 0 = silent (default 1).\r\n"
    ";sound=1\r\n"
    "\r\n";

constexpr std::size_t setting_count = 8;
constexpr std::array<std::string_view, setting_count> setting_names{"data",    "midi_out", "midi_in", "midi_log",
                                                                    "midi_log_time", "scale",   "sound", "file_selector"};

// NOLINTNEXTLINE(concurrency-mt-unsafe): the port never changes its environment
const char *environment(const std::string &name) { return std::getenv(name.c_str()); }

/* the file's path (empty without APPDATA); creates the folder, and the commented file in runs with a window */
std::string make_settings_file(bool hidden)
{
    const char *base = environment("APPDATA");
    if (base == nullptr) {
        return {};
    }
    std::string path = std::string(base) + "\\CreatorPort";
    CreateDirectoryA(path.c_str(), nullptr);
    path += "\\creator.ini";
    if (!hidden && GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::ofstream file(path, std::ios::binary);
        file << settings_template;
    }
    return path;
}

/* the [settings] entries, read once (several threads ask: program, MIDI input, window) */
struct Settings {
    bool hidden = false;
    std::string file;
    std::array<std::string, setting_count> values;

    Settings()
    {
        const char *hidden_text = environment("CREATOR_HIDDEN");
        hidden = hidden_text != nullptr && *hidden_text != 0 && *hidden_text != '0';
        file = make_settings_file(hidden);
        if (hidden || file.empty()) {
            return;
        }
        for (std::size_t index = 0; index < setting_count; index++) {
            std::array<char, MAX_PATH> value{};
            GetPrivateProfileStringA("settings", std::string(setting_names.at(index)).c_str(), "", value.data(), MAX_PATH,
                                     file.c_str());
            values.at(index) = value.data();
        }
    }
};

const Settings &settings()
{
    static const Settings loaded;                 /* (initialised once, also when several threads ask) */
    return loaded;
}

}  // namespace

bool settings_hidden_run()
{
    return settings().hidden;
}

/* the file's path; nullptr without APPDATA */
const char *settings_file()
{
    const std::string &file = settings().file;
    return file.empty() ? nullptr : file.c_str();
}

/* value of setting `name` (one of setting_names): CREATOR_<NAME> from the environment, else the file's
   [settings] entry (not in hidden runs); nullptr when neither has one */
const char *setting(const char *name)
{
    const std::string_view wanted(name);
    std::string variable = "CREATOR_";
    for (const char letter : wanted) {
        variable += static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
    }
    const char *value = environment(variable);
    if (value != nullptr) {
        return value;
    }
    const auto found = std::ranges::find(setting_names, wanted);
    if (found == setting_names.end()) {
        return nullptr;
    }
    const std::string &entry = settings().values.at(static_cast<std::size_t>(found - setting_names.begin()));
    return entry.empty() ? nullptr : entry.c_str();
}

/* writes `value` to the file's [settings] entry `name` (the MIDI Ports dialog); not in hidden runs.
   It counts from the next start: setting() keeps the values read at the start. */
bool settings_write(const char *name, const char *value)
{
    const Settings &loaded = settings();
    if (loaded.hidden || loaded.file.empty()) {
        return false;
    }
    return WritePrivateProfileStringA("settings", name, value, loaded.file.c_str()) != 0;
}
