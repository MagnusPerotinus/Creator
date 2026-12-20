/* AES objects: objc_draw/find/offset, form_center/dial, menu_bar/menu_tnormal and form_alert, drawn with the
   VDI of gem_vdi.c on the logical screen. rsrc_load/rsrc_gaddr and the native tree definitions live in
   resources.c.

   Object trees are arrays of OBJECT in the program's memory and reach the AES calls as plain pointers (the
   ST library's signatures, functions.h); the helpers at the top are the one place that indexes them. */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "creator.h"
#include "gem_alert.hpp"
#include "gem_tree.hpp"
#include "input.h"
#include "script_wait.h"
#include "stubs.h"

void vdi_push();
void vdi_pop();
void vdi_set_font(int index);
bool screen_wait_input(int *x_position, int *y_position, int *key);
void aes_redraw_area(short x_position, short y_position, short width, short height);   /* gem_windows.c */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the ST's logical screen (bios_xbios.c)
extern unsigned char *screen_logical;

using gem::Alert;
using gem::alert_of;
using gem::Box;
using gem::cell_height;
using gem::cell_width;
using gem::menu_height;
using gem::screen_height;
using gem::screen_width;
namespace alert_layout = gem::alert_layout;

namespace {

constexpr std::size_t screen_bytes = 32000;      /* 640 x 400 monochrome */

/* object types */
constexpr int g_box = 20;
constexpr int g_text = 21;
constexpr int g_boxtext = 22;
constexpr int g_image = 23;
constexpr int g_ibox = 25;
constexpr int g_button = 26;
constexpr int g_boxchar = 27;
constexpr int g_string = 28;
constexpr int g_ftext = 29;
constexpr int g_fboxtext = 30;
constexpr int g_icon = 31;
constexpr int g_title = 32;
/* object states */
constexpr unsigned selected = 1;
constexpr unsigned crossed = 2;
constexpr unsigned checked = 4;
constexpr unsigned disabled = 8;
constexpr unsigned outlined = 16;
constexpr unsigned shadowed = 32;
/* object flags */
constexpr unsigned default_flag = 2;
constexpr unsigned exit_flag = 4;
constexpr unsigned hide_tree = 0x80;

/* VDI values */
constexpr short mode_replace = 1;
constexpr short mode_transparent = 2;
constexpr short mode_xor = 3;
constexpr short interior_hollow = 0;
constexpr short interior_solid = 1;
constexpr short interior_pattern = 2;
constexpr int pattern_solid = 7;                  /* of an object's colour word */
constexpr short pattern_grey = 4;
constexpr int black = 1;
constexpr int white = 0;
constexpr int font_small = 0;                     /* 6x6 (vdi_set_font index) */
constexpr int font_system = 2;                    /* 8x16 */
constexpr int small_width = 6;
constexpr int small_height = 6;
constexpr int system_baseline = 13;               /* v_gtext's y is the baseline: pixels below the cell's top */
constexpr int small_baseline = 4;
constexpr int justify_right = 1;
constexpr int justify_centre = 2;
constexpr int ted_small_font = 5;                 /* te_font: the small font */

constexpr unsigned byte_mask = 0xFF;
constexpr unsigned word_mask = 0xFFFF;
constexpr unsigned byte_shift = 8;
constexpr unsigned word_shift = 16;
constexpr unsigned top_shift = 24;
constexpr int bits_per_byte = 8;
constexpr int top_bit = 7;

struct ObjectsState {
    OBJECT *menu_tree = nullptr;
};

ObjectsState &objects()
{
    static ObjectsState state;
    return state;
}

/* ---- the program's memory: object trees, resource fields, addresses ---- */

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): object trees are arrays in the program's memory
OBJECT &node(OBJECT *tree, int index) { return tree[index]; }

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): a field of a resource structure
unsigned char *field(unsigned char *base, std::size_t offset) { return base + offset; }

int word_at(unsigned char *base, std::size_t offset) { return static_cast<std::int16_t>(be_read16(field(base, offset))); }
std::uint32_t long_at(unsigned char *base, std::size_t offset) { return be_read32(field(base, offset)); }

std::uint32_t address_of(const void *pointer)
{
    return st_number<std::uint32_t>(pointer);
}

template <typename T>
T *pointer_to(std::uint32_t address)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): an address from the program's memory
    return st_ptr<T *>(address);
}

std::span<unsigned char, screen_bytes> logical_screen()
{
    return std::span<unsigned char, screen_bytes>(screen_logical, screen_bytes);
}

/* ---- object trees ---- */

/* the parent of `object`: walk the siblings until one's ob_next leads to the parent, whose ob_tail is the
   last sibling; -1 for the root */
int parent(OBJECT *tree, int object)
{
    constexpr int guard_limit = 1000;
    if (object <= 0) {
        return -1;
    }
    for (int guard = 0; guard < guard_limit; guard++) {
        const int next = node(tree, object).ob_next;
        if (next < 0) {
            return -1;
        }
        if (node(tree, next).ob_tail == object) {
            return next;
        }
        object = next;
    }
    return -1;
}

struct Point {
    int x_position = 0;
    int y_position = 0;
};

/* the object's screen position: its ob_x/ob_y plus those of all its parents */
Point absolute(OBJECT *tree, int object)
{
    Point point;
    for (int object_index = object; object_index >= 0; object_index = parent(tree, object_index)) {
        point.x_position += node(tree, object_index).ob_x;
        point.y_position += node(tree, object_index).ob_y;
    }
    return point;
}

/* colour word of boxes and TEDINFOs: border colour, text colour, text replace, pattern, fill colour */
struct Colors {
    int border;
    int text;
    bool replace;
    int pattern;
    int fill;
};

Colors colors_of(unsigned word)
{
    constexpr unsigned border_shift = 12;
    constexpr unsigned text_shift = 8;
    constexpr unsigned replace_shift = 7;
    constexpr unsigned pattern_shift = 4;
    constexpr unsigned colour_mask = 15;
    constexpr unsigned pattern_mask = 7;
    return Colors{static_cast<int>((word >> border_shift) & colour_mask), static_cast<int>((word >> text_shift) & colour_mask),
                  ((word >> replace_shift) & 1U) != 0, static_cast<int>((word >> pattern_shift) & pattern_mask),
                  static_cast<int>(word & colour_mask)};
}

std::array<be<short>, 4> corners(const Box &box)
{
    std::array<be<short>, 4> pxy{};
    pxy.at(0) = static_cast<short>(box.left);
    pxy.at(1) = static_cast<short>(box.top);
    pxy.at(2) = static_cast<short>(box.left + box.width - 1);
    pxy.at(3) = static_cast<short>(box.top + box.height - 1);
    return pxy;
}

void fill_box(const Box &box, int pattern, int color)
{
    std::array<be<short>, 4> pxy = corners(box);
    vswr_mode(0, mode_replace);
    vsf_color(0, static_cast<short>(color));
    vsf_interior(0, pattern == 0 ? interior_hollow : pattern == pattern_solid ? interior_solid : interior_pattern);
    vsf_style(0, static_cast<short>(pattern));
    vr_recfl(0, pxy.data());
}

/* a frame of `thickness` lines: inside the box when positive, outside when negative */
void frame(const Box &box, int thickness, int color)
{
    const int lines = std::abs(thickness);
    for (int index = 0; index < lines; index++) {
        const int inset = thickness > 0 ? index : -index - 1;
        fill_box(Box{box.left + inset, box.top + inset, box.width - 2 * inset, 1}, pattern_solid, color);
        fill_box(Box{box.left + inset, box.top + box.height - 1 - inset, box.width - 2 * inset, 1}, pattern_solid, color);
        fill_box(Box{box.left + inset, box.top + inset, 1, box.height - 2 * inset}, pattern_solid, color);
        fill_box(Box{box.left + box.width - 1 - inset, box.top + inset, 1, box.height - 2 * inset}, pattern_solid, color);
    }
}

void text(int x_position, int y_position, const char *string, int font, int color, bool replace)
{
    vdi_set_font(font);
    vst_color(0, static_cast<short>(color));
    vswr_mode(0, replace ? mode_replace : mode_transparent);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the ST binding takes char *, it does not write
    char *shown = const_cast<char *>(string);
    v_gtext(0, static_cast<short>(x_position),
            static_cast<short>(y_position + (font == font_system ? system_baseline : small_baseline)), shown);
}

enum class TextLayout { label, button };

/* `string` cut to the box's width, placed by te_just (0 left, 1 right, 2 centre) and centred vertically */
void text_in(const Box &box, const char *string, int font, int just, int color, bool replace,
             TextLayout layout = TextLayout::label)
{
    /* TOS 1.04 rounds centred labels up. G_BUTTON captions round down on
       both axes, as seen on EXIT, OK and MULTI in the Transform dialog. */
    const int rounding = layout == TextLayout::button ? 0 : 1;
    const int char_width = font == font_system ? cell_width : small_width;
    const int char_height = font == font_system ? cell_height : small_height;
    const std::string shown(string, std::min(std::strlen(string), static_cast<std::size_t>(std::max(box.width, 0) / char_width)));
    const int width = static_cast<int>(shown.size()) * char_width;
    int x_position = box.left;
    if (just == justify_right) {
        x_position += box.width - width;
    } else if (just == justify_centre) {
        x_position += (box.width - width + rounding) / 2;
    }
    text(x_position, box.top + (box.height - char_height + rounding) / 2, shown.c_str(), font, color, replace);
}

/* ---- drawing one object ---- */

/* G_BOX, G_IBOX, G_BOXCHAR; returns the frame's thickness */
/* (ob_spec: character in bits 24-31, signed frame thickness in bits 16-23, colour word in bits 0-15) */
int draw_box(int type, const Box &box, std::uint32_t spec)
{
    const Colors colors = colors_of(spec & word_mask);
    const int thickness = static_cast<signed char>((spec >> word_shift) & byte_mask);
    if (type != g_ibox) {
        fill_box(box, colors.pattern, colors.fill);
    }
    frame(box, thickness, colors.border);
    const char letter = static_cast<char>(spec >> top_shift);
    if (type == g_boxchar && letter != 0) {
        const std::array<char, 2> string{letter, 0};
        text_in(box, string.data(), font_system, justify_centre, colors.text, colors.replace);
    }
    return thickness;
}

/* an FTEXT's text merged into its template at the '_' */
std::string merged_text(const char *text_pointer, const char *template_pointer)
{
    constexpr std::size_t longest = 127;
    std::string_view rest(text_pointer);
    std::string shown;
    for (const char character : std::string_view(template_pointer).substr(0, longest)) {
        if (character == '_' && !rest.empty()) {
            shown += rest.front();
            rest.remove_prefix(1);
        } else {
            shown += character;
        }
    }
    return shown;
}

/* G_TEXT, G_BOXTEXT, G_FTEXT, G_FBOXTEXT; returns the frame's thickness */
int draw_text(int type, const Box &box, std::uint32_t spec)
{
    const TEDINFO *ted = pointer_to<TEDINFO>(spec);
    const Colors colors = colors_of(static_cast<std::uint16_t>(ted->te_color));
    const char *plain = static_cast<const char *>(static_cast<void *>(ted->te_ptext));
    const bool formatted = type == g_ftext || type == g_fboxtext;
    const std::string merged = formatted ? merged_text(plain,
                                                       static_cast<const char *>(static_cast<void *>(ted->te_ptmplt))) : std::string();
    int thickness = 0;
    if (type == g_boxtext || type == g_fboxtext) {
        /* the AES takes only the low byte, as a signed number: 0x00FF is -1 (CREAT_02.RSC's About box) */
        thickness = static_cast<signed char>(static_cast<std::uint16_t>(ted->te_thickness) & byte_mask);
        fill_box(box, colors.pattern, colors.fill);
        frame(box, thickness, colors.border);
    } else if (colors.pattern != 0 || colors.replace) {
        fill_box(box, colors.pattern, colors.fill);
    }
    // Right-aligned labels end at the inside of a positive frame.
    // A negative thickness puts the border outside the text rectangle.
    Box label = box;
    if (ted->te_just == justify_right && thickness > 0) {
        label.width = std::max(0, box.width - thickness);
    }
    text_in(label, formatted ? merged.c_str() : plain, static_cast<short>(ted->te_font) == ted_small_font ? font_small : font_system,
            static_cast<short>(ted->te_just), colors.text, colors.replace);
    return thickness;
}

bool bit_set(const unsigned char *data, int byte, int bit)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): a bitmap of the resource file
    return ((static_cast<unsigned>(data[byte]) >> static_cast<unsigned>(bit)) & 1U) != 0;
}

void draw_image(const Box &box, std::uint32_t spec)   /* G_IMAGE: a BITBLK */
{
    constexpr std::size_t width_offset = 4;       /* bi_wb: width in bytes */
    constexpr std::size_t height_offset = 6;      /* bi_hl: height in lines */
    constexpr std::size_t color_offset = 12;      /* bi_color (bi_x, bi_y at 8 and 10 are not used) */
    auto *bitblk = pointer_to<unsigned char>(spec);
    const auto *data = pointer_to<const unsigned char>(long_at(bitblk, 0));
    const int width_bytes = word_at(bitblk, width_offset);
    const int height = word_at(bitblk, height_offset);
    const int color = word_at(bitblk, color_offset);
    for (int row = 0; row < height; row++) {
        for (int col = 0; col < width_bytes * bits_per_byte; col++) {
            if (bit_set(data, row * width_bytes + col / bits_per_byte, top_bit - col % bits_per_byte)) {
                fill_box(Box{box.left + col, box.top + row, 1, 1}, pattern_solid, color);
            }
        }
    }
}

/* G_ICON: an ICONBLK. The data is drawn in the icon's foreground colour and the rest of the mask in its background
   colour (ib_char's high byte); a selected icon swaps the two, as TOS 1.04 does. */
void draw_icon(const Box &box, std::uint32_t spec, bool is_selected)
{
    constexpr std::size_t data_offset = 4;        /* ib_pdata (ib_pmask at 0) */
    constexpr std::size_t text_offset = 8;        /* ib_ptext */
    constexpr std::size_t colours_offset = 12;    /* ib_char: foreground (bits 12-15), background (8-11), letter */
    constexpr unsigned foreground_shift = 12;
    constexpr unsigned background_shift = 8;
    constexpr unsigned colour_bits = 15;
    constexpr std::size_t icon_x = 18;
    constexpr std::size_t icon_y = 20;
    constexpr std::size_t icon_w = 22;
    constexpr std::size_t icon_h = 24;
    constexpr std::size_t text_x = 26;
    constexpr std::size_t text_y = 28;
    constexpr std::size_t text_w = 30;
    constexpr std::size_t text_h = 32;
    constexpr int word_bits = 16;
    auto *icon = pointer_to<unsigned char>(spec);
    const auto *mask = pointer_to<const unsigned char>(long_at(icon, 0));
    const auto *data = pointer_to<const unsigned char>(long_at(icon, data_offset));
    const int icon_left = word_at(icon, icon_x);
    const int icon_top = word_at(icon, icon_y);
    const int icon_width = word_at(icon, icon_w);
    const int icon_height = word_at(icon, icon_h);
    const auto colours = static_cast<unsigned>(word_at(icon, colours_offset));
    int foreground = static_cast<int>((colours >> foreground_shift) & colour_bits);
    int background = static_cast<int>((colours >> background_shift) & colour_bits);
    if (is_selected) {
        std::swap(foreground, background);
    }
    const int row_bytes = (icon_width + word_bits - 1) / word_bits * 2;
    for (int row = 0; row < icon_height; row++) {
        for (int column = 0; column < icon_width; column++) {
            const int byte = row * row_bytes + column / bits_per_byte;
            const int bit = top_bit - column % bits_per_byte;
            if (bit_set(mask, byte, bit)) {
                fill_box(Box{box.left + icon_left + column, box.top + icon_top + row, 1, 1}, pattern_solid,
                         bit_set(data, byte, bit) ? foreground : background);
            }
        }
    }
    text_in(Box{box.left + word_at(icon, text_x), box.top + word_at(icon, text_y), word_at(icon, text_w), word_at(icon, text_h)},
            pointer_to<const char>(long_at(icon, text_offset)), font_small, justify_centre, foreground, true);
}

/* the object's states drawn over it */
void draw_state(const Box &box, unsigned state, int thickness)
{
    constexpr int outline = 3;
    std::array<be<short>, 4> pxy = corners(box);
    if ((state & crossed) != 0) {
        vswr_mode(0, mode_xor);
        v_pline(0, 2, pxy.data());
        std::swap(pxy.at(0), pxy.at(2));
        v_pline(0, 2, pxy.data());
        pxy = corners(box);
    }
    if ((state & checked) != 0) {                 /* character 8 of the system font: the check mark */
        text(box.left + 2, box.top + (box.height - cell_height) / 2, "\x08", font_system, black, false);
    }
    if ((state & outlined) != 0) {
        fill_box(Box{box.left - outline, box.top - outline, box.width + 2 * outline, outline}, 0, white);
        fill_box(Box{box.left - outline, box.top + box.height, box.width + 2 * outline, outline}, 0, white);
        fill_box(Box{box.left - outline, box.top, outline, box.height}, 0, white);
        fill_box(Box{box.left + box.width, box.top, outline, box.height}, 0, white);
        frame(Box{box.left - outline, box.top - outline, box.width + 2 * outline, box.height + 2 * outline}, 1, black);
    }
    if ((state & shadowed) != 0) {
        // TOS starts each shadow one border width from the corner.
        // Its outer edge extends two widths beyond the object.
        const int inset = std::max(1, std::abs(thickness));
        const int depth = 2 * inset;
        fill_box(Box{box.left + inset, box.top + box.height, box.width + inset, depth}, pattern_solid, black);
        fill_box(Box{box.left + box.width, box.top + inset, depth, box.height + inset}, pattern_solid, black);
    }
    if ((state & disabled) != 0) {                /* grey: white dots over the object */
        vswr_mode(0, mode_transparent);
        vsf_color(0, white);
        vsf_interior(0, interior_pattern);
        vsf_style(0, pattern_grey);
        vr_recfl(0, pxy.data());
    }
    if ((state & selected) != 0) {
        vswr_mode(0, mode_xor);
        vsf_interior(0, interior_solid);
        vr_recfl(0, pxy.data());
    }
}

void draw_object(OBJECT *tree, int object, int x_position, int y_position)
{
    const OBJECT &object_index = node(tree, object);
    const int type = static_cast<int>(static_cast<unsigned>(object_index.ob_type) & byte_mask);
    const Box box{x_position, y_position, object_index.ob_width, object_index.ob_height};
    const unsigned flags = static_cast<std::uint16_t>(object_index.ob_flags);
    const std::uint32_t spec = address_of(object_index.ob_spec);
    int thickness = 0;
    switch (type) {
    case g_box:
    case g_ibox:
    case g_boxchar:
        thickness = draw_box(type, box, spec);
        break;
    case g_text:
    case g_boxtext:
    case g_ftext:
    case g_fboxtext:
        thickness = draw_text(type, box, spec);
        break;
    case g_button:                                /* frame outside: 1 line, +1 for EXIT, +1 for DEFAULT */
        thickness =1 + ((flags & exit_flag) != 0 ? 1 : 0) + ((flags & default_flag) != 0 ? 1 : 0);
        fill_box(box, 0, white);
        frame(box, -thickness, black);
        text_in(box, pointer_to<const char>(spec), font_system, justify_centre, black, false, TextLayout::button);
        break;
    case g_string:
    case g_title:
        /* a title is drawn on its own by menu_tnormal: it clears its box (GEM inverts it in place), else
           "Flags" stayed a black box after a choice from that menu that opened no dialog */
        if (type == g_title) {                    /* not its last line: that is the bar's line under the titles */
            fill_box(Box{box.left, box.top, box.width, box.height - 1}, 0, white);
        }
        text(x_position, y_position + (box.height - cell_height) / 2, pointer_to<const char>(spec), font_system, black, false);
        break;
    case g_image:
        draw_image(box, spec);
        break;
    case g_icon:
        draw_icon(box, spec, (static_cast<std::uint16_t>(object_index.ob_state) & selected) != 0);
        break;
    default:
        stub_once("objc_draw: G_USERDEF or unknown object type");
        break;
    }
    /* TOS 1.04 inverts a selected image like any other object, but not a selected icon: that swaps its colours
       instead (the About box: the EMAGIC icon and the Creator images, window check 2026-12-01) */
    unsigned state = static_cast<std::uint16_t>(object_index.ob_state);
    if (type == g_icon) {
        state &= ~selected;
    }
    if (type == g_title && (state & selected) != 0) {
        // TOS highlights only the interior. Inverting the last row
        // erases the menu underline, which a title redraw leaves alone.
        draw_state(box, state & ~selected, thickness);
        if (box.width > 2 && box.height > 2)
            draw_state(Box{box.left + 1, box.top + 1, box.width - 2, box.height - 2}, selected, 0);
        return;
    }
    draw_state(box, state, thickness);
}

bool hidden(const OBJECT &object) { return (static_cast<std::uint16_t>(object.ob_flags) & hide_tree) != 0; }

// NOLINTNEXTLINE(misc-no-recursion): an object tree is drawn depth first, as deep as `depth` allows
void draw_tree(OBJECT *tree, int object, int depth, int x_position, int y_position)
{
    if (hidden(node(tree, object))) {
        return;
    }
    draw_object(tree, object, x_position, y_position);
    if (depth <= 0) {
        return;
    }
    for (int child = node(tree, object).ob_head; child >= 0 && child != object; child = node(tree, child).ob_next) {
        draw_tree(tree, child, depth - 1, x_position + node(tree, child).ob_x, y_position + node(tree, child).ob_y);
    }
}

Box box_of(OBJECT *tree, int object,
           Point origin) { return Box{origin.x_position, origin.y_position, node(tree, object).ob_width,
        node(tree, object).ob_height}; }

}  // namespace

short objc_offset(OBJECT *tree, short object, be<short> *x_position, be<short> *y_position)
{
    const Point origin = absolute(tree, object);
    *x_position = static_cast<short>(origin.x_position);
    *y_position = static_cast<short>(origin.y_position);
    return 1;
}

short objc_draw(OBJECT *tree, short start, short depth, short xclip, short yclip, short wclip, short hclip)
{
    constexpr int never_traced = 1000000;
    constexpr int traced_most = 2000;
    static int traced = -1;                       /* CREATOR_VDI_TRACE also logs the trees drawn */
    if (traced < 0) {
        // NOLINTNEXTLINE(concurrency-mt-unsafe): the port never changes its environment
        traced = std::getenv("CREATOR_VDI_TRACE") != nullptr ? 0 : never_traced;
    }
    if (traced < traced_most) {
        traced++;
        const OBJECT &object_index = node(tree, start);
        log_note("objc_draw tree {} object {} depth {} at {},{} {}x{} clip {},{} {}x{}", static_cast<void *>(tree), start, depth,
                 static_cast<short>(object_index.ob_x), static_cast<short>(object_index.ob_y), static_cast<short>(object_index.ob_width),
                 static_cast<short>(object_index.ob_height), xclip, yclip, wclip, hclip);
    }
    vdi_push();
    std::array<be<short>, 4> clip = corners(Box{xclip, yclip, wclip, hclip});
    vs_clip(0, 1, clip.data());
    const Point origin = absolute(tree, start);
    draw_tree(tree, start, depth, origin.x_position, origin.y_position);
    vdi_pop();
    return 1;
}

short objc_find(OBJECT *tree, short start, short depth, short mouse_x, short mouse_y)
{
    constexpr unsigned call_microseconds = 3000;  /* st_timing.c: the AES trap and the rest of a pass */
    constexpr unsigned object_microseconds = 100;
    int found = -1;
    unsigned checked_objects = 0;
    Point origin = absolute(tree, start);
    int object = start;
    int levels = depth;
    for (bool deeper = true; deeper;) {
        deeper = false;
        const OBJECT &object_index = node(tree, object);
        checked_objects++;
        if (hidden(object_index) || !box_of(tree, object, origin).holds(mouse_x, mouse_y)) {
            break;
        }
        found = object;
        const bool look_inside = levels > 0 && object_index.ob_head >= 0;
        levels--;
        if (!look_inside) {
            break;
        }
        int best = -1;                            /* look among the children (the last one on top wins) */
        Point best_at;
        for (int child = object_index.ob_head; child >= 0 && child != object; child = node(tree, child).ob_next) {
            const Point child_at{origin.x_position + node(tree, child).ob_x, origin.y_position + node(tree, child).ob_y};
            checked_objects++;
            if (!hidden(node(tree, child)) && box_of(tree, child, child_at).holds(mouse_x, mouse_y)) {
                best = child;
                best_at = child_at;
            }
        }
        if (best >= 0) {
            object = best;
            origin = best_at;
            deeper = true;
        }
    }
    /* AES trap and the walk on the ST, plus the rest of a pass of the loops that call it once per pass
       (transport_click_loop (0x11CB74): step and redraw of a held value); estimates, see st_timing.c */
    st_time(call_microseconds + object_microseconds * checked_objects);
    return static_cast<short>(found);
}

/* ---- dialogs ---- */

short form_center(OBJECT *tree, be<short> *x_position, be<short> *y_position, be<short> *box_width, be<short> *box_height)
{
    constexpr int outline = 3;
    OBJECT &root = node(tree, 0);
    const int width = root.ob_width;
    const int height = root.ob_height;
    root.ob_x = static_cast<short>((screen_width - width) / 2);   /* TOS 1.04 does not align it to a byte (window check) */
    root.ob_y = static_cast<short>(menu_height + (screen_height - menu_height - height) / 2);
    const int margin = (static_cast<std::uint16_t>(root.ob_state) & (outlined | shadowed)) != 0 ? outline : 0;
    *x_position = static_cast<short>(root.ob_x - margin);
    *y_position = static_cast<short>(root.ob_y - margin);
    *box_width = static_cast<short>(width + 2 * margin);
    *box_height = static_cast<short>(height + 2 * margin);
    return 1;
}

/* FMD_FINISH: the desktop and window frames are redrawn in the box and the windows get a WM_REDRAW, as in TOS
   (aes_redraw_area, gem_windows.c); FMD_START reserves nothing (TOS keeps no copy of the screen either) */
short form_dial(short flag, short /*xlittle*/, short /*ylittle*/, short /*wlittle*/, short /*hlittle*/, short xbig,
                short ybig, short wbig, short hbig)
{
    constexpr short fmd_finish = 3;
    if (flag == fmd_finish) {
        aes_redraw_area(xbig, ybig, wbig, hbig);
    }
    return 1;
}

/* ---- menu bar ---- */

OBJECT *menu_current() { return objects().menu_tree; }   /* for the drop-down menus (gem_events.c) */

namespace {

/* menu items that only make sense on an Atari ST: desk accessories, formatting a floppy disk, Soft Link
   (C-Lab's program switcher) and the Unitor's SMPTE synchroniser. They stay in the menu, disabled. */
constexpr std::array<std::string_view, 5> st_only_items{
    "Desk Accessory", "Format Disk", "SOFT LINK", "Learn SMPTE", "SYNCHRONISATION"
};

/* writes `replacement` over the item text `text` after its leading spaces, padded with spaces to the old length */
void rename_item(char *text, std::string_view replacement)
{
    const std::span<char> characters(text, std::strlen(text));
    const auto first = std::ranges::find_if(characters, [](char character) { return character != ' '; });
    const std::span<char> rest(first, characters.end());
    const std::size_t copied = std::min(rest.size(), replacement.size());
    std::ranges::copy(replacement.substr(0, copied), rest.begin());
    std::ranges::fill(rest.subspan(copied), ' ');
}

}  // namespace

/* Adapts the menu to Windows: the ST-only items are disabled and "Desk Accessory 1" becomes "MIDI Ports...",
   and the second slot opens the offline HTML guide. */
void menu_adapt_for_windows(OBJECT *tree)
{
    constexpr int object_limit = 1000;
    for (int index = 0; index < object_limit; index++) {
        OBJECT &object = node(tree, index);
        if (gem::type_of(object) == gem::type_string) {
            char *text = static_cast<char *>(static_cast<void *>(object.ob_spec));
            if (gem::text_has(text, "Desk Accessory 1")) {
                rename_item(text, gem::midi_ports_item);
                gem::set_state(object, gem::state_disabled, false);
            } else if (gem::text_has(text, "Desk Accessory 2")) {
                rename_item(text, gem::tutorial_item);
                gem::set_state(object, gem::state_disabled, false);
            } else if (std::ranges::any_of(st_only_items, [text](std::string_view part) { return gem::text_has(text, part); })) {
                gem::set_state(object, gem::state_disabled, true);
            }
        }
        if (gem::has_flag(object, gem::flag_last)) {
            break;
        }
    }
}

short menu_bar(OBJECT *tree, short show)
{
    constexpr short bar_depth = 8;
    if (show == 0) {
        objects().menu_tree = nullptr;
        return 1;
    }
    objects().menu_tree = tree;
    menu_adapt_for_windows(tree);
    objc_draw(tree, 1, bar_depth, 0, 0, screen_width, menu_height);
    vdi_push();
    std::array<be<short>, 4> line = corners(Box{0, menu_height - 1, screen_width, 1});   /* the line under the bar */
    vsl_type(0, 1);
    v_pline(0, 2, line.data());
    vdi_pop();
    return 1;
}

short menu_tnormal(OBJECT *tree, short title, short normal)
{
    if (normal != 0) {
        script_menu_returned();
    }
    OBJECT &object_index = node(tree, title);
    const unsigned state = static_cast<std::uint16_t>(object_index.ob_state);
    object_index.ob_state = static_cast<short>(normal != 0 ? state & ~selected : state | selected);
    const Point origin = absolute(tree, title);
    objc_draw(tree, title, 0, static_cast<short>(origin.x_position), static_cast<short>(origin.y_position),
              object_index.ob_width, object_index.ob_height);
    return 1;
}

namespace {

/* Alert symbols are 32x32 monochrome rows. */
constexpr std::string_view alert_symbols[] = {
    // Note
    "..............####.............."
    ".............##..##............."
    "............##.##.##............"
    "...........##.####.##..........."
    "..........##.######.##.........."
    ".........##.########.##........."
    "........##.###....###.##........"
    ".......##.####....####.##......."
    "......##.#####....#####.##......"
    ".....##.######....######.##....."
    "....##.#######....#######.##...."
    "...##.########....########.##..."
    "..##.#########....#########.##.."
    ".##.##########....##########.##."
    "##.###########....###########.##"
    "#.############....############.#"
    "#.############....############.#"
    "##.###########....###########.##"
    ".##.##########....##########.##."
    "..##.#########....#########.##.."
    "...##.####################.##..."
    "....##.##################.##...."
    ".....##.######....######.##....."
    "......##.#####....#####.##......"
    ".......##.####....####.##......."
    "........##.###....###.##........"
    ".........##.########.##........."
    "..........##.######.##.........."
    "...........##.####.##..........."
    "............##.##.##............"
    ".............##..##............."
    "..............####..............",
    // Question
    "..############################.."
    "##............................##"
    "#..##########################..#"
    "#.############################.#"
    "##.##########.....###########.##"
    ".#.########.........#########.#."
    ".##.######...........#######.##."
    "..#.#####.....###.....######.#.."
    "..##.####....#####....#####.##.."
    "...#.####....#####....#####.#..."
    "...##.###########.....####.##..."
    "....#.##########.....#####.#...."
    "....##.########.....#####.##...."
    ".....#.#######.....######.#....."
    ".....##.######....######.##....."
    "......#.######....######.#......"
    "......##.#####....#####.##......"
    ".......#.#####....#####.#......."
    ".......##.############.##......."
    "........#.############.#........"
    "........##.###....###.##........"
    ".........#.###....###.#........."
    ".........##.##....##.##........."
    "..........#.########.#.........."
    "..........##.######.##.........."
    "...........#.######.#..........."
    "...........##.####.##..........."
    "............#.####.#............"
    "............##.##.##............"
    ".............#.##.#............."
    ".............##..##............."
    "..............####..............",
    // Stop
    ".........##############........."
    "........##............##........"
    ".......##.############.##......."
    "......##.##############.##......"
    ".....##.################.##....."
    "....##.##################.##...."
    "...##.####################.##..."
    "..##.######################.##.."
    ".##.########################.##."
    "##.##########################.##"
    "#.##...##......##....##.....##.#"
    "#.#.....#......#......#......#.#"
    "#.#..#..###..###..##..#..##..#.#"
    "#.#..######..###..##..#..##..#.#"
    "#.#...#####..###..##..#..##..#.#"
    "#.##...####..###..##..#......#.#"
    "#.###...###..###..##..#.....##.#"
    "#.####..###..###..##..#..#####.#"
    "#.#..#..###..###..##..#..#####.#"
    "#.#.....###..###......#..#####.#"
    "#.##...####..####....##..#####.#"
    "#.############################.#"
    "##.##########################.##"
    ".##.########################.##."
    "..##.######################.##.."
    "...##.####################.##..."
    "....##.##################.##...."
    ".....##.################.##....."
    "......##.##############.##......"
    ".......##.############.##......."
    "........##............##........"
    ".........##############.........",
};

void draw_alert_icon(const Box &box, int icon)
{
    namespace layout = alert_layout;
    const Box place{box.left + layout::margin_cells * cell_width, box.top + layout::icon_top, layout::icon_size, layout::icon_size};
    const auto symbol = alert_symbols[icon == 1 ? 0 : icon == 2 ? 1 : 2];
    for (int row = 0; row < layout::icon_size; row++) {
        for (int column = 0; column < layout::icon_size; column++) {
            if (symbol[row * layout::icon_size + column] == '#') {
                fill_box(Box{place.left + column, place.top + row, 1, 1}, pattern_solid, black);
            }
        }
    }
}

void draw_alert(const Alert &alert, int default_button)
{
    namespace layout = alert_layout;
    const Box &box = alert.box;
    const Box outer{box.left - layout::outline, box.top - layout::outline, box.width + 2 * layout::outline,
                    box.height + 2 * layout::outline};
    fill_box(outer, 0, white);
    frame(outer, 1, black);
    frame(box, 1, black);
    if (alert.icon != 0) {
        draw_alert_icon(box, alert.icon);
    }
    const int text_x = box.left + (layout::margin_cells + (alert.icon != 0 ? layout::icon_cells + 1 : 0)) * cell_width;
    int line_y = box.top + layout::first_line_top;
    for (const std::string &line : alert.lines) {
        text(text_x, line_y, line.c_str(), font_system, black, false);
        line_y += cell_height;
    }
    for (std::size_t index = 0; index < alert.buttons.size(); index++) {
        const Box &button = alert.button_boxes.at(index);
        const bool is_default = static_cast<int>(index) + 1 == default_button;
        fill_box(button, 0, white);
        frame(button, -(is_default ? layout::default_button_border : layout::normal_button_border), black);
        text_in(button, alert.buttons.at(index).c_str(), font_system, justify_centre, black, false);
    }
}

/* the button chosen: a click on one, or Return for the default button */
int alert_answer(const Alert &alert, int default_button)
{
    constexpr int key_return = 13;
    const int count = static_cast<int>(alert.buttons.size());
    int answer = default_button > 0 && default_button <= count ? default_button : 1;
    int mouse_x = 0;
    int mouse_y = 0;
    int key = 0;
    while (screen_wait_input(&mouse_x, &mouse_y, &key)) {
        if (key == key_return) {
            break;
        }
        for (int number = 1; number <= count; number++) {
            if (key == 0 && alert.button_boxes.at(static_cast<std::size_t>(number - 1)).holds(mouse_x, mouse_y)) {
                return number;
            }
        }
    }
    return answer;
}

}  // namespace

/* "[icon][line|line][button|button]": the alert box as TOS 1.04 draws it; waits for a click on a button or
   Return (the default button), then puts back what was under it. Without a window (test runs) the default
   button is answered at once. */
short form_alert(short defbutton, const char *string)
{
    log_note("form_alert {}", string != nullptr ? string : "(null)");
    const Alert alert = alert_of(string);
    const std::vector<unsigned char> behind(logical_screen().begin(), logical_screen().end());
    vdi_push();
    draw_alert(alert, defbutton);
    vdi_pop();
    script_alert(string, defbutton);
    const int answer = alert_answer(alert, defbutton);
    std::ranges::copy(behind, logical_screen().begin());
    return static_cast<short>(answer);
}
