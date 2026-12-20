/* Test the actual native defaults before pointer mapping. */
#include <algorithm>
#include <format>
#include <span>

#define CREATOR_NO_PROTOTYPES
#include "creator.h"
#include "check.hpp"
#include "image_samples.h"

int main()
{
    const std::span<const unsigned char> memory(atari_mem, ATARI_MEM_SIZE);
    // The old application instructions are not present, even in test binaries.
    check(std::ranges::all_of(memory.first(0x28EF4), [](unsigned char b) { return b == 0; }));
    check(std::ranges::all_of(memory.subspan(0x2906E, 0x30DCE - 0x2906E),
                              [](unsigned char b) { return b == 0; }));
    for (const auto &sample : image_samples) {
        const auto bytes = memory.subspan(sample.offset, sample.size);
        const unsigned got = sample.size == 2 ? be_read16(bytes.data()) : be_read32(bytes.data());
        if (got != sample.value) {
            test::print(std::format("FAIL 0x{:06X} size {}: image 0x{:X}, original 0x{:X}\n", sample.offset + ATARI_BASE,
                                    sample.size, got, sample.value));
            test::failures()++;
        }
    }
    return check_result("image_check");
}
