// Atari GEM pointers, drawn by Windows separately from the ST framebuffer.
// A two-plane monochrome cursor preserves transparent, white, black and
// inverted pixels (the centre of the thin cross) without filtering the mask.
#define NOMINMAX
#include "st_cursor.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

int display_cursor_size(RECT client);

namespace {

constexpr int side = 16;
constexpr int form_count = 8;
struct Form {
    int hot_x{}, hot_y{};
    std::array<std::uint16_t, side> mask{}, data{};
};

#include "pointers.inc"

// Scales a 16x16 GEM form to size x size pixels by nearest-neighbour sampling of pixel centres.
// Returns nullptr if Windows cannot create the cursor.
HCURSOR create_pointer(const Form &form, int size)
{
    // CreateBitmap pads monochrome scanlines to a whole 16-bit word.
    const int stride = ((size + 15) / 16) * 2;
    const int plane = size * stride;
    std::vector<unsigned char> bits(plane * 2, 0);
    const auto sample = [size](int pixel) { return (2 * pixel + 1) * side / (2 * size); };
    for (int y = 0; y < size; ++y) {
        const auto row = sample(y);
        for (int x = 0; x < size; ++x) {
            const auto source = 0x8000u >> sample(x);
            const bool mask = (form.mask[row] & source) != 0;
            const bool data = (form.data[row] & source) != 0;
            const auto index = y * stride + x / 8;
            const auto bit = static_cast<unsigned char>(0x80u >> (x % 8));
            // Windows applies (destination AND top half) XOR bottom half.
            if (!mask)
                bits[index] |= bit;
            if (mask != data)
                bits[plane + index] |= bit;
        }
    }
    // Hot spot at the centre of the scaled source pixel; a hot spot on the edge stays on the edge.
    const auto hotspot = [size](int pixel) -> DWORD { return pixel == 0 ? 0 : (2 * pixel + 1) * size / (2 * side); };
    ICONINFO info{};
    info.xHotspot = hotspot(form.hot_x);
    info.yHotspot = hotspot(form.hot_y);
    info.hbmMask = CreateBitmap(size, size * 2, 1, 1, bits.data());
    if (!info.hbmMask)
        return nullptr;
    HCURSOR cursor = CreateIconIndirect(&info);
    DeleteObject(info.hbmMask);
    return cursor;
}

// A resize replaces only the affected pointer. Select its replacement before
// releasing the old one. Shared Windows fallback cursors are never destroyed.
struct Slot {
    HCURSOR cursor{};
    int size{};
    bool owned{};
    ~Slot()
    {
        if (owned)
            DestroyCursor(cursor);
    }

    void select(int shape, int pixels)
    {
        if (size == pixels && cursor) {
            SetCursor(cursor);
            return;
        }
        HCURSOR next = create_pointer(pointers.at(shape), pixels);
        const bool custom = next != nullptr;
        if (!custom) {
            // In GEM order: ARROW, TEXT_CRSR, BUSY_BEE, POINT_HAND, FLAT_HAND, THIN_CROSS, THICK_CROSS, OUTLN_CROSS.
            static const std::array<LPCSTR, form_count> defaults = {IDC_ARROW,   IDC_IBEAM, IDC_WAIT,  IDC_HAND,
                                                                    IDC_SIZEALL, IDC_CROSS, IDC_CROSS, IDC_CROSS};
            next = LoadCursorA(nullptr, defaults.at(shape));
        }
        SetCursor(next);
        if (owned)
            DestroyCursor(cursor);
        cursor = next;
        owned = custom;
        size = pixels;
    }
};

} // namespace

void st_cursor_set(HWND window, int shape)
{
    if (shape < 0) {
        SetCursor(nullptr);
        return;
    }
    RECT client{};
    GetClientRect(window, &client);
    const int size = display_cursor_size(client);
    static thread_local std::array<Slot, form_count> cache;
    if (shape >= form_count)
        shape = 0;
    cache.at(shape).select(shape, size);
}

void st_cursor_refresh(HWND window, int shape)
{
    // Asynchronous GEM requests must not change the cursor over a dialog,
    // a title bar, or another application.
    const HWND capture = GetCapture();
    if (capture && capture != window)
        return;
    if (!capture) {
        POINT p{};
        RECT client{};
        if (!GetCursorPos(&p) || WindowFromPoint(p) != window || !ScreenToClient(window, &p) ||
            !GetClientRect(window, &client) || !PtInRect(&client, p))
            return;
    }
    st_cursor_set(window, shape);
}
