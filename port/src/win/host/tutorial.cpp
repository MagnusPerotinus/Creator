// The HTML is identical to docs/Creator-Tutorial.html. Opening it does
// not need the checkout, a running server or the user's song folder.
#include "tutorial.hpp"
#include <shellapi.h>
#include <array>
#include <filesystem>
#include <system_error>

namespace {
namespace fs = std::filesystem;
constexpr wchar_t filename[] = L"Creator-Tutorial.html";

// Writes the embedded guide to a new file (CREATE_NEW: never overwrites); a partial file is deleted.
bool save_html(const fs::path &path)
{
    // Resource 301 is RT_RCDATA (type 10); CMakeLists.txt embeds docs/Creator-Tutorial.html under that id.
    const HRSRC info = FindResourceW(nullptr, MAKEINTRESOURCEW(301), MAKEINTRESOURCEW(10));
    if (!info) return false;
    const DWORD size = SizeofResource(nullptr, info);
    const auto resource = LoadResource(nullptr, info);
    const void *html = resource ? LockResource(resource) : nullptr;
    if (!html || !size) return false;

    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, html, size, &written, nullptr) && written == size;
    if (!CloseHandle(file) || !ok) {
        DeleteFileW(path.c_str());
        return false;
    }
    return true;
}

int open_html(HWND owner)
{
    // Do not open an existing HTML file from a song folder. Publish the
    // complete embedded document in the user's local application cache.
    // It is written to a unique temporary name first and then renamed, so a
    // browser never sees a half-written file.
    std::array<wchar_t, 32768> base{};
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", base.data(), base.size());
    if (length && length < base.size()) {
        const auto dir = fs::path(base.data()) / L"CreatorPort" / L"Help";
        std::error_code error;
        fs::create_directories(dir, error);
        const auto target = dir / filename;
        const auto stage = dir / (L"guide-" + std::to_wstring(GetCurrentProcessId()) +
                                   L"-" + std::to_wstring(GetTickCount64()) + L".tmp");
        if (!error && save_html(stage)) {
            if (MoveFileExW(stage.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                if (reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", target.c_str(), nullptr,
                                                            nullptr, SW_SHOWNORMAL)) > 32)
                    return 0;
            } else {
                DeleteFileW(stage.c_str());
            }
        }
    }
    MessageBoxW(owner, L"Cannot open the local HTML guide. Open Creator-Tutorial.html from the "
                       L"release folder, or run creator.exe --export-tutorial in a writable folder.",
                L"Creator tutorial", MB_OK | MB_ICONWARNING);
    return 1;
}
} // namespace

// --export-tutorial: write the guide into the current folder.
int tutorial_export() { return save_html(filename) ? 0 : 1; }
// --tutorial: open the guide without starting the sequencer.
int tutorial_main() { return open_html(nullptr); }
void tutorial_open(HWND owner) { open_html(owner); }
