/* Checks the placeholder layer (src/win): GEMDOS files in the data folder, memory, loader blocks and
   the direct-call table. Exit code 0 = all passed. */
#include <stdio.h>
#include "check.hpp"
#include <stdlib.h>
#include "creator.h"
#include "stubs.h"
#include "loader_addresses.hpp"
#include "loader_entries.hpp"
#include <array>

static void check_transform(transform_entry *matches)
{
    std::array<unsigned char, 0x1F> filter{};
    loader_word(loader_var::decoded) = 0x94;
    loader_byte(loader_var::decoded_note) = 65;
    loader_word(loader_var::decoded_velocity) = 89;
    check(matches(filter.data()) == 1);

    filter.at(0) = 1;
    filter.at(0x18) = 0x90;
    loader_word(loader_var::decoded) = 0x84;
    check(matches(filter.data()) == 1);          /* Note On includes its Note Off */
    loader_word(loader_var::decoded) = 0xB4;
    check(matches(filter.data()) == 0);
    loader_word(loader_var::decoded) = 0x94;

    /* Channel equals 4, note in [65, 70), velocity outside [40, 89). */
    filter.at(0) = 0xE5;
    filter.at(0x19) = 4;
    filter.at(0x1B) = 65;
    filter.at(0x1C) = 70;
    filter.at(0x1D) = 40;
    filter.at(0x1E) = 89;
    check(matches(filter.data()) == 1);
    loader_word(loader_var::decoded_velocity) = 40;
    check(matches(filter.data()) == 0);
    loader_word(loader_var::decoded_velocity) = 39;
    loader_byte(loader_var::decoded_note) = 70;
    check(matches(filter.data()) == 0);
    loader_byte(loader_var::decoded_note) = 65;
    filter.at(0x1C) = 65;
    check(matches(filter.data()) == 1);          /* equal bounds, low still matches */
    filter.at(0x19) = 3;
    check(matches(filter.data()) == 0);
}

int main(void)
{
    /* Use the isolated CTest drive, including an actual binary round trip. */
    char path[] = "C:\\STUBTEST.DAT";
    std::array<unsigned char, 6> payload{0x43, 0, 0x0D, 0x0A, 0x1A, 0xFF};
    unsigned char dta[44] = { 0 };
    Fsetdta(dta);
    if (Fsfirst(path, 0x37) == 0) {
        check(false);  /* Never overwrite an existing file when run manually. */
        return 1;
    }
    long handle = Fcreate(path, 0);
    check(handle > 0);
    if (handle > 0) {
        check(Fwrite((short)handle, payload.size(), payload.data()) == (long)payload.size());
        check(Fclose((short)handle) == 0);
    }
    handle = Fopen(path, 0);
    check(handle > 0);
    if (handle > 0) {
        decltype(payload) result{};
        check(Fread((short)handle, result.size(), result.data()) == (long)payload.size());
        check(result == payload);
        check(Fseek(0, (short)handle, 2) == (long)payload.size());
        check(Fclose((short)handle) == 0);
    }
    check(Fsfirst("\\STUBTEST.DAT", 0) == 0 && be_read32(dta + 26) == payload.size());
    check(Fdelete(path) == 0);
    check(Fopen(path, 0) == -33);

    /* memory */
    const long available = static_cast<long>(reinterpret_cast<uintptr_t>(Malloc(-1)));
    char *block = static_cast<char *>(Malloc(999));
    check(block != nullptr && block[998] == 0);
    check((st_address(block) & 0xFF) == 0xBA);   /* first block in the Hatari startup trace */
    check(static_cast<long>(reinterpret_cast<uintptr_t>(Malloc(-1))) == available - 1000);  /* GEMDOS rounds up to an even size */
    check(Malloc(available) == nullptr);
    check(block != nullptr && Malloc(4) == block + 1000);

    /* loader: variable block with song memory, direct-call table, status word */
    LOADER_VARS *vars = st_ptr<LOADER_VARS *>(svc_0E());
    check(static_cast<void *>(vars) == static_cast<void *>(loader_address(0x4A154))
          && static_cast<void *>(vars->song_base) != nullptr
          && static_cast<uint32_t>(vars->mem_end) == UINT32_MAX);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): svc_33 returns the address as a long
    const auto &table = *st_ptr<const LoaderEntries *>(svc_33());
    check(table.decode != nullptr && table.encode != nullptr && table.find_position != nullptr);
    check(loader_word(loader_var::tempo) == 12000);
    check(loader_long(loader_var::transform_offsets + 4) == 0x664);
    check(loader_byte(loader_var::notes_off_table) == 0xB0);
    check(loader_pointer(0x4A290) == loader_address(0x4355C));
    check(loader_pointer(0x4A24C) == loader_address(0x40A0E));
    check_transform(table.transform);
    (*table.score_message)(-5);
    (*table.second_message)(0x1234);
    check(loader_word(loader_var::score_task_message) == -5);
    check(loader_word(loader_var::second_task_message) == 0x1234);
    check(svc_34() == st_number<long>(loader_address(loader_var::second_task)));
    check(svc_11() == st_number<long>(loader_address(0x49F86)));
    check(clab_check_trap8_handler() == 1);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): the program's variadic trap call
    check(clab_trap8(3, 1234L, 0L) == 1234);

    /* GEM values of an ST in high resolution */
    be<short> word_1{}, word_2{}, word_3{}, word_4{};                        /* GEM writes results in Atari order */
    wind_get(0, 4, &word_1, &word_2, &word_3, &word_4);
    check(word_1 == 0 && word_2 == 19 && word_3 == 640 && word_4 == 381);
    check(form_alert(2, "[1][Test alert][OK|Cancel]") == 2);
    check(Getrez() == 2 && Logbase() != nullptr);
    check(stub_count() > 5);

    return check_result("stubs_check");
}
