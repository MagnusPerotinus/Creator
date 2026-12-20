/* Checks VDI drawing (src/win/gem/gem_vdi.c) on the ST screen memory. */
#include <cstdio>
#include "check.hpp"
#include <cstring>
#include "creator.h"
#include "st_screen.h"
#include "stubs.h"

static bool pixel(int x_position, int y_position) { return (st_screen[y_position * 80 + (x_position >> 3)] >> (7 - (x_position & 7))) & 1; }
static int count_black() { int count = 0; for (int index = 0; index < 32000; index++) { count += __builtin_popcount(st_screen[index]); 
}return count; }

static void check_xor_frame()
{
    // Path used by the blinking 32 x 16 Transform field, including its margin.
    be<short> corners[10] = {67, 86, 67, 103, 100, 103, 100, 86, 67, 86};
    memset(st_screen, 0, sizeof st_screen);
    vswr_mode(2, 3);
    vsl_type(2, 1);
    v_pline(2, 5, corners);
    check(count_black() == 99);
    check(!pixel(67, 86) && pixel(67, 103) && pixel(100, 103) && pixel(100, 86));
    v_pline(2, 5, corners);
    check(count_black() == 0);

    // Open paths include both endpoints and visit a shared corner once.
    v_pline(2, 3, corners);
    check(count_black() == 51);
    check(pixel(67, 86) && pixel(67, 103) && pixel(100, 103));
}

int main()
{
    check_xor_frame();
    memset(st_screen, 0, sizeof st_screen);
    be<short> pxy[8]{};
    vswr_mode(2, 1); vsf_interior(2, 1); vsf_color(2, 1);        /* solid black rectangle 10..19 x 5..9 */
    pxy[0] = 10; pxy[1] = 5; pxy[2] = 19; pxy[3] = 9;
    vr_recfl(2, pxy);
    check(pixel(10, 5) && pixel(19, 9) && !pixel(9, 5) && !pixel(20, 9) && count_black() == 50);

    vswr_mode(2, 3);                                               /* XOR the same rectangle: white again */
    vr_recfl(2, pxy);
    check(count_black() == 0);

    vswr_mode(2, 1); vsl_type(2, 1);                               /* horizontal line 100..199 on y 50 */
    pxy[0] = 100; pxy[1] = 50; pxy[2] = 199; pxy[3] = 50;
    v_pline(2, 2, pxy);
    check(pixel(100, 50) && pixel(199, 50) && count_black() == 100);
    vsl_type(2, 3);                                                /* dotted: 0xC0C0 -> 2 of 8 pixels */
    pxy[1] = pxy[3] = 60;
    v_pline(2, 2, pxy);
    check(count_black() == 126 && pixel(100, 60) && pixel(101, 60) && !pixel(102, 60));

    pxy[0] = 0; pxy[1] = 0; pxy[2] = 49; pxy[3] = 49;              /* clipping keeps the fill inside */
    vs_clip(2, 1, pxy);
    vsl_type(2, 1);
    pxy[0] = 0; pxy[1] = 40; pxy[2] = 639; pxy[3] = 40;
    v_pline(2, 2, pxy);
    check(pixel(49, 40) && !pixel(50, 40));
    vs_clip(2, 0, pxy);

    memset(st_screen, 0, sizeof st_screen);                        /* raster copy screen -> screen, S_ONLY */
    st_screen[0] = 0xF0;
    MFDB screen = {};
    pxy[0] = 0; pxy[1] = 0; pxy[2] = 7; pxy[3] = 0; pxy[4] = 8; pxy[5] = 1; pxy[6] = 15; pxy[7] = 1;
    vro_cpyfm(2, 3, pxy, &screen, &screen);
    check(st_screen[80 + 1] == 0xF0);
    static unsigned char buffer[2 * 16];                           /* screen -> memory form */
    MFDB form = {};
    form.fd_addr = buffer; form.fd_w = 16; form.fd_h = 16; form.fd_wdwidth = 1; form.fd_nplanes = 1;
    pxy[4] = 0; pxy[5] = 0; pxy[6] = 7; pxy[7] = 0;
    vro_cpyfm(2, 3, pxy, &screen, &form);
    check(buffer[0] == 0xF0);

    memset(st_screen, 0, sizeof st_screen);                        /* filled circle radius 10 */
    vsf_interior(2, 1);
    v_circle(2, 100, 100, 10);
    check(pixel(100, 100) && pixel(110, 100) && pixel(100, 90) && !pixel(112, 100) && !pixel(108, 92 - 1 - 1));

    memset(st_screen, 0, sizeof st_screen);                        /* text: inside its cell, baseline at y */
    be<short> width{}, height{}, cell_width{}, cell_height{};
    check(vst_point(2, 13, &width, &height, &cell_width, &cell_height) == 10 && cell_width == 8 && cell_height == 16);
    v_gtext(2, 200, 50, (char *)"H");
    int inside = 0, outside = 0;
    for (int y_position = 0; y_position < 400; y_position++) {
        for (int x_position = 0; x_position < 640; x_position++) {
            if (pixel(x_position, y_position)) { (x_position >= 200 && x_position < 208 && y_position >= 50 - 13
                                                  && y_position < 50 + 3 ? inside : outside)++;
            }
        }
    }
    check(inside > 10 && outside == 0);
    check(vst_point(2, 9, &width, &height, &cell_width, &cell_height) == 9 && cell_height == 8
          && vst_point(2, 4, &width, &height, &cell_width, &cell_height) == 8 && cell_width == 6);

    return check_result("vdi_check");
}
