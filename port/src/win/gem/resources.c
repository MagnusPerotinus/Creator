/* Native GEM resource definitions. The editor retains addresses into
   previous libraries when switching from the desktop to the panels. */
#include "resources.hpp"
#include "../host/port_texts.hpp"
#include "stubs.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace {
/* AES object types: G_BOX 20, G_TEXT, G_BOXTEXT, G_IMAGE, (G_USERDEF 24 unused), G_IBOX 25, G_BUTTON,
   G_BOXCHAR, G_STRING, G_FTEXT, G_FBOXTEXT, G_ICON, G_TITLE 32. */
enum Kind : unsigned short {
    wBox = 20, wText, wBoxText, wImage, wInvisible = 25, wButton, wBoxChar,
    wLabel, wEdit, wEditBox, wIcon, wTitle
};

/* Source form of ob_spec. value is the packed box word (G_BOX, G_IBOX, G_BOXCHAR) or an index into
   images/icons. The other fields become a TEDINFO: font = te_font (3 system, 5 small), id = te_fontid,
   justification = te_just (0 left, 1 right, 2 centre), length = te_txtlen, mask_length = te_tmplen. */
struct Contents {
    uint32_t value{};
    const char *text{}, *mask{}, *validation{};
    short font{}, id{}, justification{}, colour{}, thickness{}, length{}, mask_length{};
};

/* One OBJECT as written in the .inc tables; next/head/tail are object indices (-1 = none). flags and state are
   ob_flags and ob_state (bits in gem_tree.hpp); a box word packs character, frame thickness and colours
   (see draw_box in gem_objects.c). */
struct Widget {
    short next, head, tail;
    Kind kind;
    unsigned short flags, state;
    short left, top, width, height;
    Contents contents;
};

constexpr Contents box(uint32_t style) { return {style}; }
constexpr Contents picture(unsigned index) { return {index}; }
constexpr Contents label(const char *text) { return {0, text}; }
constexpr Contents field(const char *text, short font, short alignment, short colour, short thickness,
                         short capacity, const char *mask = "", const char *validation = "",
                         short mask_length = 1, short font_id = 6)
{
    return {0, text, mask, validation, font, font_id, alignment, colour, thickness, capacity, mask_length};
}

#include "desktop.inc"
#include "panels.inc"
#include "about.inc"
#include "selector.inc"

/* Big-endian BITBLK and ICONBLK, laid out byte for byte as on the ST (ob_spec points at them). */
struct ImageBlock {
    be<const unsigned char *> pixels;
    be<short> stride, height, x, y, colour;
};
struct IconBlock {
    be<const unsigned char *> mask, pixels;
    be<const char *> text;
    be<short> colour, char_x, char_y, left, top, width, height, text_x, text_y, text_w, text_h;
};
static_assert(sizeof(ImageBlock) == 14 && sizeof(IconBlock) == 34);

/* Turns an ASCII picture ('#' = set pixel, row after row) into a 1-plane bitmap, MSB first. */
template<size_t Width, size_t Height, size_t Length>
consteval auto pixels(const char (&rows)[Length])
{
    static_assert(Width % 16 == 0 && Length == Width * Height + 1);
    std::array<unsigned char, Width * Height / 8> bytes{};
    for (size_t i = 0; i < Length - 1; ++i)
        if (rows[i] == '#')
            bytes[i / 8] |= 0x80 >> (i % 8);
    return bytes;
}
#include "about_art.inc"

std::span<const Widget> definitions(gem::Library library)
{
    switch (library) {
    case gem::Library::desktop: return desktop;
    case gem::Library::panels: return panels;
    case gem::Library::about: return about;
    case gem::Library::selector: return selector;
    }
    throw std::logic_error("Unknown GEM library");
}
} // namespace

/* Copies text into a fixed 128-byte buffer that never moves, so the program can edit it in place. */
char *gem::Resources::editable(std::string_view text)
{
    auto &buffer = labels.emplace_back();
    if (text.size() >= buffer.size())
        throw std::length_error("GEM label exceeds storage");
    std::ranges::copy(text, buffer.begin());
    return buffer.data();
}

/* Builds the OBJECT array of a library. A new tree starts at index 0 and after each LASTOB object. */
gem::Resources::Resources(Library library)
{
    const auto widgets = definitions(library);
    nodes.resize(widgets.size());
    bool first = true;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto &w = widgets[i];
        const auto &c = w.contents;
        auto &node = nodes[i];
        if (first)
            roots.push_back(&node);
        first = (w.flags & 0x20) != 0; // LASTOB
        node.ob_next = w.next;
        node.ob_head = w.head;
        node.ob_tail = w.tail;
        node.ob_type = w.kind;
        node.ob_flags = w.flags;
        node.ob_state = w.state;
        node.ob_x = w.left;
        node.ob_y = w.top;
        node.ob_width = w.width;
        node.ob_height = w.height;
        switch (w.kind) {
        case wBox: case wInvisible: case wBoxChar:
            be_write32(node.ob_spec.bytes, c.value);
            break;
        case wTitle: case wLabel: case wButton:
            node.ob_spec = editable(c.text);
            break;
        case wImage:
            node.ob_spec = &images[c.value];
            break;
        case wIcon:
            node.ob_spec = &icons[c.value];
            break;
        default: // G_TEXT, G_BOXTEXT, G_FTEXT, G_FBOXTEXT: TEDINFO, te_fontsize 0
            node.ob_spec = &fields.emplace_back(TEDINFO{
                editable(c.text), editable(c.mask), editable(c.validation),
                c.font, c.id, c.justification, c.colour, 0, c.thickness, c.length, c.mask_length});
            break;
        }
    }
    // The about box carries texts that port_texts may replace (see port_texts.hpp).
    if (library == Library::about)
        for (auto &label : labels)
            port_texts_apply({reinterpret_cast<unsigned char *>(label.data()), label.size()});
}

OBJECT *gem::Resources::tree(int index) const
{
    return index >= 0 && static_cast<size_t>(index) < roots.size() ? roots[index] : nullptr;
}

namespace {
// The loader and file selector never change the active application library.
std::deque<gem::Resources> libraries;
gem::Resources *active{};
}

/* AES rsrc_load: maps the three resource files Creator loads to the built-in libraries. Each call makes a
   new copy, and older copies stay alive because the program keeps pointers into them. */
short rsrc_load(char *name)
{
    if (!name)
        return 0;
    if (_stricmp(name, "CR3.RSC") == 0)
        active = &libraries.emplace_back(gem::Library::desktop);
    else if (_stricmp(name, "SUP16.RSC") == 0)
        active = &libraries.emplace_back(gem::Library::panels);
    else if (_stricmp(name, "CREAT_02.RSC") == 0)
        active = &libraries.emplace_back(gem::Library::about);
    else
        return 0;
    log_note("rsrc_load {}: {} trees, {} objects", name, active->tree_count(), active->object_count());
    return 1;
}

/* AES rsrc_gaddr: only type 0 (R_TREE) is supported; stores the ST address of the tree, or 0. */
short rsrc_gaddr(short type, short index, void *address)
{
    auto *tree = type == 0 && active ? active->tree(index) : nullptr;
    be_write32(address, st_address(tree));
    return tree != nullptr;
}

short rsrc_free() { return 1; }
