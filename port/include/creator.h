/* Shared header for the Creator port: Ghidra base types, Ghidra helper operations,
   Atari (big-endian) byte-order helpers, and the program's data types.
   Windows x64, GNU C++20. Atari addresses stay four bytes in memory. */
#ifndef CREATOR_H
#define CREATOR_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
#define ANY_ARGS ...                 /* unprototyped function types: C++ needs an explicit ... */
#define _Static_assert static_assert
#include "be.hpp"
#else
#define ANY_ARGS
#endif
#if !defined(__GNUC__) || !defined(__x86_64__) || !defined(_WIN64)
#error "Build with x64 GCC (MSYS2 UCRT64), see port/build.ps1"
#endif
_Static_assert(sizeof(void *) == 8 && sizeof(long) == 4 && sizeof(int) == 4 && sizeof(short) == 2,
               "Creator uses the Windows x64 data model");

/* Calling convention of the original (Pure C registers); no meaning in the port. */
#define __purec

/* ---- Ghidra base types (sizes as in the Ghidra 68000 data organisation) ---- */
typedef unsigned char      undefined;
typedef unsigned char      undefined1;
typedef unsigned short     undefined2;
typedef unsigned int       undefined3;    /* 3-byte value kept in 4 bytes */
typedef int                int3;          /* Ghidra 3-byte integers (CONCAT31 parts), kept in 4 bytes */
typedef unsigned int       uint3;
typedef unsigned int       undefined4;
typedef unsigned long long undefined8;
typedef unsigned char      byte;
typedef unsigned char      uchar;
typedef unsigned short     ushort;
typedef unsigned short     word;
typedef unsigned int       uint;
typedef unsigned int       dword;
typedef unsigned long      ulong;
typedef long long          longlong;
typedef unsigned long long ulonglong;
typedef void               code(ANY_ARGS);          /* unprototyped: called with any arguments (needs gnu17, not C23) */

/* ---- Ghidra helper operations ----
   CONCATxy(a, b): a (x bytes) is the high part, b (y bytes) the low part.
   SUBxy(v, n):    from x-byte v drop n low bytes, keep y bytes. */
#define CONCAT11(first, second) ((uint16_t)(((uint16_t)(uint8_t)(first) << 8) | (uint8_t)(second)))
#define CONCAT12(first, second) ((uint32_t)(((uint32_t)(uint8_t)(first) << 16) | (uint16_t)(second)))
#define CONCAT13(first, second) ((uint32_t)(((uint32_t)(uint8_t)(first) << 24) | ((uint32_t)(second) & 0xFFFFFFu)))
#define CONCAT21(first, second) ((uint32_t)(((uint32_t)(uint16_t)(first) << 8) | (uint8_t)(second)))
#define CONCAT22(first, second) ((uint32_t)(((uint32_t)(uint16_t)(first) << 16) | (uint16_t)(second)))
#define CONCAT31(first, second) ((uint32_t)(((uint32_t)(first) << 8) | (uint8_t)(second)))
#define SUB41(value, position)    ((uint8_t)((uint32_t)(value) >> (8 * (position))))
#define SUB42(value, position)    ((uint16_t)(st_bits(value) >> (8 * (position))))
#define SUB21(value, position)    ((uint8_t)((uint16_t)(value) >> (8 * (position))))
#define ZEXT14(value)      ((uint32_t)(uint8_t)(value))
#define ZEXT24(value)      ((uint32_t)(uint16_t)(value))
#define SEXT14(value)      ((int32_t)(int8_t)(value))
#define SEXT24(value)      ((int32_t)(int16_t)(value))

/* Partial fields: Ghidra's `x._off_n_` (n bytes at byte offset off, counted from the most significant byte,
   68000 order) is exported as PIECEn(x, off) to read and PIECE_SET(x, off, n, v) to write. */
#define PIECE_SHIFT(value, off, position) (8 * ((int)sizeof(value) - (off) - (position)))
#define PIECE_MASK(position)          ((position) >= 8 ? ~0ull : ((1ull << (8 * (position))) - 1))
#define PIECE1(value, off)         ((uint8_t)((uint64_t)(value) >> PIECE_SHIFT(value, off, 1)))
#define PIECE2(value, off)         ((uint16_t)((uint64_t)(value) >> PIECE_SHIFT(value, off, 2)))
#define PIECE3(value, off)         ((uint32_t)(((uint64_t)(value) >> PIECE_SHIFT(value, off, 3)) & 0xFFFFFFu))
#define PIECE4(value, off)         ((uint32_t)((uint64_t)(value) >> PIECE_SHIFT(value, off, 4)))
#define PIECE_SET(value, off, position, value_value)                                                                          \
    ((value) = (__typeof__(value))(((uint64_t)(value) & ~(PIECE_MASK(position) << PIECE_SHIFT(value, off, position)))                 \
                           | (((uint64_t)(value_value) & PIECE_MASK(position)) << PIECE_SHIFT(value, off, position))))

/* Flag tests the decompiler writes for 68000 condition codes. */
static inline bool CARRY4(uint32_t first_value, uint32_t second_value)
{
    return (uint32_t)(first_value + second_value) < first_value;
}
static inline bool CARRY2(uint16_t first_value, uint16_t second_value)
{
    return (uint16_t)(first_value + second_value) < first_value;
}
static inline bool SCARRY2(int16_t first_value, int16_t second_value)
{
    int32_t result = (int32_t)first_value + second_value;
    return result < INT16_MIN || result > INT16_MAX;
}
static inline bool SCARRY4(int32_t first_value, int32_t second_value)
{
    int64_t result = (int64_t)first_value + second_value;
    return result < INT32_MIN || result > INT32_MAX;
}
static inline bool SBORROW2(int16_t first_value, int16_t second_value)
{
    int32_t result = (int32_t)first_value - second_value;
    return result < INT16_MIN || result > INT16_MAX;
}
static inline bool SBORROW4(int32_t first_value, int32_t second_value)
{
    int64_t result = (int64_t)first_value - second_value;
    return result < INT32_MIN || result > INT32_MAX;
}

#include "st_bytes.h"
static inline uint16_t swap16(uint16_t raw_value) { return (uint16_t)((raw_value << 8) | (raw_value >> 8)); }
static inline uint32_t swap32(uint32_t raw_value) { return __builtin_bswap32(raw_value); }

/* TOS trap: only in the decompiled Pure C bindings (archived in Git at 97c9a05), which the port does not build. */
void __m68k_trap(int number);

#include "page_callbacks.hpp"
#include "creator_types.h"
/* The loader services are also called from the ISO C17 editor. */
#ifdef __cplusplus
extern "C" {
#endif
#include "services.h"
#ifdef __cplusplus
}
#endif
#include "globals.h"
#ifndef CREATOR_NO_PROTOTYPES   /* optional for code that does not need the program's prototypes; since step 12
                                   the Pure C names are pc_* and main is creator_main, so nothing clashes */
#include "editor_services.h"
#include "creator_c.h"
#include "functions.h"
#endif

/* Bind the native editor's data references to mapped ST addresses (src/mem/pointer_fixups.c). */
void atari_mem_fix_pointers(void);

/* An ST address the decompiled code builds from two halves ((void *)CONCAT22(0x13, 0x82a0)): addresses in
   the program's memory become atari_mem pointers, anything else stays as it is. */
#define ATARI_PTR(value) atari_ptr((uint32_t)(value))
static inline void *atari_ptr(uint32_t value)
{
    if (value >= ATARI_BASE && value < ATARI_BASE + ATARI_MEM_SIZE)
        return atari_mem + (value - ATARI_BASE);
    return st_pointer(value);
}

#endif
