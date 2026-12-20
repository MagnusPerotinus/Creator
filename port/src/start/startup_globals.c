/* What the Pure C start-up code (_crt_startup) set before main, done for the port (step 14). */
#include <array>
#include <cstddef>

#include "creator.h"
#include "log.hpp"

namespace {

constexpr std::size_t basepage_size = 256;

/* GEMDOS basepage: command line at 0x80 is empty */
std::array<unsigned char, basepage_size> &basepage()
{
    static std::array<unsigned char, basepage_size> page{};
    return page;
}

}  // namespace

/* (The program's globals - _BasPag, _app, ldr_svc0E - are places in its memory image: the macros of globals.h
   reach them with casts and pointer arithmetic.) */
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-pro-type-cstyle-cast)

void startup_init_globals()
{
    atari_mem_fix_pointers();                     /* pointers in DATA -> Windows addresses */
    basepage().fill(0);
    _BasPag = basepage().data();
    _app = 1;                                     /* started as an application, not as an accessory */
}

/* State worth knowing when a test run crashes (called from the crash handler in startup.c). */
void startup_crash_note()
{
    LOADER_VARS *vars = ldr_svc0E;
    if (vars == nullptr) {
        log_note("state: ldr_svc0E not set");
        return;
    }
    log_note("state: ldr_svc0E {}, song_base {}, mem_end {}, events_end {}", static_cast<void *>(vars),
             static_cast<void *>(vars->song_base), static_cast<void *>(vars->mem_end), static_cast<void *>(vars->events_end));
}

// NOLINTEND(cppcoreguidelines-pro-type-cstyle-cast)
// NOLINTEND(cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-pointer-arithmetic)

short startup_call_main()
{
    /* in Atari order like all program memory */
    static std::array<char, 12> program{"CREATOR.PRG"};   // NOLINT(cppcoreguidelines-avoid-magic-numbers): the name and its end
    static std::array<be<char *>, 2> argv{be<char *>(program.data()), be<char *>(nullptr)};
    static std::array<be<char *>, 1> envp{be<char *>(nullptr)};
    return creator_main(1, argv.data(), envp.data());
}
