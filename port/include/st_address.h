/* A stored Atari address always occupies four bytes. Windows x64
   resolves it before dereferencing data or calling a function. */
#ifndef CREATOR_ST_ADDRESS_H
#define CREATOR_ST_ADDRESS_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef long (*st_cursor_fn)(void);

#if UINTPTR_MAX != UINT64_MAX
#error "The Creator host requires 64-bit pointers"
#endif

/* Registered buffers and functions must live for the entire run.
   Registration is single-threaded. The running program only reads the map. */
int st_map_data(uint32_t address, void *memory, size_t length);
int st_map_cursor(uint32_t address, st_cursor_fn callback);
int st_try_pointer(uint32_t address, unsigned char **pointer);
int st_try_address(const void *pointer, uint32_t *address);
int st_try_cursor(uint32_t address, st_cursor_fn *callback);

/* Shared by the C and C++ host. Native reservations are registered on
   first use. Unmapped numeric fields (e.g. -1) retain their raw bits. */
uint32_t st_address(const void *pointer);
unsigned char *st_pointer(uint32_t address);
uint32_t st_cursor_address(st_cursor_fn callback);
st_cursor_fn st_cursor_routine(uint32_t address);

#ifdef __cplusplus
}
#endif
#endif
