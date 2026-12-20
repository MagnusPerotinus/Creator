/* 32,000 bytes are visible. Editor page copies can extend into the
   padding at the end of the ST's 32 KiB screen allocation. */
#ifndef CREATOR_ST_SCREEN_H
#define CREATOR_ST_SCREEN_H

enum { st_page_bytes = 32768 };

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables,cppcoreguidelines-avoid-c-arrays): shared ST framebuffer
extern unsigned char st_screen[st_page_bytes];

#endif
