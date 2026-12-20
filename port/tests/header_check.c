/* Checks the shared header: sizes, Ghidra helpers and byte-order helpers. Exit code 0 = all passed. */
#include <cstddef>
#include "check.hpp"
#include <cstdio>
#define CREATOR_NO_PROTOTYPES
#include "creator.h"



int main()
{
    check(sizeof(undefined2) == 2 && sizeof(undefined4) == 4 && sizeof(ulong) == 4 && sizeof(word) == 2);
    check(offsetof(OBJECT, ob_spec) == 12 && offsetof(OBJECT, ob_x) == 16);
    check(offsetof(TEDINFO, te_font) == 12);
    check(offsetof(LOADER_VARS, dongle_routine) == 0x2C && offsetof(LOADER_VARS, events_end) == 0x8C);
    check(offsetof(EVENT, data) == 4);

    check(CONCAT22(0x1234, 0xABCD) == 0x1234ABCDu);
    check(CONCAT11(0x12, 0x34) == 0x1234);
    check(CONCAT31(0x123456, 0x78) == 0x12345678u);
    check(CONCAT13(0x12, 0x345678) == 0x12345678u);
    check(CONCAT12(0x12, 0x3456) == 0x123456u);
    check(CONCAT21(0x1234, 0x56) == 0x123456u);
    check(SUB42(0x12345678u, 2) == 0x1234 && SUB42(0x12345678u, 0) == 0x5678);
    check(SUB41(0x12345678u, 3) == 0x12);

    uint32_t whole = 0x12345678u;
    short half = 0x1234;
    check(PIECE2(whole, 0) == 0x1234 && PIECE2(whole, 2) == 0x5678 && PIECE1(whole, 3) == 0x78);
    check(PIECE3(whole, 1) == 0x345678u && PIECE1(half, 0) == 0x12);
    PIECE_SET(whole, 2, 2, 0xABCD);
    check(whole == 0x1234ABCDu);
    PIECE_SET(whole, 0, 1, 0xEE);
    check(whole == 0xEE34ABCDu);

    check(CARRY4(0xFFFFFFFFu, 1) && !CARRY4(1, 1));
    check(SCARRY2(0x7FFF, 1) && !SCARRY2(1, 1));
    check(SBORROW2((int16_t)0x8000, 1) && !SBORROW2(5, 1));

    uint8_t buf[4];
    be_write32(buf, 0x03197F23u);
    check(buf[0] == 0x03 && buf[3] == 0x23 && be_read32(buf) == 0x03197F23u);
    be_write16(buf, 0xABCD);
    check(buf[0] == 0xAB && be_read16(buf) == 0xABCD);
    check(swap16(0x1234) == 0x3412 && swap32(0x12345678u) == 0x78563412u);

    return check_result("header_check");
}
