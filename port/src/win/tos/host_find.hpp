/* Windows directory search for Fsfirst (host_find.c), kept apart from gemdos.c so <windows.h> never meets the
   program's type names. */
#ifndef HOST_FIND_HPP
#define HOST_FIND_HPP

#include <array>
#include <cstddef>

inline constexpr std::size_t host_name_size = 14;     /* an 8.3 name and its end, as in the DTA */

struct HostFile {
    std::array<char, host_name_size> name{};          /* the short (8.3) name */
    unsigned long size = 0;
    unsigned attributes = 0;                          /* GEMDOS attribute bits */
    unsigned dos_time = 0;
    unsigned dos_date = 0;
};

/* The first file matching `pattern` (a Windows path, wildcards allowed); false when there is none. */
bool host_find_first(const char *pattern, HostFile &file);

#endif
