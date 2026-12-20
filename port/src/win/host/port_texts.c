/* Texts the port shows differently from the original (port_texts.hpp): the copyright year. */
#include "port_texts.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

#include "creator.h"

namespace {

static_assert(std::ranges::all_of(port_texts::replacements,
                                  [](const port_texts::Replacement &change) { return change.original.size() == change.shown.size(); }),
              "a changed text must keep its length");

}  // namespace

void port_texts_apply(std::span<unsigned char> bytes)
{
    /* CREATOR_ORIGINAL_TEXTS=1 (window-check.ps1): the original's texts, for comparing screens with the ST */
    static const bool original_texts = std::getenv("CREATOR_ORIGINAL_TEXTS") != nullptr;   // NOLINT(concurrency-mt-unsafe): read once
    if (original_texts) {
        return;
    }
    for (const port_texts::Replacement &change : port_texts::replacements) {
        auto rest = bytes;
        for (;;) {
            const auto found = std::ranges::search(rest, change.original,
                                                   [](unsigned char byte,
                                                      char letter) { return byte == static_cast<unsigned char>(letter); });
            if (found.empty()) {
                break;
            }
            std::ranges::transform(change.shown, found.begin(), [](char letter) { return static_cast<unsigned char>(letter); });
            rest = rest.subspan(static_cast<std::size_t>(found.end() - rest.begin()));
        }
    }
}

void port_texts_apply_to_program()
{
    port_texts_apply(std::span(atari_mem).subspan(port_texts::info_line_area - ATARI_BASE, port_texts::info_line_area_bytes));
}
