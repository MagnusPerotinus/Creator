/* Checks the Pure C runtime replacement (src/runtime/purec_runtime.c). Exit code 0 = all passed. */
#include <cstdio>
#include "check.hpp"
#include "creator.h"



int main()
{
    char buffer[32];
    check(pc_strcpy(buffer, "Creator") == buffer);
    pc_strcat(buffer, " 3.1");
    check(buffer[7] == ' ' && buffer[10] == '1' && buffer[11] == 0);

    check(pc_atoi("123") == 123 && pc_atoi("  -42") == -42 && pc_atoi("+7x") == 7);
    check(pc_atoi("40000") == (short)40000);               /* 16-bit int wraps as in Pure C */

    check(pc_isdigit('5') == -1 && pc_isdigit('a') == 0);   /* Pure C returns -1 for true */
    check(pc_atoi("\t\r\n\v\f 12") == 12);
    for (int c = 0; c < 256; ++c) {
        const auto value = static_cast<short>(0x1200 | c);
        bool lower = c >= 'a' && c <= 'z';
        check(pc_islower(value) == (lower ? 4 : 0));
        check(pc_isupper(value) == (c >= 'A' && c <= 'Z' ? 8 : 0));
        check(pc_char_translate(value) == (lower ? value - 32 : value));
    }
    check(pc_abs(-5) == 5 && pc_abs(5) == 5);

    check(pc_lmul(100000, 3) == 300000 && pc_lmul(-4, 5) == -20);
    check(pc_ldiv(-7, 2) == -3 && pc_lmod(-7, 2) == -1 && pc_lmod(7, -2) == 1);
    check(pc_ldiv(5, 0) == 0);
    check(pc_uldiv(0xFFFFFFFFul, 16) == 0x0FFFFFFFul && pc_ulmul(0x10000ul, 0x10000ul) == 0);

    return check_result("runtime_check");
}
