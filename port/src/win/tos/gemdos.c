/* GEMDOS on Windows: memory, files, drives and paths. The data folder (stub_data_folder)
   stands for the root of the Atari disk; Atari paths like C:\SONGS\X.SON map to <data folder>\SONGS\X.SON.
   File contents are passed through unchanged (Atari byte order; the program reads them as such). The
   signatures are those of the ST library (functions.h), so names and buffers arrive as plain pointers. */
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>

#include "creator.h"
#include "host_find.hpp"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"
#include "script_wait.h"
#include "stubs.h"

void screen_song_file(const char *atari_name);    /* screen_window.c */
void screen_song_saved();

namespace {

/* GEMDOS error codes */
constexpr long file_not_found = -33;              /* EFILNF */
constexpr long path_not_found = -34;              /* EPTHNF */
constexpr long access_denied = -36;               /* EACCDN */
constexpr long bad_handle = -37;                  /* EIHNDL */
constexpr long range_error = -64;                 /* ERANGE */

constexpr int handle_offset = 16;                 /* GEMDOS handles above the standard ones 0-5: CRT handle + 16 */
constexpr short drive_c = 2;                      /* drive numbers: 0 = A, 2 = C */
constexpr long drives_a_and_c = 0x5;              /* Dsetdrv's drive bit map: bits 0 (A) and 2 (C) */
constexpr unsigned mode_mask = 3;                 /* Fopen: 0 read, 1 write, 2 both */

struct GemdosState {
    short current_drive = drive_c;
    std::string current_path = "\\";
    unsigned char *disk_transfer_area = nullptr;
    long song_write_handle = -1;                  /* a song file being written (its end tells the window) */
};

GemdosState &gemdos()
{
    static GemdosState state;
    return state;
}

/* an address as the 32-bit number the program gets */
std::uint32_t address_of(const void *pointer)
{
    return st_number<std::uint32_t>(pointer);
}

/* `path` joined to `folder` with one backslash between them */
std::string join(const std::string &folder, std::string_view path)
{
    return folder + (folder.ends_with('\\') ? "" : "\\") + std::string(path);
}

std::string_view without_drive(std::string_view path)
{
    if (path.size() >= 2 && path.at(1) == ':') {
        path.remove_prefix(2);
    }
    return path;
}

/* Atari path -> Windows path in the data folder. */
std::string host_path(const char *atari)
{
    const std::string_view path = without_drive(atari);
    const std::string in_disk = path.starts_with('\\') ? std::string(path) : join(gemdos().current_path, path);
    return stub_data_folder() + in_disk;
}

long gemdos_error(int error)
{
    return error == ENOENT ? file_not_found : error == EACCES ? access_denied : path_not_found;
}

/* Song files (*.SON) put their name into the window title; the end of writing one tells the window that the
   song is saved (its close question waits for that). */
bool is_song_file(std::string_view name)
{
    constexpr std::string_view extension = ".SON";
    if (name.size() <= extension.size()) {
        return false;
    }
    const std::string ending(name.substr(name.size() - extension.size()));
    return _stricmp(ending.c_str(), extension.data()) == 0;
}

bool is_file_handle(short handle) { return handle >= handle_offset; }

/* ---- memory ---- */

/* GEMDOS hands out blocks one after another from one free area, and the program relies on it: it takes
   Malloc(4), pads, takes the big block, and later sets the song base to the 4-byte block's address so that
   song memory runs on into the big block (init_memory and layout_main_screen). So Malloc here takes blocks in order
   from one 4 MB area (even sizes); Malloc(-1) gives the free size. The program never frees.
   CREATOR_MALLOC_GUARD=1 puts an inaccessible page behind the area (a write past it stops there). */
struct MemoryArea {
    static constexpr std::size_t size = 0x400000;
    static constexpr std::size_t guard_size = 0x1000;
    // Hatari, TOS 1.04 with 4 MB: init_memory's Malloc(4) returned 0x699BA.
    // VirtualAlloc is page aligned. Preserve the low byte because set_memory_limits
    // rounds the note table down to a 256-byte boundary before computing mem_limit.
    static constexpr std::size_t first_block_offset = 0x699BA & 0xFF;
    std::span<unsigned char> bytes;               /* the area and the guard page behind it */
    std::size_t used = first_block_offset;

    MemoryArea()
    {
        void *area = VirtualAlloc(nullptr, size + guard_size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (area == nullptr) {
            return;
        }
        bytes = std::span<unsigned char>(static_cast<unsigned char *>(area), size + guard_size);
        // NOLINTNEXTLINE(concurrency-mt-unsafe): the port never changes its environment
        if (std::getenv("CREATOR_MALLOC_GUARD") != nullptr) {
            DWORD old = 0;
            VirtualProtect(bytes.subspan(size).data(), guard_size, PAGE_NOACCESS, &old);
        }
    }
};

MemoryArea &memory_area()
{
    static MemoryArea area;
    return area;
}

}  // namespace

void *Malloc(long size)
{
    MemoryArea &area = memory_area();
    const long free_size = static_cast<long>(MemoryArea::size - area.used);
    if (size == -1) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): Malloc(-1) returns a size
        return reinterpret_cast<void *>(static_cast<std::uintptr_t>(free_size));   /* largest free block */
    }
    if (size < 0 || size > free_size || area.bytes.empty()) {
        log_note("Malloc {}: not enough memory", size);
        return nullptr;
    }
    unsigned char *block = area.bytes.subspan(area.used).data();
    log_note("Malloc {} -> area + 0x{:X}", size, area.used);
    area.used += (static_cast<std::size_t>(size) + 1) & ~std::size_t{1};
    return block;
}

long Super(void * /*stack*/)
{
    return 0;
}

/* ---- files ---- */

long Fopen(const char *fname, short mode)
{
    const std::string path = host_path(fname);
    const unsigned access = static_cast<unsigned>(mode) & mode_mask;
    const int flags = access == 0 ? _O_RDONLY : access == 1 ? _O_WRONLY : _O_RDWR;
    int file_handle = -1;
    const int error = _sopen_s(&file_handle, path.c_str(), flags | _O_BINARY, _SH_DENYNO, 0);
    log_note("Fopen {} -> {}", fname, file_handle < 0 ? "not found" : path.c_str());
    if (file_handle >= 0 && access == 0 && is_song_file(fname)) {
        script_song_opened(fname, file_handle + handle_offset, false);
        screen_song_file(fname);
    }
    return file_handle < 0 ? gemdos_error(error) : file_handle + handle_offset;
}

long Fcreate(char *fname, short /*attr*/)
{
    const std::string path = host_path(fname);
    int file_handle = -1;
    const int error = _sopen_s(&file_handle, path.c_str(), _O_CREAT | _O_TRUNC | _O_RDWR | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE);
    log_note("Fcreate {} -> {}", fname, path);
    if (file_handle < 0) {
        return gemdos_error(error);
    }
    if (is_song_file(fname)) {
        gemdos().song_write_handle = file_handle + handle_offset;
        script_song_opened(fname, gemdos().song_write_handle, true);
        screen_song_file(fname);
    }
    return file_handle + handle_offset;
}

short Fclose(short handle)
{
    if (!is_file_handle(handle)) {
        return static_cast<short>(bad_handle);
    }
    const bool song = handle == gemdos().song_write_handle;
    if (song) {
        gemdos().song_write_handle = -1;
    }
    const bool closed = _close(handle - handle_offset) == 0;
    script_file_closed(handle, closed);
    if (closed && song) {
        screen_song_saved();
    }
    return closed ? 0 : static_cast<short>(bad_handle);
}

long Fread(short handle, long count, void *buf)
{
    if (!is_file_handle(handle)) {
        return bad_handle;
    }
    const int item_count = _read(handle - handle_offset, buf, static_cast<unsigned>(count));
    script_transfer(handle, count, item_count, false);
    return item_count < 0 ? bad_handle : item_count;
}

long Fwrite(short handle, long count, void *buf)
{
    if (!is_file_handle(handle)) {
        return count;                             /* console output: dropped */
    }
    const int item_count = _write(handle - handle_offset, buf, static_cast<unsigned>(count));
    script_transfer(handle, count, item_count, true);
    return item_count < 0 ? bad_handle : item_count;
}

long Fseek(long offset, short handle, short seekmode)
{
    if (!is_file_handle(handle)) {
        return bad_handle;
    }
    /* seekmode 0 from the start, 1 from the current position, 2 from the end */
    const long position = _lseek(handle - handle_offset, offset, seekmode == 1 ? SEEK_CUR : seekmode == 2 ? SEEK_END : SEEK_SET);
    return position < 0 ? range_error : position;
}

short Fdelete(char *fname)
{
    errno = 0;
    return std::remove(host_path(fname).c_str()) == 0 ? 0 : static_cast<short>(gemdos_error(errno));
}

short Frename(short /*zero*/, char *oldname, char *newname)
{
    errno = 0;
    return std::rename(host_path(oldname).c_str(), host_path(newname).c_str()) == 0 ? 0
                                                                                      : static_cast<short>(gemdos_error(errno));
}

/* ---- directory search: DTA layout 21 reserved, attribute, time, date, size (long), name[14] ---- */

void Fsetdta(void *dta)
{
    gemdos().disk_transfer_area = static_cast<unsigned char *>(dta);
}

/* Only the first match is reported (the program never calls Fsnext); the attribute mask is ignored. */
short Fsfirst(const char *fspec, short /*attribs*/)
{
    constexpr std::size_t dta_size = 44;
    constexpr std::size_t attribute_offset = 21;
    constexpr std::size_t time_offset = 22;
    constexpr std::size_t date_offset = 24;
    constexpr std::size_t size_offset = 26;
    constexpr std::size_t name_offset = 30;

    HostFile found;
    if (!host_find_first(host_path(fspec).c_str(), found)) {
        return static_cast<short>(file_not_found);
    }
    if (gemdos().disk_transfer_area != nullptr) {
        const std::span<unsigned char, dta_size> dta(gemdos().disk_transfer_area, dta_size);
        dta.subspan<attribute_offset, 1>().front() = static_cast<unsigned char>(found.attributes);
        be_write16(dta.subspan<time_offset, 2>().data(), static_cast<std::uint16_t>(found.dos_time));
        be_write16(dta.subspan<date_offset, 2>().data(), static_cast<std::uint16_t>(found.dos_date));
        be_write32(dta.subspan<size_offset, 4>().data(), static_cast<std::uint32_t>(found.size));
        std::ranges::copy(found.name, dta.subspan<name_offset>().begin());
    }
    return 0;
}

/* ---- drives and paths ---- */

short Dgetdrv()
{
    return gemdos().current_drive;
}

long Dsetdrv(short drive)
{
    gemdos().current_drive = drive;
    return drives_a_and_c;
}

short Dgetpath(char *path, short /*drive*/)
{
    const std::string &current = gemdos().current_path;
    // NOLINTNEXTLINE(clang-analyzer-security.insecureAPI.strcpy): the ST call has no buffer size
    std::strcpy(path, current == "\\" ? "" : current.c_str());
    return 0;
}

short Dsetpath(char *path)
{
    log_note("Dsetpath {:.80}", path);
    const std::string_view wanted = without_drive(path);
    std::string &current = gemdos().current_path;
    if (wanted.starts_with('\\')) {
        current = wanted;
    } else if (!wanted.empty()) {
        current = join(current, wanted);
    }
    return 0;
}

short Dfree(void *buf, short /*drive*/)
{
    /* free clusters, total clusters, bytes per sector, sectors per cluster */
    constexpr std::array<long, 4> disk{10000, 20000, 512, 2};
    const std::span<be<long>, 4> info(static_cast<be<long> *>(buf), disk.size());
    std::ranges::copy(disk, info.begin());
    return 0;
}

long Pexec(short mode, char *fname, void * /*cmdline*/, void * /*env*/)
{
    // The C17 driver handshake passes the result of mode 3 (load, don't go) back to
    // mode 4 (just go). WinMM already supplies MIDI. Neither call needs a file.
    if (mode == 3) {
        static std::array<unsigned char, 256> driver_page{};
        if (!fname || _stricmp(fname, "par.tab") != 0)
            return file_not_found;
        return st_number<long>(driver_page.data());
    }
    /* NOTATOR.FTN stays in memory on the ST and notes its end in the score task block; the program keeps its
       song memory above that end and later lets the song run on from its Malloc(4) block through the task's
       place. The port reserves the same place, so FREE shows what the original shows. */
    if (mode == 0 && fname != nullptr && std::string_view(fname).ends_with("NOTATOR.FTN")) {   // 0: load and go
        MemoryArea &area = memory_area();
        const std::size_t end = std::min(area.used + loader_var::score_task_memory_bytes, MemoryArea::size);
        set_loader_pointer(loader_var::score_task_memory_end, area.bytes.subspan(end).data());
    }
    return 0;
}
