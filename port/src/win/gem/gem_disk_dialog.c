/* Optional GEM file selector. Use a private tree for each invocation.
   Files stay on the same emulated drive C as the Windows dialog. */
#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>
#include "creator.h"
#include "gem_alert.hpp"
#include "gem_tree.hpp"
#include "resources.hpp"
#include "input.h"
#include "stubs.h"


void vdi_push();
void vdi_pop();

namespace {

using gem::node;
namespace fs = std::filesystem;
// Object indices in the selector tree (selector.inc).
constexpr int title = 1;
constexpr int directory = 3;
constexpr int selection = 5;
constexpr int parent_button = 7;    // G_BOXCHAR with character 5: go up one folder
constexpr int mask_title = 8;
constexpr int drive_a = 10;         // drive buttons A..P are objects 10..25
constexpr int drive_c = 12;
constexpr int drive_p = 25;
constexpr int first_row = 27;       // file list rows 27..35
constexpr int rows = 9;
constexpr int scroll_down = 37;
constexpr int scroll_track = 38;
constexpr int scroll_thumb = 39;
constexpr int scroll_up = 40;
constexpr int accept = 41;          // OK, the DEFAULT button
constexpr int cancel = 42;
constexpr int escape = 27;          // ASCII ESC
constexpr unsigned ascii_limit = 128;
constexpr std::size_t base_limit = 8;       // 8.3 file names
constexpr std::size_t extension_limit = 3;
constexpr std::size_t field_width = 37;     // characters shown in the directory field
constexpr std::size_t path_limit = 127;
constexpr unsigned click_delay = 400;       // double-click time in milliseconds
constexpr unsigned char folder_symbol = 7;  // character drawn in front of folder names

struct Entry {
    std::string name;
    bool folder;
};

std::string upper_name(std::string text)
{
    for (char &letter : text) {
        letter = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
    }
    return text;
}

bool legal_character(char letter)
{
    constexpr std::string_view punctuation = "!#$%&'()-@^_{}~";
    const auto byte = static_cast<unsigned char>(letter);
    return (byte < ascii_limit && std::isalnum(byte) != 0) || punctuation.find(letter) != std::string_view::npos;
}

/* True for an 8.3 name of legal characters that is not a DOS device name. */
bool valid_name(std::string_view name)
{
    const auto dot = name.find('.');
    const auto base = name.substr(0, dot);
    const auto suffix = dot == name.npos ? std::string_view{} : name.substr(dot + 1);
    if (base.empty() || base.size() > base_limit || suffix.size() > extension_limit ||
        !std::ranges::all_of(base, legal_character) || !std::ranges::all_of(suffix, legal_character)) {
        return false;
    }
    // DOS device names can refer to a device even when an extension is present.
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL") {
        return false;
    }
    return !(base.size() == 4 && (base.starts_with("COM") || base.starts_with("LPT")) &&
             std::isdigit(static_cast<unsigned char>(base.back())) != 0);
}

/* "AB.SON" becomes "AB      SON": the base padded to 8 for a "________.___" template without the dot. */
std::string formatted(std::string_view name)
{
    const auto dot = name.find('.');
    if (dot == name.npos) {
        return std::string(name);
    }
    std::string value(name.substr(0, dot));
    value.resize(base_limit, ' ');
    value += name.substr(dot + 1);
    return value;
}

/* Writes value into a TEDINFO text, cut to te_txtlen - 1 characters plus the terminating 0. */
void set_text(OBJECT *tree, int index, std::string_view value)
{
    const auto *descriptor = static_cast<TEDINFO *>(static_cast<void *>(node(tree, index).ob_spec));
    const auto capacity = static_cast<std::size_t>(descriptor->te_txtlen);
    const auto length = std::min(value.size(), capacity - 1);
    const auto field = std::span<char>(descriptor->te_ptext.get(), capacity);
    std::ranges::copy(value.substr(0, length), field.begin());
    field.first(length + 1).back() = 0;
}

struct Selector {
    OBJECT *tree;
    fs::path folder;
    std::string path;
    std::string mask;
    std::string filename;
    std::vector<Entry> entries;
    int first = 0;
    int selected = -1;
    DWORD last_click = 0;

    int last_page() const { return std::max(0, static_cast<int>(entries.size()) - rows); }

    /* Lists the folder: subfolders first, then files that match the mask ("*.EXT" or "*.*"). Hidden, system,
       reparse-point and non-ASCII or non-8.3 entries are left out. */
    bool read_folder()
    {
        entries.clear();
        selected = -1;
        first = 0;
        std::error_code error;
        fs::directory_iterator item(folder, error);
        while (!error && item != fs::directory_iterator{}) {
            const DWORD attributes = GetFileAttributesW(item->path().c_str());
            const bool is_folder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            constexpr DWORD skip = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
            const auto leaf = item->path().filename().native();
            const auto ascii = [](wchar_t letter) { return letter < ascii_limit; };
            if ((attributes & skip) == 0 && std::ranges::all_of(leaf, ascii)) {
                const auto name = upper_name(std::string(leaf.begin(), leaf.end()));
                if (valid_name(name) && (is_folder || mask == "*.*" || name.ends_with(mask.substr(1)))) {
                    entries.push_back({name, is_folder});
                }
            }
            item.increment(error);
        }
        std::ranges::sort(entries, [](const Entry &left, const Entry &right) {
            return left.folder != right.folder ? left.folder : left.name < right.name;
        });
        return !error;
    }

    /* Enters subfolder name, or goes to the parent when name is empty (not above "C:\").
       If the new folder cannot be read the old one is kept. */
    void change_folder(std::string_view name)
    {
        const auto old_path = path;
        const auto old_folder = folder;
        if (name.empty()) {
            if (path.size() <= 3) {
                return;
            }
            path.resize(path.rfind('\\', path.size() - 2) + 1);
            folder = folder.parent_path();
        } else {
            if (path.size() + name.size() + 1 + mask.size() > path_limit) {
                return;
            }
            path += std::string(name) + "\\";
            folder /= name;
        }
        if (!read_folder()) {
            folder = old_folder;
            path = old_path;
            read_folder();
        }
    }

    /* Fills in the fields and list rows, sizes and places the scroll thumb, and redraws the whole dialog. */
    void draw(bool cursor) const
    {
        auto label = path + mask;
        if (label.size() > field_width) { // too long: show the end of the path
            label.erase(0, label.size() - field_width);
        }
        set_text(tree, directory, label);
        set_text(tree, selection, formatted(filename));
        for (int line = 0; line < rows; ++line) {
            const auto index = static_cast<std::size_t>(first + line);
            std::string text = " ";
            if (index < entries.size()) {
                const Entry &entry = entries.at(index);
                text.front() = entry.folder ? folder_symbol : ' ';
                text += formatted(entry.name);
            }
            set_text(tree, first_row + line, text);
            gem::set_state(node(tree, first_row + line), gem::state_selected, first + line == selected);
        }
        auto &thumb = node(tree, scroll_thumb);
        const int height = node(tree, scroll_track).ob_height;
        const int size = std::max(rows, static_cast<int>(entries.size()));
        thumb.ob_height = static_cast<short>(std::max(gem::cell_height, height * rows / size));
        thumb.ob_y = static_cast<short>((height - thumb.ob_height) * first / std::max(1, last_page()));
        objc_draw(tree, 0, gem::draw_depth, 0, 0, gem::screen_width, gem::screen_height);
        if (cursor) {
            draw_cursor();
        }
        screen_invalidate();
    }

    /* Draws the text cursor as a vertical XOR line in the selection field. Characters after the dot sit
       behind the 8-character base of the template. */
    void draw_cursor() const
    {
        be<short> left{}, top{};
        objc_offset(tree, selection, &left, &top);
        constexpr int margin = 3;
        const int column = static_cast<int>(filename.size());
        const int position = column + (filename.find('.') != filename.npos ? static_cast<int>(base_limit) -
                                        static_cast<int>(filename.find('.')) : 0);
        std::array<be<short>, 4> points{};
        points.at(0) = static_cast<short>(left + gem::cell_width * position);
        points.at(2) = points.front();
        points.at(1) = static_cast<short>(top - margin);
        points.back() = static_cast<short>(top + gem::cell_height + margin - 1);
        vdi_push();
        vsl_type(0, 1);   // solid line
        vswr_mode(0, 3);  // MD_XOR
        v_pline(0, 2, points.data());
        vdi_pop();
    }

    /* Applies a typed key to the file name. Typing after a list selection, or over a name that is only an
       extension, starts a new name. Letters are upper-cased; the 8.3 limits are kept. */
    void edit(char key)
    {
        if (selected >= 0 || filename.starts_with('.')) {
            filename.clear();
            selected = -1;
        }
        if (key == '\b') {
            if (!filename.empty()) {
                filename.pop_back();
            }
            return;
        }
        const auto dot = filename.find('.');
        if (key == '.' && dot == filename.npos && !filename.empty()) {
            filename += '.';
        } else if (legal_character(key)) {
            const bool space = dot == filename.npos ? filename.size() < base_limit :
                                                      filename.size() - dot - 1 < extension_limit;
            if (space) {
                filename += static_cast<char>(std::toupper(static_cast<unsigned char>(key)));
            }
        }
    }

    /* Handles a mouse click. Returns accept or cancel when the dialog should close (a double click on a file
       counts as OK), otherwise 0. A click on the track moves one page. */
    int click(int mouse_x, int mouse_y)
    {
        const int hit = objc_find(tree, 0, gem::draw_depth, static_cast<short>(mouse_x), static_cast<short>(mouse_y));
        if (hit == cancel || hit == accept) {
            return hit;
        }
        if (hit == parent_button) {
            change_folder({});
        } else if (hit == scroll_up || hit == scroll_down) {
            first = std::clamp(first + (hit == scroll_up ? -1 : 1), 0, last_page());
        } else if (hit == scroll_track) {
            be<short> left{}, top{};
            objc_offset(tree, scroll_thumb, &left, &top);
            first = std::clamp(first + (mouse_y < top ? -rows : rows), 0, last_page());
        } else if (hit >= first_row && hit < first_row + rows) {
            const int index = first + hit - first_row;
            if (index < static_cast<int>(entries.size())) {
                const Entry entry = entries.at(static_cast<std::size_t>(index));
                if (entry.folder) {
                    change_folder(entry.name);
                } else {
                    const DWORD now = GetTickCount();
                    const bool twice = selected == index && now - last_click <= click_delay;
                    filename = entry.name;
                    selected = index;
                    last_click = now;
                    return twice ? accept : 0;
                }
            }
        }
        return 0;
    }

    /* Runs the dialog until OK with a usable name (true) or Cancel/Escape (false). A name without a dot gets
       the mask's extension. A folder name is not accepted. When loading, an invalid name shows an alert. */
    bool choose(bool saving)
    {
        for (;;) {
            draw(true);
            int mouse_x = 0;
            int mouse_y = 0;
            int key = 0;
            if (!screen_wait_input(&mouse_x, &mouse_y, &key) || key == escape) {
                return false;
            }
            const int action = key == 0 ? click(mouse_x, mouse_y) : (key == '\r' ? accept : 0);
            if (action == cancel) {
                return false;
            }
            if (action == accept) {
                if (filename.empty() && saving) {
                    // Save Song retries an empty base with the extension filled in.
                    // Other save paths would write a bare extension. Cancel those.
                    if (mask != "*.SON") {
                        return false;
                    }
                    filename = mask.substr(1);
                    continue;
                }
                std::string chosen = filename;
                if (!chosen.empty() && chosen.find('.') == chosen.npos && mask != "*.*") {
                    chosen += mask.substr(1);
                }
                if (valid_name(chosen) && !chosen.ends_with('.')) {
                    const auto attributes = GetFileAttributesW((folder / chosen).c_str());
                    if (attributes != INVALID_FILE_ATTRIBUTES &&
                        (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
                        continue;
                    }
                    filename = chosen;
                    gem::set_state(node(tree, accept), gem::state_selected, true);
                    draw(false);
                    return true;
                }
                if (!saving) {
                    gem::set_state(node(tree, accept), gem::state_selected, true);
                    draw(false);
                    form_alert(1, "[1][FILE NOT FOUND][Cancel]");
                    gem::set_state(node(tree, accept), gem::state_selected, false);
                }
            } else if (key != 0) {
                edit(static_cast<char>(key));
            }
        }
    }
};

} // namespace

/* GEM-style file selector for path ("C:\...\*.EXT") and file. Returns false when it cannot be used (not drive
   C, bad mask or folder), so the caller falls back; otherwise true, with *button = 1 and path/file updated on OK. */
bool gem_disk_dialog(char *path, char *file, be<short> *button, bool saving)
{
    gem::Resources resource(gem::Library::selector);
    OBJECT *tree = resource.tree(0);
    const std::string filter = upper_name(path);
    const auto separator = filter.rfind('\\');
    if (!tree || !filter.starts_with("C:\\") || filter.size() > path_limit ||
        !filter.substr(separator + 1).starts_with("*.")) {
        return false;
    }
    Selector view{tree, stub_data_folder(), filter.substr(0, separator + 1), filter.substr(separator + 1), upper_name(file), {}};
    for (const auto &part : fs::path(view.path.substr(3))) {
        if (!part.empty()) {
            view.folder /= part;
            if (!valid_name(part.string()) || (GetFileAttributesW(view.folder.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                return false;
            }
        }
    }
    // Creator supplies space-padded pattern names in an 8.3 field.
    const auto dot = view.filename.find('.');
    if (dot != view.filename.npos) {
        const auto base = view.filename.substr(0, dot);
        const auto length = base.find_last_not_of(' ') + 1;
        view.filename.erase(length, dot - length);
    }
    if (!view.read_folder()) {
        return false;
    }
    be<short> left{}, top{}, width{}, height{};
    form_center(tree, &left, &top, &width, &height);
    set_text(tree, title, "FILE SELECTOR");
    set_text(tree, mask_title, view.mask);
    for (int drive = drive_a; drive <= drive_p; ++drive) {
        gem::set_state(node(tree, drive), gem::state_selected, drive == drive_c);
        gem::set_state(node(tree, drive), gem::state_disabled, drive > drive_c);
    }
    log_note("GEM file selector {} with {} entries", path, view.entries.size());
    if (view.choose(saving)) {
        const auto new_path = view.path + view.mask;
        *std::ranges::copy(new_path, path).out = 0;
        *std::ranges::copy(view.filename, file).out = 0;
        *button = 1;
    }
    return true;
}
