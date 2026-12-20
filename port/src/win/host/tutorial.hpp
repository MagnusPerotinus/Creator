// The HTML tutorial embedded in creator.exe (tutorial.cpp). Each function returns 0 on success, 1 on failure.
#pragma once
#include <windows.h>
void tutorial_open(HWND owner);
int tutorial_main();
int tutorial_export();
