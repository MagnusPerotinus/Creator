/* Key translation (step 70): Windows virtual keys and scan codes -> Atari scan code << 8 | ASCII. */
#include <windows.h>
#include "check.hpp"
#include <cstdio>

int st_key(WPARAM key, LPARAM lparam, bool alternate, bool control, bool shift);   /* screen_window.c */

static LPARAM scan(int code, bool extended) { return (LPARAM)code << 16 | (extended ? 1 << 24 : 0); }
static void check(const char *what, int got, int wanted)
{
    if (got != wanted) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): a line of test output
        printf("FAIL %s: 0x%04X, wanted 0x%04X\n", what, got, wanted);
        test::failures()++;
    }
}

int main()
{
    check("keypad 0 (START)", st_key(VK_NUMPAD0, scan(0x52, false), false, false, false), 0x7030);
    check("keypad 8 not cursor up", st_key(VK_NUMPAD8, scan(0x48, false), false, false, false), 0x6838);
    check("keypad 8, NumLock off", st_key(VK_UP, scan(0x48, false), false, false, false), 0x6838);
    check("keypad . (CONT)", st_key(VK_DECIMAL, scan(0x53, false), false, false, false), 0x712E);
    check("keypad Enter (STOP)", st_key(VK_RETURN, scan(0x1C, true), false, false, false), 0x720D);
    check("keypad * (RECORD)", st_key(VK_MULTIPLY, scan(0x37, false), false, false, false), 0x662A);
    check("keypad /", st_key(VK_DIVIDE, scan(0x35, true), false, false, false), 0x652F);
    check("keypad -", st_key(VK_SUBTRACT, scan(0x4A, false), false, false, false), 0x4A2D);
    check("keypad +", st_key(VK_ADD, scan(0x4E, false), false, false, false), 0x4E2B);
    check("keypad (", st_key(VK_PRIOR, scan(0x49, true), false, false, false), 0x6328);
    check("cursor up", st_key(VK_UP, scan(0x48, true), false, false, false), 0x4800);
    check("Clr/Home", st_key(VK_HOME, scan(0x47, true), false, false, false), 0x4700);
    check("Insert", st_key(VK_INSERT, scan(0x52, true), false, false, false), 0x5200);
    check("Delete", st_key(VK_DELETE, scan(0x53, true), false, false, false), 0x537F);
    check("Undo (F11)", st_key(VK_F11, scan(0x57, false), false, false, false), 0x6100);
    check("Help (F12)", st_key(VK_F12, scan(0x58, false), false, false, false), 0x6200);
    check("F1", st_key(VK_F1, scan(0x3B, false), false, false, false), 0x3B00);
    check("Shift+F1", st_key(VK_F1, scan(0x3B, false), false, false, true), 0x5400);
    check("Alternate+A", st_key('A', scan(0x1E, false), true, false, false), 0x1E00);
    check("Alternate+1", st_key('1', scan(0x02, false), true, false, false), 0x7800);
    check("Alternate+0", st_key('0', scan(0x0B, false), true, false, false), 0x8100);
    check("Alternate+Spacebar", st_key(VK_SPACE, scan(0x39, false), true, false, false), 0x3920);
    check("Control+5", st_key('5', scan(0x06, false), false, true, false), 0x0635);
    check("letter: WM_CHAR", st_key('E', scan(0x12, false), false, false, false), -1);
    check("Return: WM_CHAR", st_key(VK_RETURN, scan(0x1C, false), false, false, false), -1);
    return check_result("key_check");
}
