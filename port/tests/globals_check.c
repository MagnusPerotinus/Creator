/* Checks the original memory image: strings in DATA, zero BSS, pointer fix-ups. Exit code 0 = all passed. */
#include <cstdio>
#include "check.hpp"
#include <cstring>
#define CREATOR_NO_PROTOTYPES
#include "creator.h"

/* The ST stores callback addresses as big-endian longwords. Exercise the
   signatures through the actual slots, including the no-item sentinel. */
static void check_callbacks()
{
    hook_138194 = +[]() -> short { return -3; };
    saved_input_hook = hook_138194;
    hook_138194 = nullptr;
    hook_138194 = saved_input_hook;
    check((*hook_138194)() == -3);

    hook_138180 = +[](short item) -> short { return item; };
    check((*hook_138180)(-1) == -1);

    hook_138178 = +[](long value) { check(value == 0x12345678L); };
    (*hook_138178)(0x12345678L);

    hook_138170 = +[](long value, short field, void *descriptor, void *data, long context) {
        check(value == -65537 && field == 3);
        check(descriptor == &frame_left && data == &frame_top && context == 0x10203040L);
    };
    (*hook_138170)(-65537, 3, &frame_left, &frame_top, 0x10203040L);

    hook_138174 = +[](int count, int challenge) -> short {
        check(count == 7 && challenge == -2);
        return 0x1200;
    };
    check((*hook_138174)(7, -2) == 0x1200);

    hook_138678 = +[](short column, short row, short width, void *entry,
                     short last_row, short length, short start) {
        check(column == -4 && row == 5 && width == 640 && entry == &frame_left);
        check(last_row == 3 && length == 10 && start == 8);
    };
    (*hook_138678)(-4, 5, 640, &frame_left, 3, 10, 8);

    ldr_direct_1 = +[](long position) { return position + 1; };
    check((*ldr_direct_1)(0x1234FFFFL) == 0x12350000L);
}

int main()
{
    check(strcmp(s_MThd_001346b9, "MThd") == 0);
    check(strcmp(s_NOTATOR_FTN_00134e71, "NOTATOR.FTN") == 0);
    check(strcmp(s_par_tab_00134e7d, "par.tab") == 0);
    check((void *)&s_par_tab_00134e7d == (void *)(atari_mem + 0x134E7D - ATARI_BASE));
    check(atari_mem[ATARI_MEM_SIZE - 1] == 0 && atari_mem[0x138116 - ATARI_BASE] == 0);   /* BSS */
    check(atari_sysvars[0x4BA] == 0);

    /* aes_parblk (0x131208) holds pointers to the GEM arrays; after the fix-ups they point into atari_mem */
    atari_mem_fix_pointers();
    be<void *> *parblk = (be<void *> *)(atari_mem + 0x131208 - ATARI_BASE);   /* stored big-endian */
    check((void *)parblk[0] == atari_mem + 0x1397C4 - ATARI_BASE);    /* gem_control */
    check((void *)parblk[1] == atari_mem + 0x1397E2 - ATARI_BASE);    /* gem_global */

    check_callbacks();
    return check_result("globals_check");
}
