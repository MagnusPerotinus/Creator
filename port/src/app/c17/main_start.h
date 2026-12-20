/* Application startup shares the built-in language buffer with the
   sequencer. An external language file may replace it temporarily. */
#ifndef CREATOR_MAIN_START_H
#define CREATOR_MAIN_START_H

#include "main_buttons.h"

enum { built_in_language = 0x35018, work_rectangle = 4 };

static inline void use_builtin_language(void)
{
    st_write_pointer(atari_mem + st_language_start_ptr, atari_mem + built_in_language);
}

#endif
