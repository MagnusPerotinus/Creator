/* be<T>: a value of type T stored in Atari (big-endian) byte order. The program's memory - the original
   image, song memory, files - stays exactly as on the ST; the decompiled code reaches it through be<T>
   pointers, lvalues and struct fields, which convert on every read and write. Pointer fields use four bytes even on x64.
   Other fields use sizeof(T). All have alignment 1, so pointer arithmetic and layouts stay those of the 68000. */
#ifndef BE_HPP
#define BE_HPP

#include <cstddef>
#include <stdint.h>
#include <string.h>
#include <type_traits>
#include "st_address.h"
#include "st_bytes.h"

/* Only the Atari side of the interface uses 32-bit addresses. The result
   type preserves signed arithmetic and partial-register reads in the export. */
template <class Number, class Pointer>
inline Number st_number(Pointer pointer)
{
    if constexpr (std::is_same_v<Pointer, st_cursor_fn>)
        return static_cast<Number>(st_cursor_address(pointer));
    else
        return static_cast<Number>(st_address(reinterpret_cast<const void *>(reinterpret_cast<uintptr_t>(pointer))));
}

template <class Value>
inline uint32_t st_bits(Value value)
{
    if constexpr (std::is_pointer_v<Value>)
        return st_number<uint32_t>(value);
    else
        return static_cast<uint32_t>(value);
}

template <class Pointer>
inline Pointer st_ptr(uint32_t address)
{
    if constexpr (std::is_same_v<Pointer, st_cursor_fn>)
        return st_cursor_routine(address);
    else
        return reinterpret_cast<Pointer>(reinterpret_cast<uintptr_t>(st_pointer(address)));
}

template <typename V, typename = void> struct be_byte_pointer : std::false_type {};
template <typename V>
struct be_byte_pointer<V, std::enable_if_t<std::is_pointer_v<V> && !std::is_void_v<std::remove_pointer_t<V>> &&
                                           !std::is_function_v<std::remove_pointer_t<V>>>>
    : std::bool_constant<sizeof(std::remove_pointer_t<V>) == 1> {};

template <typename T>
struct be {
    static constexpr size_t width = std::is_pointer_v<T> ? 4 : sizeof(T);
    unsigned char bytes[width];

    T get() const
    {
        if constexpr (std::is_pointer_v<T> && sizeof(T) > width)
            return st_ptr<T>(be_read32(bytes));
        uint64_t raw = 0;
        for (unsigned index = 0; index < width; index++)
            raw = (raw << 8) | bytes[index];
        T value;
        if (sizeof(T) == 8) { memcpy(&value, &raw, 8); }
        else if (sizeof(T) == 4) { uint32_t raw_value = (uint32_t)raw; memcpy(&value, &raw_value, 4); }
        else if (sizeof(T) == 2) { uint16_t raw_value = (uint16_t)raw; memcpy(&value, &raw_value, 2); }
        else { uint8_t new_value = (uint8_t)raw; memcpy(&value, &new_value, 1); }
        return value;
    }

    void set(T value)
    {
        if constexpr (std::is_pointer_v<T> && sizeof(T) > width) {
            be_write32(bytes, st_number<uint32_t>(value));
            return;
        }
        uint64_t raw = 0;
        if (sizeof(T) == 8) memcpy(&raw, &value, 8);
        else if (sizeof(T) == 4) { uint32_t raw_value; memcpy(&raw_value, &value, 4); raw = raw_value; }
        else if (sizeof(T) == 2) { uint16_t raw_value; memcpy(&raw_value, &value, 2); raw = raw_value; }
        else { uint8_t new_value; memcpy(&new_value, &value, 1); raw = new_value; }
        for (int index = (int)width - 1; index >= 0; index--) { bytes[index] = (unsigned char)raw; raw >>= 8; }
    }

    be() = default;
    be(T value) { set(value); }
    /* user-written copy: makes be<T> non-trivially copyable, so passing one through `...` (unprototyped or
       varargs calls) is diagnosed (-Werror=conditionally-supported) instead of silently passing the bytes */
    be(const be &other) { memcpy(bytes, other.bytes, width); }
    be &operator=(const be &other) { memcpy(bytes, other.bytes, width); return *this; }
    operator T() const { return get(); }
    bool operator==(const be &other) const requires std::is_pointer_v<T>
    {
        return be_read32(bytes) == be_read32(other.bytes);
    }
    bool operator==(T other) const requires std::is_pointer_v<T> { return get() == other; }
    bool operator==(std::nullptr_t) const requires std::is_pointer_v<T> { return be_read32(bytes) == 0; }
    template <class Index> T operator+(Index index) const requires be_byte_pointer<T>::value
    {
        return get() + index;
    }
    template <class Index> decltype(auto) operator[](Index index) const requires be_byte_pointer<T>::value
    {
        return get()[index];
    }
    decltype(auto) operator*() const requires be_byte_pointer<T>::value { return *get(); }
    /* explicit casts as the decompiled C writes them: (int)pointer_field, (void *)long_value, (code *)value */
    template <typename U, typename = std::enable_if_t<!std::is_same_v<U, T> && !std::is_class_v<U>>>
    explicit operator U() const
    {
        /* OB_SPEC may contain packed colour bits. Numeric reads must
           preserve that value without attempting to resolve a pointer. */
        if constexpr (sizeof(uintptr_t) > 4 && std::is_pointer_v<T> && std::is_integral_v<U>)
            return static_cast<U>(be_read32(bytes));
        else if constexpr (sizeof(uintptr_t) > 4 && std::is_pointer_v<U> && std::is_integral_v<T> && width == 4)
            return st_ptr<U>(be_read32(bytes));
        else if constexpr (std::is_pointer_v<U> && (std::is_pointer_v<T> || std::is_integral_v<T>))
            return (U)(uintptr_t)get();                     /* also function <-> data pointers */
        else
            return (U)get();
    }
    /* C converts void * to any object pointer without a cast, and GNU C (with a warning) between the byte
       pointers char * / unsigned char *; be<void *> and be<byte *> do the same */
    template <typename P, typename V = T,
              typename = std::enable_if_t<std::is_same_v<V, void *> ||
                                          (be_byte_pointer<V>::value && be_byte_pointer<P *>::value)>>
    operator P *() const { return (P *)(uintptr_t)get(); }      /* also to function pointers (GNU C) */
    be &operator=(T value) { set(value); return *this; }
    T operator->() const { return get(); }                  /* be<Struct *>: p->field */

    template <typename N> be &operator+=(N amount) { set((T)(get() + amount)); return *this; }
    template <typename N> be &operator-=(N amount) { set((T)(get() - amount)); return *this; }
    template <typename N> be &operator*=(N amount) { set((T)(get() * amount)); return *this; }
    template <typename N> be &operator/=(N amount) { set((T)(get() / amount)); return *this; }
    template <typename N> be &operator%=(N amount) { set((T)(get() % amount)); return *this; }
    template <typename N> be &operator&=(N amount) { set((T)(get() & amount)); return *this; }
    template <typename N> be &operator|=(N amount) { set((T)(get() | amount)); return *this; }
    template <typename N> be &operator^=(N amount) { set((T)(get() ^ amount)); return *this; }
    template <typename N> be &operator<<=(N amount) { set((T)(get() << amount)); return *this; }
    template <typename N> be &operator>>=(N amount) { set((T)(get() >> amount)); return *this; }
    be &operator++() { set((T)(get() + 1)); return *this; }
    be &operator--() { set((T)(get() - 1)); return *this; }
    T operator++(int) { T old = get(); set((T)(old + 1)); return old; }
    T operator--(int) { T old = get(); set((T)(old - 1)); return old; }
};

/* GNU C arithmetic on void * (counts bytes), as the decompiled code uses it on stored void pointers */
template <typename N, typename = std::enable_if_t<std::is_integral_v<N>>>
inline void *operator+(const be<void *> &pointer, N amount) { return (char *)pointer.get() + amount; }
template <typename N, typename = std::enable_if_t<std::is_integral_v<N>>>
inline void *operator+(N amount, const be<void *> &pointer) { return (char *)pointer.get() + amount; }
template <typename N, typename = std::enable_if_t<std::is_integral_v<N>>>
inline void *operator-(const be<void *> &pointer, N amount) { return (char *)pointer.get() - amount; }

#endif
