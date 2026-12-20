/* Checks the screen output (src/win/host/screen_window.c): ST screen memory -> BMP file, pixels and orientation. */
#include <cstdio>
#include "check.hpp"
#include <cstring>
#include "creator.h"
#include "st_screen.h"
#include "stubs.h"

int screen_write_bmp(const char *path);
void screen_set_physical(void *address);

int main()
{
    memset(st_screen, 0, sizeof st_screen);
    st_screen[0] = 0x80;                              /* top-left pixel black */
    st_screen[399 * 80 + 79] = 0x01;                  /* bottom-right pixel black */
    check(Logbase() == st_screen);
    Setscreen(st_ptr<void *>(UINT32_MAX), st_ptr<void *>(UINT32_MAX), -1);
    check(Logbase() == st_screen);
    screen_set_physical((void *)-1);                  /* Setscreen(-1) keeps the shown screen */
    check(screen_write_bmp("screen_check.bmp"));
    constexpr std::size_t bmp_size = 32062;
    std::string bmp;
    const auto file = [&bmp](std::size_t index) { return static_cast<unsigned char>(bmp.at(index)); };
    bmp = test::read_file("screen_check.bmp", true);
    check(bmp.size() == bmp_size);
    unsigned offset = file(static_cast<std::size_t>(10)) | file(static_cast<std::size_t>(11)) << 8;
    check(file(static_cast<std::size_t>(0)) == 'B' && file(static_cast<std::size_t>(1)) == 'M' && offset == 62);
    check(file(static_cast<std::size_t>(offset + 399 * 80)) == 0x80);           /* BMP rows bottom-up: top line is the last row */
    check(file(static_cast<std::size_t>(offset + 79)) == 0x01);
    check(file(static_cast<std::size_t>(54)) == 0xFF && file(static_cast<std::size_t>(58)) == 0x00);      /* palette: 0 white, 1 black */

    static unsigned char second[32000];               /* Setscreen(-1, second): that screen is shown */
    second[40] = 0xFF;
    screen_set_physical(second);
    check(screen_write_bmp("screen_check.bmp"));
    bmp = test::read_file("screen_check.bmp", true);
    check(bmp.size() == bmp_size);
    check(file(static_cast<std::size_t>(offset + 399 * 80 + 40)) == 0xFF && file(static_cast<std::size_t>(offset + 399 * 80)) == 0);
    remove("screen_check.bmp");

    return check_result("screen_check");
}
