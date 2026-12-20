#pragma once

#include <windows.h>

// Call on the window thread. Shape numbers are the GEM graf_mouse constants.
void st_cursor_set(HWND window, int shape);
void st_cursor_refresh(HWND window, int shape);
