/* Non-overlapping Atari addresses for native 64-bit storage. */
#include "st_address.h"
#include <stdlib.h>
#include <stdatomic.h>
#include <windows.h>

enum { max_regions = 64, max_cursors = 16 };

struct region {
    uint32_t address;
    unsigned char *memory;
    size_t length;
};

struct cursor {
    uint32_t address;
    st_cursor_fn callback;
};

/* File-private registration tables are populated before launching the workers. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static struct region regions[max_regions];
static struct cursor cursors[max_cursors];
static size_t region_count;
static size_t cursor_count;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

/* Fixed regions (st_map_data) and cursor routines (st_map_cursor) with chosen Atari addresses. */
static int overlaps(uintptr_t start, size_t length, uintptr_t other, size_t other_length)
{
    return start <= other ? other - start < length : start - other < other_length;
}

static int address_available(uint32_t address, size_t length)
{
    if (!address || !length || length - 1 > UINT32_MAX - address)
        return 0;
    for (size_t index = 0; index < region_count; ++index) {
        if (overlaps(address, length, regions[index].address, regions[index].length))
            return 0;
    }
    for (size_t index = 0; index < cursor_count; ++index) {
        if (overlaps(address, length, cursors[index].address, 1))
            return 0;
    }
    return 1;
}

int st_map_data(uint32_t address, void *memory, size_t length)
{
    if (!memory || region_count == max_regions || !address_available(address, length) ||
        length - 1 > UINTPTR_MAX - (uintptr_t)memory)
        return 0;
    for (size_t index = 0; index < region_count; ++index) {
        if (overlaps((uintptr_t)memory, length, (uintptr_t)regions[index].memory, regions[index].length))
            return 0;
    }
    regions[region_count++] = (struct region){address, memory, length};
    return 1;
}

int st_map_cursor(uint32_t address, st_cursor_fn callback)
{
    if (!callback || cursor_count == max_cursors || !address_available(address, 1))
        return 0;
    for (size_t index = 0; index < cursor_count; ++index) {
        if (cursors[index].callback == callback)
            return 0;
    }
    cursors[cursor_count++] = (struct cursor){address, callback};
    return 1;
}

int st_try_pointer(uint32_t address, unsigned char **pointer)
{
    if (!address) {
        *pointer = NULL;
        return 1;
    }
    for (size_t index = 0; index < region_count; ++index) {
        const uint32_t offset = address - regions[index].address;
        if (offset < regions[index].length) {
            *pointer = regions[index].memory + offset;
            return 1;
        }
    }
    return 0;
}

int st_try_address(const void *pointer, uint32_t *address)
{
    if (!pointer) {
        *address = 0;
        return 1;
    }
    for (size_t index = 0; index < region_count; ++index) {
        const uintptr_t offset = (uintptr_t)pointer - (uintptr_t)regions[index].memory;
        if (offset < regions[index].length) {
            *address = regions[index].address + (uint32_t)offset;
            return 1;
        }
    }
    return 0;
}

int st_try_cursor(uint32_t address, st_cursor_fn *callback)
{
    if (!address) {
        *callback = NULL;
        return 1;
    }
    for (size_t index = 0; index < cursor_count; ++index) {
        if (cursors[index].address == address) {
            *callback = cursors[index].callback;
            return 1;
        }
    }
    return 0;
}

/* Hosts can pass pointers to buffers, static objects, functions and stack
   frames. Register their entire Windows reservation on first use. Virtual
   addresses in a reservation keep the same displacement, including the low
   16 bits used by 68000 alignment and partial-register operations.

   Readers share immutable entries. Only adding a new reservation takes the
   lock. No pointer is narrowed and ASLR remains enabled. */
/* host_start..host_limit: the Atari address range handed out for host reservations, in registration order.
   first_host_pointer: values below 16 MB are passed through unchanged as plain numbers.
   reservation_mask: each reservation starts on a 64 KB boundary, like a Windows allocation base. */
enum { host_capacity = 4096, host_start = 0x10000000, host_limit = 0x70000000 };
enum { first_host_pointer = 0x1000000, reservation_mask = 0xffffu };
/* The host publishes the same mapping to every thread for the process lifetime. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static struct region host_regions[host_capacity];
static _Atomic size_t host_count;
static SRWLOCK host_lock = SRWLOCK_INIT;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

static int find_host_address(uintptr_t pointer, uint32_t *encoded)
{
    size_t count = atomic_load_explicit(&host_count, memory_order_acquire);
    for (size_t index = 0; index < count; ++index) {
        const struct region *region = &host_regions[index];
        uintptr_t offset = pointer - (uintptr_t)region->memory;
        if (offset < region->length) {
            *encoded = region->address + (uint32_t)offset;
            return 1;
        }
    }
    return 0;
}

/* The Atari address of a host pointer outside the mapped regions; maps its whole Windows allocation on first
   use. Aborts if a real pointer cannot be encoded. */
static uint32_t register_host_address(uintptr_t pointer)
{
    uint32_t encoded = 0;
    if (find_host_address(pointer, &encoded))
        return encoded;

    /* Small integers, negative error codes and box specifications can
       travel through pointer-typed fields without referring to memory. */
    if (pointer < first_host_pointer || pointer >= UINTPTR_MAX - INT32_MAX)
        return (uint32_t)pointer;
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery((void *)pointer, &info, sizeof info) || !info.AllocationBase) {
        if (pointer <= UINT32_MAX)
            return (uint32_t)pointer;
        abort();
    }
    uintptr_t base = (uintptr_t)info.AllocationBase;
    uintptr_t end = base;
    while (VirtualQuery((void *)end, &info, sizeof info) && (uintptr_t)info.AllocationBase == base)
        end = (uintptr_t)info.BaseAddress + info.RegionSize;

    AcquireSRWLockExclusive(&host_lock);
    if (!find_host_address(pointer, &encoded)) {
        const size_t count = atomic_load_explicit(&host_count, memory_order_relaxed);
        uintptr_t start = host_start;
        if (count) {
            const struct region *last = &host_regions[count - 1];
            start = (last->address + last->length + reservation_mask) & ~(uintptr_t)reservation_mask;
        }
        /* Include the one-past pointer used for an exclusive end. */
        const size_t length = end - base + 1;
        if (count >= host_capacity || pointer < base || pointer >= end || start + length > host_limit)
            abort();
        host_regions[count] = (struct region){(uint32_t)start, (unsigned char *)base, length};
        atomic_store_explicit(&host_count, count + 1, memory_order_release);
        encoded = (uint32_t)(start + (pointer - base));
    }
    ReleaseSRWLockExclusive(&host_lock);
    return encoded;
}

static unsigned char *resolve_host_address(uint32_t address)
{
    if (address < host_start || address >= host_limit)
        return (unsigned char *)(uintptr_t)address;
    const size_t count = atomic_load_explicit(&host_count, memory_order_acquire);
    for (size_t index = 0; index < count; ++index) {
        const struct region *region = &host_regions[index];
        uint32_t offset = address - region->address;
        if (offset < region->length)
            return (unsigned char *)((uintptr_t)region->memory + offset);
    }
    /* A non-address payload in a union, e.g. GEM's packed OB_SPEC. */
    return (unsigned char *)(uintptr_t)address;
}

unsigned char *st_pointer(uint32_t address)
{
    unsigned char *pointer = NULL;
    if (!st_try_pointer(address, &pointer))
        return resolve_host_address(address);
    return pointer;
}

uint32_t st_address(const void *pointer)
{
    uint32_t address = 0;
    if (!st_try_address(pointer, &address))
        return register_host_address((uintptr_t)pointer);
    return address;
}

st_cursor_fn st_cursor_routine(uint32_t address)
{
    st_cursor_fn callback = NULL;
    if (!st_try_cursor(address, &callback))
        return (st_cursor_fn)(uintptr_t)resolve_host_address(address);
    return callback;
}

uint32_t st_cursor_address(st_cursor_fn callback)
{
    if (!callback)
        return 0;
    for (size_t index = 0; index < cursor_count; ++index) {
        if (callback == cursors[index].callback)
            return cursors[index].address;
    }
    return register_host_address((uintptr_t)callback);
}
