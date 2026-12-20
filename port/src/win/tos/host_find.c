/* Windows directory search for Fsfirst, kept apart so <windows.h> never meets the program's type names. */
#include "host_find.hpp"

#include <algorithm>
#include <string_view>

#include <windows.h>

bool host_find_first(const char *pattern, HostFile &file)
{
    constexpr unsigned gemdos_directory = 0x10;   /* FA_DIR; other attributes are not passed on */

    WIN32_FIND_DATAA found;
    const HANDLE search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) {   // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr): the Windows macro
        return false;
    }
    FindClose(search);
    const std::string_view alternate(&found.cAlternateFileName[0]);
    const std::string_view short_name = !alternate.empty() ? alternate : std::string_view(&found.cFileName[0]);
    file.name.fill(0);
    std::copy_n(short_name.begin(), std::min(short_name.size(), host_name_size - 1), file.name.begin());
    file.size = found.nFileSizeLow;
    file.attributes = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? gemdos_directory : 0;
    FILETIME local;
    WORD date = 0;
    WORD time = 0;
    FileTimeToLocalFileTime(&found.ftLastWriteTime, &local);
    FileTimeToDosDateTime(&local, &date, &time);
    file.dos_time = time;
    file.dos_date = date;
    return true;
}
