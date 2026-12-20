/* BIOS and XBIOS as far as the program uses them. The screen is an ST high-resolution screen
   (640x400, 1 plane, 32000 bytes) that screen_window.c shows in a window; MIDI output (Midiws) goes to
   midi_devices.c. The signatures are those of the ST library (functions.h), so pointers arrive as void *. */
#include <cstdint>
#include <cstdlib>
#include <span>

#include "creator.h"
#include "st_screen.h"
#include "stubs.h"

void screen_set_physical(void *address);          /* screen_window.c */
void midi_out_byte(int port, unsigned char byte); /* midi_devices.c */

namespace {

constexpr short st_high_resolution = 2;           /* Getrez: 0 low, 1 medium, 2 high (640x400 mono) */
constexpr short keyboard_rates = 0x0F02;          /* Kbrate: 15 ticks delay, 2 ticks repeat */
constexpr int logged_screens = 50;                /* CREATOR_SCREEN_TRACE logs this many Setscreen calls */
constexpr unsigned random_shift = 9;              /* two rand() values (15 bits each) make 24 bits */
constexpr long random_mask = 0xFFFFFF;            /* XBIOS Random gives 24 bits */

/* Setscreen's "leave it as it is" */
bool keeps_address(const void *address)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the address as a number, to test for -1
    const auto value = reinterpret_cast<std::uintptr_t>(address);
    return !value || value == UINT32_MAX || value == UINTPTR_MAX;
}

}  // namespace

/* The ST's screen memory and the address VDI draws at (Setscreen changes it); gem_vdi.c, linea.c and
   screen_window.c work on them, as every ST program shares the one screen. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables,cppcoreguidelines-avoid-c-arrays,cppcoreguidelines-avoid-magic-numbers)
unsigned char st_screen[st_page_bytes];
unsigned char *screen_logical = &st_screen[0];
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables,cppcoreguidelines-avoid-c-arrays,cppcoreguidelines-avoid-magic-numbers)

void *Logbase()
{
    stub_once("Logbase");
    return screen_logical;
}

short Getrez()
{
    return st_high_resolution;
}

void Setscreen(void *logaddr, void *physaddr, short /*rez*/)
{
    stub_once("Setscreen");
    static int notes;
    if (std::getenv("CREATOR_SCREEN_TRACE") != nullptr && notes++ < logged_screens) {
        log_note("Setscreen log {} phys {} (start-up screen {})", logaddr, physaddr, static_cast<void *>(&st_screen[0]));
    }
    if (!keeps_address(logaddr)) {
        screen_logical = static_cast<unsigned char *>(logaddr);   /* VDI draws there (gem_vdi.c) */
    }
    if (!keeps_address(physaddr)) {
        screen_set_physical(physaddr);
    }
}

short Kbrate(short /*initial*/, short /*repeat*/)
{
    stub_once("Kbrate");
    return keyboard_rates;                        /* the previous rates */
}

long Random()
{
    // NOLINTNEXTLINE(cert-msc30-c,cert-msc50-cpp,concurrency-mt-unsafe): the program only wants varied numbers
    return ((static_cast<long>(std::rand()) << random_shift) ^ std::rand()) & random_mask;
}

void Midiws(short count, void *buf)               /* XBIOS 12: count + 1 bytes to the MIDI ACIA (port A) */
{
    if (count < 0 || buf == nullptr) {
        return;
    }
    const std::span<const unsigned char> bytes(static_cast<const unsigned char *>(buf), static_cast<std::size_t>(count) + 1);
    for (const unsigned char byte : bytes) {
        midi_out_byte(0, byte);
    }
}

long Rsconf(short /*baud*/, short /*ctrl*/, short /*ucr*/, short /*rsr*/, short /*tsr*/, short /*scr*/)
{
    stub_once("Rsconf");
    return 0;
}

short Flopwr(void * /*buf*/, long /*filler*/, short /*devno*/, short /*sectno*/, short /*trackno*/, short /*sideno*/,
             short /*count*/)
{
    stub_once("Flopwr (floppy write: not supported)");
    return -1;
}

short Flopfmt(void * /*buf*/, long /*filler*/, short /*devno*/, short /*spt*/, short /*trackno*/, short /*sideno*/,
              short /*interlv*/, long /*magic*/, short /*virgin*/)
{
    stub_once("Flopfmt (floppy format: not supported)");
    return -1;
}

void Protobt(void * /*buf*/, long /*serialno*/, short /*disktype*/, short /*execflag*/)
{
    stub_once("Protobt");
}

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): the ST library's direct XBIOS entry is variadic (functions.h)
long xbios(short function_number, ...)
{
    log_note("xbios function {} called directly: not supported", function_number);
    return 0;
}

long Bconin(short /*dev*/)
{
    stub_once("Bconin");
    return 0;
}

short Bconstat(short /*dev*/)
{
    return 0;                                     /* no character waiting */
}
