/* Compile the actual exported Atari types and their size assertions. */
#include "creator.h"
#include "loader_entries.hpp"
#include <cassert>
#include <cstddef>
#include <cstdint>

static_assert(sizeof(void *) == 8 && sizeof(be<void *>) == 4);
static_assert(alignof(be<void *>) == 1 && sizeof(be<st_cursor_fn>) == 4);
static_assert(offsetof(LOADER_VARS, event_cursor) == 0x20 && offsetof(LOADER_VARS, events_end) == 0x8c);
static_assert(offsetof(OBJECT, ob_spec) == 12 && offsetof(OBJECT, ob_x) == 16);
static_assert(offsetof(MFDB, fd_w) == 4 && offsetof(TEDINFO, te_font) == 12);

static long decode()
{
    return -27;
}

int main()
{
    static unsigned char song[512]{};
    static char text[64]{};
    assert(reinterpret_cast<uintptr_t>(song) > UINT32_MAX);
    assert(st_map_data(0x210000, song, sizeof song));
    assert(st_map_data(0x140000, text, sizeof text));
    assert(st_map_cursor(0x48e9a, decode));

    LOADER_VARS vars{};
    vars.song_base = song;
    vars.event_cursor = song + 6;
    vars.events_end = song + 500;
    assert(vars.event_cursor.get() == song + 6 && vars.song_base + 6 == song + 6);
    assert(be_read32(vars.events_end.bytes) == 0x2101f4);
    vars.event_cursor = vars.events_end;
    assert(vars.event_cursor.get() == song + 500 && vars.fld_24 == 0);

    TEDINFO info{};
    info.te_ptext = text + 8;
    auto copy = info.te_ptext;
    ++copy;
    *copy.get() = 'X';
    assert(text[9] == 'X' && static_cast<uint32_t>(copy) == 0x140009);
    assert(info.te_ptext.get() == text + 8 && info.te_ptmplt.get() == nullptr);
    OBJECT box{};
    be_write32(box.ob_spec.bytes, 0xff001170u);
    assert(static_cast<uint32_t>(box.ob_spec) == 0xff001170u);
    box.ob_spec = text;
    assert(box.ob_spec.get() == text && static_cast<int>(box.ob_spec) == 0x140000);
    be<uint32_t> address = 0x210006u;
    assert(static_cast<void *>(address) == song + 6);
    MFDB bitmap{};
    bitmap.fd_addr = song;
    bitmap.fd_w = 640;
    assert(bitmap.fd_addr.get() == song && be_read16(bitmap.fd_w.bytes) == 640);

    be<st_cursor_fn> callback = decode;
    assert(be_read32(callback.bytes) == 0x48e9a && callback.get()() == -27);
    be<double> value = -21.5;
    assert(sizeof value == 8 && value.get() == -21.5 && value.bytes[0] == 0xc0);
}
