// Atari GEM mouse pointers shown as Windows cursors (st_cursor.cpp).
#pragma once

#include <windows.h>

// Call on the window thread. Shape numbers are the GEM graf_mouse constants;
// a negative shape hides the pointer and shapes above 7 fall back to the arrow.
void st_cursor_set(HWND window, int shape);
// As st_cursor_set, but only while the pointer is over the window's client area or the window has the capture.
void st_cursor_refresh(HWND window, int shape);
