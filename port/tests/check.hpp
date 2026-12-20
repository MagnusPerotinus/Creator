/* Shared by the unit tests: check(condition) reports a failed condition with its line, check_result(name)
   prints the summary and gives main's exit code (0 = all passed). */
#ifndef CHECK_HPP
#define CHECK_HPP

#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <source_location>
#include <string>
#include <string_view>

namespace test {

inline int &failures()
{
    static int count = 0;
    return count;
}

inline void print(const std::string &text) { static_cast<void>(std::fputs(text.c_str(), stdout)); }

/* the contents of a file (empty when it cannot be opened); text mode unless `binary` */
inline std::string read_file(const std::string &path, bool binary = false)
{
    std::ifstream in(path, binary ? std::ios::in | std::ios::binary : std::ios::in);
    return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace test

inline void check(bool passed, const std::source_location where = std::source_location::current())
{
    if (!passed) {
        test::print(std::format("FAIL line {}\n", where.line()));
        test::failures()++;
    }
}

inline int check_result(std::string_view name)
{
    if (test::failures() != 0)
        test::print(std::format("{}: {} failed\n", name, test::failures()));
    else
        test::print(std::format("{}: all passed\n", name));
    return test::failures() != 0 ? 1 : 0;
}

#endif
