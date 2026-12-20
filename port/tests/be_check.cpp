// NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast,cppcoreguidelines-narrowing-conversions): be<T> views of raw memory
/* Checks be<T>: values in memory are big-endian, and decompiler-style C works on them unchanged. */
#include <cstdio>
#include "check.hpp"
#include "be.hpp"

struct OBJECT_TEST { be<short> ob_next, ob_head; be<void *> ob_spec; };
typedef void code(...);


static void write_through(be<short> *pointer, short new_value) { *pointer = new_value; }     /* a callee writing through a pointer */

int main()
{
    unsigned char memory[32] = { 0x12, 0x34, 0x56, 0x78, 0xFF, 0xFE };
    be<short> *short_pointer = reinterpret_cast<be<short> *>(memory);
    be<long> *long_pointer = reinterpret_cast<be<long> *>(memory);
    check(*short_pointer == 0x1234 && short_pointer[1] == 0x5678 && *long_pointer == 0x12345678 && short_pointer[2] == -2);
    *short_pointer = 0x0102;
    check(memory[0] == 0x01 && memory[1] == 0x02);
    *short_pointer += 0x10; short_pointer[1] |= 0x8000; (*short_pointer)++;
    check(memory[1] == 0x13 && memory[2] == 0xD6);
    short local = *reinterpret_cast<be<short> *>(memory + 2) >> 8;                   /* decompiler-style cast + deref */
    check(local == (short)0xFFD6);
    check(memory[0] == 0x01 && *(unsigned char *)memory == 1);       /* bytes are bytes: first byte = high */

    be<short> taken{};                                                 /* local whose address is taken */
    write_through(&taken, 0x4567);
    check(taken == 0x4567 && taken.bytes[0] == 0x45);

    OBJECT_TEST tree[2] = {};
    OBJECT_TEST *tree_pointer = tree;
    tree_pointer[1].ob_head = 7; tree_pointer->ob_spec = memory;
    check(tree[1].ob_head == 7 && (unsigned char *)(void *)tree_pointer->ob_spec == memory && sizeof(OBJECT_TEST) == 8);

    be<be<short> *> *pointer_pointer = reinterpret_cast<be<be<short> *> *>(memory + 8);           /* a pointer stored in memory */
    *pointer_pointer = short_pointer;
    check(**pointer_pointer == 0x0113 && (*pointer_pointer)[1] == (short)0xD678);
    be<long> counter = 5;
    counter <<= 2;
    check(counter == 20 && sizeof(be<long>) == 4 && alignof(be<long>) == 1);

    // The host can relocate code, heap and stack above the four-byte range.
    static_assert(sizeof(void *) == 8 && sizeof(be<void *>) == 4);
    static_assert(sizeof(be<code *>) == 4 && sizeof(be<double>) == 8);
    const auto address = st_address(memory);
    check(st_pointer(address) == memory && st_address(memory + 31) == address + 31);
    check(st_ptr<void *>(address + 5) == memory + 5);
    be<void *> packed{};
    be_write32(packed.bytes, 0xff001170u);
    check(static_cast<uint32_t>(packed) == 0xff001170u);
    be<long (*)(short)> callback = +[](short number) -> long { return number + 10; };
    auto saved_callback = callback;
    callback = nullptr;
    check(callback == nullptr && saved_callback.get()(7) == 17);
    return check_result("be_check");
}
// NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast,cppcoreguidelines-narrowing-conversions)
