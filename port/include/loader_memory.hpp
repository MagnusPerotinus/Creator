/* The loader's memory: its variables at their own addresses 0x40000-0x4BFFF, as the C-Lab loader keeps them on
   the ST. This header is the one place that turns an ST address into a C++ reference; every other file reads and
   writes loader variables through these functions (C++ Core Guidelines: keep unsafe code small and in one place).

   Why the casts here are needed: the emulated memory holds big-endian values at byte addresses the 68000 code
   chose, so a word or long variable is a be<T> placed on raw bytes. Every access is bounds-checked against the
   loader area (std::array::at), so a wrong address throws instead of corrupting memory. Pointers the loader
   keeps use the four-byte address representation shared with the C17 core. */
#ifndef LOADER_MEMORY_HPP
#define LOADER_MEMORY_HPP

#include <array>
#include <cstdint>

#include "be.hpp"

inline constexpr std::uint32_t loader_base = 0x40000U;    /* first loader address */
inline constexpr std::uint32_t loader_size = 0xC000U;     /* up to 0x4BFFF */

std::array<unsigned char, loader_size> &loader_memory();   /* loader_stub.c */

/* the byte at a loader address (throws std::out_of_range outside 0x40000-0x4BFFF) */
inline unsigned char &loader_byte(std::uint32_t address) { return loader_memory().at(address - loader_base); }

/* bits of a byte variable */
inline bool loader_has_bits(std::uint32_t address, unsigned bits) { return (loader_byte(address) & bits) != 0; }
inline void loader_set_bits(std::uint32_t address, unsigned bits)
{
    loader_byte(address) = static_cast<unsigned char>(loader_byte(address) | bits);
}
inline void loader_clear_bits(std::uint32_t address, unsigned bits)
{
    loader_byte(address) = static_cast<unsigned char>(loader_byte(address) & ~bits);
}

/* the first byte of a loader variable, for code that reads it as raw bytes (be_read16, memcpy) */
inline unsigned char *loader_address(std::uint32_t address) { return &loader_byte(address); }

/* a big-endian value of type T at a loader address; the whole value must lie inside the area */
template <typename T>
inline be<T> &loader_value(std::uint32_t address)
{
    static_cast<void>(loader_byte(address + sizeof(be<T>) - 1));     /* bounds check of the last byte */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): be<T> has alignment 1 and no padding
    return *reinterpret_cast<be<T> *>(loader_address(address));
}

inline be<std::int16_t> &loader_word(std::uint32_t address) { return loader_value<std::int16_t>(address); }
inline be<std::uint16_t> &loader_uword(std::uint32_t address) { return loader_value<std::uint16_t>(address); }
inline be<std::uint32_t> &loader_long(std::uint32_t address) { return loader_value<std::uint32_t>(address); }

/* The x64 loader check resolves these cells through the address map. */
inline unsigned char *loader_pointer(std::uint32_t address)
{
    return st_pointer(loader_long(address).get());
}
inline void set_loader_pointer(std::uint32_t address, const void *pointer)
{
    loader_long(address) = st_address(pointer);
}

#endif
