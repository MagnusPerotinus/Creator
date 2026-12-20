/* AES object trees as the port's GEM layer reads them: the trees are arrays of OBJECT in the program's memory
   and arrive as plain pointers (the ST library's signatures), so these helpers are the one place that indexes
   them and reads their flag words. */
#ifndef GEM_TREE_HPP
#define GEM_TREE_HPP

#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "creator.h"

namespace gem {

/* ob_state bits */
inline constexpr unsigned state_selected = 0x01;
inline constexpr unsigned state_disabled = 0x08;
/* ob_flags bits */
inline constexpr unsigned flag_selectable = 0x01;
inline constexpr unsigned flag_default = 0x02;
inline constexpr unsigned flag_exit = 0x04;
inline constexpr unsigned flag_editable = 0x08;
inline constexpr unsigned flag_radio = 0x10;
inline constexpr unsigned flag_last = 0x20;       /* LASTOB: the tree's last object */
inline constexpr unsigned flag_touch_exit = 0x40;
inline constexpr unsigned flag_hidden = 0x80;     /* HIDETREE */
/* ob_type (low byte) */
inline constexpr unsigned type_mask = 0xFF;
inline constexpr unsigned type_string = 28;     /* G_STRING */

inline constexpr int menu_height = 19;            /* the menu bar */
inline constexpr short draw_depth = 8;            /* objc_draw / objc_find: deep enough for every tree */

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): object trees are arrays in the program's memory
inline OBJECT &node(OBJECT *tree, int index) { return tree[index]; }

inline unsigned flags_of(const OBJECT &object) { return static_cast<std::uint16_t>(object.ob_flags); }
inline unsigned state_of(const OBJECT &object) { return static_cast<std::uint16_t>(object.ob_state); }
inline unsigned type_of(const OBJECT &object) { return static_cast<std::uint16_t>(object.ob_type) & type_mask; }
inline bool has_flag(const OBJECT &object, unsigned flag) { return (flags_of(object) & flag) != 0; }
inline bool has_state(const OBJECT &object, unsigned state) { return (state_of(object) & state) != 0; }

inline void set_state_word(OBJECT &object, unsigned state)
{
    object.ob_state = static_cast<decltype(object.ob_state.get())>(state);
}
inline void set_state(OBJECT &object, unsigned bit, bool enabled)
{
    set_state_word(object, enabled ? state_of(object) | bit : state_of(object) & ~bit);
}
inline void set_flag(OBJECT &object, unsigned bit, bool enabled)
{
    object.ob_flags = static_cast<decltype(object.ob_flags.get())>(enabled ? flags_of(object) | bit : flags_of(object) & ~bit);
}

/* the object's text, for the types whose ob_spec is a string (G_STRING, G_BUTTON, G_TITLE) */
inline const char *string_of(const OBJECT &object) { return static_cast<const char *>(static_cast<void *>(object.ob_spec)); }

/* the Desk menu item that opens the port's MIDI port dialog (it replaces "Desk Accessory 1") */
inline constexpr std::string_view midi_ports_item = "MIDI Ports...";
inline constexpr std::string_view tutorial_item = "Tutorial...";

/* true when `text` holds the letters and digits of `part` in that order, case and spaces ignored
   (menu texts space some words out: "Save  S O N G") */
inline bool text_has(const char *text, std::string_view part)
{
    const auto letters = [](std::string_view from) {
        std::string_view::size_type length = 0;
        constexpr std::size_t longest = 128;     /* (menu texts are shorter) */
        std::array<char, longest> kept{};
        for (const char character : from) {
            const auto code = static_cast<unsigned char>(character);
            if (std::isalnum(code) != 0 && length < kept.size()) {
                kept.at(length++) = static_cast<char>(std::tolower(code));
            }
        }
        return std::string(kept.data(), length);
    };
    const std::string wanted = letters(part);
    return text != nullptr && !wanted.empty() && letters(std::string_view(text, std::strlen(text))).find(wanted) != std::string::npos;
}

/* the object `object` hangs under, -1 for the root */
inline int parent_of(OBJECT *tree, int object)
{
    constexpr int guard_limit = 1000;
    for (int guard = 0; object > 0 && guard < guard_limit; guard++) {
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

}  // namespace gem

#endif
