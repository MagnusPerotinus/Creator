/* Line-A initialisation ($A000) for the port. The original returned the Line-A variable block in
   D0 and a table of three system font headers (6x6, 8x8, 8x16) in A1; linea_get_vars stores them in globals.
   The high-resolution block and all three fixed-pitch fonts are local. */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>


#include "creator.h"
#include "stubs.h"

const unsigned char *linea_font(int index, int *width, int *height, int *form_width, int *top);

namespace {

/* Atari font header (fonthdr), 88 bytes, in Atari byte order like all program memory; the program reads
   dat_table at 0x4C. The layout is the ST's, so the name is a plain char array. */
constexpr std::size_t font_name_size = 32;
#pragma pack(push, 2)
struct FontHeader {
    be<short> identifier, size;
    char name[font_name_size];   // NOLINT(cppcoreguidelines-avoid-c-arrays): the ST's fonthdr layout
    be<short> first_ade, last_ade, top, ascent, half, descent, bottom;
    be<short> max_char_width, max_cell_width, left_offset, right_offset, thicken, ul_size, lighten, skew, flags;
    be<void *> hor_table, off_table, dat_table;
    be<short> form_width, form_height;
    be<void *> next_font;
};
#pragma pack(pop)
constexpr std::size_t font_header_size = 88;
static_assert(sizeof(FontHeader) == font_header_size, "Atari font header size");

constexpr std::size_t font_count = 3;             /* 0 = 6x6, 1 = 8x8, 2 = 8x16 */
constexpr int glyph_count = 256;
constexpr int bits_per_byte = 8;
constexpr std::size_t offset_count = glyph_count + 1;   /* character offsets, one more for the end */

struct FontSize {
    int width;
    int height;
    int top;                                      /* the ST's baseline */
    short points;
    std::string_view name;
};
constexpr std::array<FontSize, font_count> font_sizes{{
    {6, 6, 4, 8, "6x6 system font"},
    {8, 8, 6, 9, "8x8 system font"},
    {8, 16, 13, 10, "8x16 system font"},
}};

constexpr int form_width_of(const FontSize &size) { return glyph_count * size.width / bits_per_byte; }   /* bytes per row */
constexpr std::size_t form_size_of(const FontSize &size)
{
    return static_cast<std::size_t>(form_width_of(size)) * static_cast<std::size_t>(size.height);
}

/* Line-A variables lie on both sides of the base address (negative offsets up to -0x38E). */
constexpr std::size_t linea_block_size = 0x1000;
constexpr std::ptrdiff_t linea_base = 0x800;

struct LineaState {
    std::array<FontHeader, font_count> fonts{};
    std::array<std::array<be<unsigned short>, offset_count>, font_count> char_offsets{};
    std::array<std::vector<unsigned char>, font_count> forms{std::vector<unsigned char>(form_size_of(font_sizes.at(0))),
                                                             std::vector<unsigned char>(form_size_of(font_sizes.at(1))),
                                                             std::vector<unsigned char>(form_size_of(font_sizes.at(2)))};
    std::array<unsigned char, linea_block_size> block{};
};

#include "glyphs.inc"

/* GEM stores all characters on a single scanline for each glyph row.
   Pack the six-pixel face just as tightly as the two eight-pixel faces. */
template<size_t Height>
void pack_font(std::span<unsigned char> form, const unsigned char (&glyphs)[glyph_count][Height], size_t width)
{
    for (size_t ch = 0; ch < glyph_count; ++ch) {
        for (size_t row = 0; row < Height; ++row) {
            for (size_t x = 0; x < width; ++x) {
                const size_t bit = (row * glyph_count + ch) * width + x;
                if (glyphs[ch][row] & (1U << (width - 1 - x)))
                    form[bit / 8] |= 0x80 >> (bit % 8);
            }
        }
    }
}

LineaState &linea()
{
    static LineaState state = [] {
        LineaState result{};
        pack_font(result.forms[0], tiny, 6);
        pack_font(result.forms[1], small, 8);
        pack_font(result.forms[2], system_face, 8);
        return result;
    }();
    return state;
}

/* Fills the fonthdr of system font `index`: metrics, its offset table, its packed glyph form and the link to the
   next font. */
void set_font(LineaState &state, std::size_t index)
{
    constexpr short pattern = 0x5555;             /* lighten and skew masks */
    constexpr short monospaced = 0x0C;            /* flags bit 2: Motorola byte order, bit 3: monospaced
                                                     (bit 1 clear: no horizontal offset table; bit 0: system font) */

    const FontSize &size = font_sizes.at(index);
    const auto width = static_cast<short>(size.width);
    const auto height = static_cast<short>(size.height);
    FontHeader &font = state.fonts.at(index);
    font = FontHeader{};
    font.identifier = 1;
    font.size = size.points;
    std::ranges::copy(size.name.substr(0, sizeof font.name - 1), std::begin(font.name));
    font.first_ade = 0;
    font.last_ade = glyph_count - 1;
    font.top = static_cast<short>(size.top);
    font.ascent = index == 2 ? 11 : static_cast<short>(size.top);
    font.half = static_cast<short>(height / 2);
    font.descent = font.bottom = index == 2 ? 2 : 1;
    font.max_char_width = width - 1;
    font.max_cell_width = width;
    font.left_offset = index == 0 ? 0 : 1;
    font.right_offset = index == 2 ? 7 : 3;
    font.thicken = font.ul_size = 1;
    font.lighten = pattern;
    font.skew = index == 0 ? static_cast<short>(0xAAAA) : pattern;
    font.flags = monospaced | (index == 1 ? 1 : 0);
    auto &offsets = state.char_offsets.at(index);
    for (size_t ch = 0; ch < offsets.size(); ++ch)
        offsets[ch] = static_cast<unsigned short>(ch * width);
    font.off_table = static_cast<void *>(offsets.data());
    font.dat_table = static_cast<void *>(state.forms.at(index).data());
    font.form_width = static_cast<short>(form_width_of(size));   /* bytes per glyph row of the whole font */
    font.form_height = height;
    font.next_font = index + 1 < font_count ? static_cast<void *>(&state.fonts.at(index + 1)) : nullptr;
}

/* a word of the Line-A variable block at an offset from its base */
void set_linea_word(LineaState &state, std::ptrdiff_t offset, short value)
{
    be_write16(std::span(state.block).subspan(static_cast<std::size_t>(linea_base + offset), 2).data(),
               static_cast<std::uint16_t>(value));
}

}  // namespace

/* For v_gtext (gem_vdi.c): font 0 = 6x6, 1 = 8x8, 2 = 8x16; the glyph form, its sizes and the baseline. */
const unsigned char *linea_font(int index, int *width, int *height, int *form_width, int *top)
{
    LineaState &state = linea();
    const auto font = static_cast<std::size_t>(index);
    const FontSize &size = font_sizes.at(font);
    *width = size.width;
    *height = size.height;
    *top = size.top;
    *form_width = form_width_of(size);
    return state.forms.at(font).data();
}

void linea_get_vars()
{
    /* Line-A variables of ST high resolution */
    constexpr std::ptrdiff_t v_planes = 0x00;     /* bit planes */
    constexpr std::ptrdiff_t v_lin_wr = 0x02;     /* bytes per screen line */
    constexpr std::ptrdiff_t v_cel_ht = -0x2E;    /* text cell height */
    constexpr std::ptrdiff_t v_cel_mx = -0x2C;    /* last text column */
    constexpr std::ptrdiff_t v_cel_my = -0x2A;    /* last text line */
    constexpr std::ptrdiff_t v_rez_hz = -0x0C;    /* screen width in pixels */
    constexpr std::ptrdiff_t v_rez_vt = -0x04;    /* screen height in pixels */
    constexpr std::ptrdiff_t bytes_lin = -0x02;   /* bytes per screen line (copy of v_lin_wr) */
    constexpr short screen_width = 640;
    constexpr short screen_height = 400;
    constexpr short line_bytes = 80;
    constexpr short cell_height = 16;
    constexpr short last_column = 79;
    constexpr short last_line = 24;

    stub_once("linea_get_vars (Line-A $A000)");
    LineaState &state = linea();
    for (std::size_t index = 0; index < font_count; index++) {
        set_font(state, index);
    }
    set_linea_word(state, v_planes, 1);           /* monochrome */
    set_linea_word(state, v_lin_wr, line_bytes);
    set_linea_word(state, v_cel_ht, cell_height);
    set_linea_word(state, v_cel_mx, last_column);
    set_linea_word(state, v_cel_my, last_line);
    set_linea_word(state, v_rez_hz, screen_width);
    set_linea_word(state, v_rez_vt, screen_height);
    set_linea_word(state, bytes_lin, line_bytes);
    /* (the program's globals are places in its memory image: the macros of creator.h reach them with casts) */
    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-pointer-arithmetic)
    // NOLINTBEGIN(cppcoreguidelines-pro-type-cstyle-cast)
    linea_vars = static_cast<void *>(std::span(state.block).subspan(linea_base).data());
    linea_font_6x6 = static_cast<void *>(&state.fonts.at(0));
    linea_font_8x8 = static_cast<void *>(&state.fonts.at(1));
    linea_font_8x16 = static_cast<void *>(&state.fonts.at(2));
    // NOLINTEND(cppcoreguidelines-pro-type-cstyle-cast)
    // NOLINTEND(cppcoreguidelines-pro-bounds-array-to-pointer-decay,cppcoreguidelines-pro-bounds-pointer-arithmetic)
}
