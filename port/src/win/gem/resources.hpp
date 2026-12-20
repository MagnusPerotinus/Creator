/* Owner of one set of mutable GEM trees. Object indices are part of
   the C17 interface. No object, field or string moves after binding. */
#pragma once

#include <array>
#include <deque>
#include <string_view>
#include <vector>
#include "creator.h"

namespace gem {
enum class Library { desktop, panels, about, selector };

class Resources {
public:
    explicit Resources(Library library);
    Resources(const Resources &) = delete;
    Resources &operator=(const Resources &) = delete;
    OBJECT *tree(int index) const;
    size_t tree_count() const { return roots.size(); }
    size_t object_count() const { return nodes.size(); }

private:
    char *editable(std::string_view text);
    std::vector<OBJECT> nodes;
    std::vector<OBJECT *> roots;
    std::deque<TEDINFO> fields;
    std::deque<std::array<char, 128>> labels;
};
} // namespace gem
