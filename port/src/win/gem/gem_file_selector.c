/* Host file dialog and the scripted file selection used by the port checks. */
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

#include <windows.h>
#include <commdlg.h>

#include "creator.h"
#include "input.h"
#include "stubs.h"

const char *aes_last_menu_text();                 /* gem_events.c */
void *screen_window_handle();
void screen_save_cancelled();
bool gem_disk_dialog(char *path, char *file, be<short> *button, bool saving);

namespace {

/* ---- file selector: the Windows file dialog in the data folder ---- */

constexpr std::size_t path_buffer = 300;
constexpr std::size_t atari_path_size = 128;      /* the program's path buffer */
constexpr std::size_t atari_file_size = 13;       /* 8 + 3 name, dot and end */
constexpr std::size_t longest_base = 8;
constexpr std::size_t longest_extension = 3;
constexpr std::size_t longest_mask = 31;

/* `text` into a buffer of the program of `size` bytes, cut to fit */
void copy_text(char *output, std::size_t size, std::string_view text)
{
    *std::copy_n(text.begin(), std::min(text.size(), size - 1), output) = 0;
}

/* names for the file types of Creator and Notator (manual chapter 28 "Disk operations", 1) in the dialog */
std::string_view file_type_name(std::string_view mask)
{
    struct Type {
        std::string_view extension;
        std::string_view name;
    };
    static constexpr std::array<Type, 12> types{{
        {"SON", "Songs"}, {"BON", "Backup songs"}, {"PAT", "Patterns"}, {"BAT", "Backup patterns"},
        {"SEQ", "Tracks"}, {"BEQ", "Backup tracks"}, {"MID", "Standard MIDI files"}, {"BID", "Backup MIDI files"},
        {"REF", "Sync references"}, {"BEF", "Backup sync references"}, {"PRT", "Printer adaptations"},
        {"BRT", "Backup printer adaptations"},
    }};
    const std::size_t dot = mask.rfind('.');
    if (dot != std::string_view::npos) {
        const std::string extension(mask.substr(dot + 1));
        for (const Type &type : types) {
            if (_stricmp(extension.c_str(), std::string(type.extension).c_str()) == 0) {
                return type.name;
            }
        }
    }
    return "Files";
}

/* the dialog's filter: "name (mask)" NUL mask NUL ["All files (*.*)" NUL "*.*" NUL] NUL */
std::string dialog_filter(const std::string &mask)
{
    std::string filter = std::format("{} ({})", file_type_name(mask), mask);
    filter.push_back('\0');
    filter += mask;
    filter.push_back('\0');
    if (mask != "*.*") {
        filter += "All files (*.*)";
        filter.push_back('\0');
        filter += "*.*";
        filter.push_back('\0');
    }
    return filter;
}

/* the data folder as a full path without a backslash at its end */
std::string data_root()
{
    std::array<char, path_buffer> full{};
    std::string root = GetFullPathNameA(stub_data_folder(), static_cast<DWORD>(full.size()), full.data(), nullptr) != 0
                           ? std::string(full.data())
                           : std::string(stub_data_folder());
    while (!root.empty() && root.back() == '\\') {
        root.pop_back();
    }
    return root;
}

bool contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

/* test runs: the file the selector "chooses" (CREATOR_FSEL), or a cancel */
short answer_without_window(const char *path, char *file, be<short> *button)
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe): the port never changes its environment
    const char *answer = std::getenv("CREATOR_FSEL");
    if (answer != nullptr && *answer != 0) {
        copy_text(file, atari_file_size, answer);
        *button = 1;
        log_note("fsel_input {}: no window, answered {} (CREATOR_FSEL)", path, file);
        return 1;
    }
    log_note("fsel_input {}: no window, cancelled", path);
    screen_save_cancelled();
    return 1;
}

}  // namespace

/* path "C:\SONGS\*.SON", file "X.SON" (Atari); returns them chosen, button 1 = OK, 0 = Cancel */
short gem_choose_file(char *path, char *file, be<short> *button)
{
    *button = 0;
    /* step 73: the menu item that opened the selector gives the dialog's title and Open or Save */
    const std::string action = aes_last_menu_text();
    const bool saving = contains(action, "Save") || contains(action, "save") || contains(action, "Write") || contains(action, "Export");
    // Explicit script answers take priority. Windows stays the default.
    const char *mode = setting("file_selector");
    const char *answer = setting("fsel");
    if (input_available() && mode != nullptr && std::string_view(mode) == "gem" &&
        (answer == nullptr || *answer == 0) && gem_disk_dialog(path, file, button, saving)) {
        if (*button == 0) {
            screen_save_cancelled();
        }
        return 1;
    }
    if (!input_available() || screen_window_handle() == nullptr) {
        return answer_without_window(path, file, button);
    }
    const auto owner = static_cast<HWND>(screen_window_handle());
    const std::string root = data_root();
    std::string_view atari(path);
    if (atari.size() >= 2 && atari.at(1) == ':') {
        atari.remove_prefix(2);
    }
    std::string folder = root + (atari.starts_with('\\') ? "" : "\\") + std::string(atari);
    std::string mask = "*.*";
    const std::size_t last = folder.rfind('\\');
    if (last != std::string::npos) {
        mask = folder.substr(last + 1, longest_mask);
        folder.resize(last);
    }
    const std::string filter = dialog_filter(mask);
    const std::string default_extension = mask.starts_with("*.") && mask.size() > 2 && mask.at(2) != '*' ? mask.substr(2) : std::string();
    std::array<char, path_buffer> chosen{};
    copy_text(chosen.data(), chosen.size(), file);
    for (;;) {
        OPENFILENAMEA dialog = {};
        dialog.lStructSize = sizeof dialog;
        dialog.hwndOwner = owner;
        dialog.lpstrFilter = filter.c_str();
        dialog.lpstrFile = chosen.data();
        dialog.nMaxFile = static_cast<DWORD>(chosen.size());
        dialog.lpstrInitialDir = folder.c_str();
        dialog.lpstrTitle = !action.empty() ? action.c_str() : nullptr;
        dialog.lpstrDefExt = !default_extension.empty() ? default_extension.c_str() : nullptr;
        dialog.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (saving ? 0 : OFN_FILEMUSTEXIST);
        if ((saving ? GetSaveFileNameA(&dialog) : GetOpenFileNameA(&dialog)) == FALSE) {
            screen_save_cancelled();              /* cancelled (the window's close question waits no more) */
            return 1;
        }
        /* the program only knows the Atari disk (the data folder) and names of 8 + 3 characters */
        const std::string full(chosen.data());
        const std::size_t name_offset = std::min<std::size_t>(dialog.nFileOffset, full.size());
        const std::string name = full.substr(name_offset);
        const std::size_t dot = name.rfind('.');
        const std::size_t base = dot != std::string::npos ? dot : name.size();
        const std::size_t extension = dot != std::string::npos ? name.size() - dot - 1 : 0;
        const bool inside = full.size() > root.size() && _strnicmp(full.c_str(), root.c_str(), root.size()) == 0 &&
                            full.at(root.size()) == '\\' && name_offset >= root.size();
        const bool short_name = base >= 1 && base <= longest_base && extension <= longest_extension &&
                                name.find_first_of(" +,;=[]") == std::string::npos;
        if (inside && short_name) {
            const std::string directory = full.substr(root.size(), name_offset - root.size());   /* back to an Atari path */
            copy_text(path, atari_path_size, "C:" + directory + mask);
            std::string upper = name;
            std::ranges::transform(upper, upper.begin(),
                                   [](char character) { return static_cast<char>(std::toupper(static_cast<unsigned char>(character))); });
            copy_text(file, atari_file_size, upper);
            *button = 1;
            return 1;
        }
        const std::string message =
            inside ? std::format("\"{}\" is too long for Creator: use a name of up to 8 characters with an extension of up to 3.", name)
                   : std::format("Creator works only with files in its folder\n{}\n(the Atari disk C:). Copy the file there first.", root);
        MessageBoxA(owner, message.c_str(), "C-Lab Creator", MB_OK | MB_ICONINFORMATION);
        if (!inside) {
            chosen.front() = 0;
        }
    }
}
