/* The port's log (creator-stubs.log in the current folder): one line per note, with std::format formatting
   (C++ Core Guidelines: no C varargs, type-checked formats). stub_once() logs the first call of a function the
   port does not implement yet, or of a path it leaves out. */
#ifndef LOG_HPP
#define LOG_HPP

#include <format>
#include <string>
#include <string_view>
#include <utility>

void log_line(std::string_view text);               /* stub_log.c: writes one line and flushes */
void stub_once(std::string_view name);              /* the first call of `name` only */
int stub_count();                                   /* how many different names stub_once has seen */

template <typename... Arguments>
void log_note(std::format_string<Arguments...> format, Arguments &&...arguments)
{
    log_line(std::format(format, std::forward<Arguments>(arguments)...));
}

#endif
