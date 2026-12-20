/* Bounds-checked element access for std::span (which has no at() before C++26): checked_item(values, index)
   throws std::out_of_range instead of reading outside the span. */
#ifndef CHECKED_HPP
#define CHECKED_HPP

#include <cstddef>
#include <stdexcept>

template <typename Values>
auto &checked_item(Values values, std::size_t index)
{
    if (index >= values.size()) {
        throw std::out_of_range("index outside the span");
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): checked above
    return values[index];
}

#endif
