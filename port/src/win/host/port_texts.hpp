/* Texts the port shows differently from the original (step 74, 2026-12-02: the copyright year 1992 shown as
   2026, at the user's wish). Each change keeps the length, so nothing in the program's memory or in a resource
   file moves. */
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace port_texts {

struct Replacement {
    std::string_view original;
    std::string_view shown;
};

/* CREATOR_MAIN's window info line "C R E A T O R   3.16   (c) 1992 Lengeling" and CREAT_02.RSC's About box
   ("(c) 1986-1992 Lengeling", in two trees). The Unitor line "(c) 1989-1992 Schupp/..." stays as it is. */
inline constexpr std::array<Replacement, 2> replacements{{
    {"(c) 1992 Lengeling", "(c) 2026 Lengeling"},
    {"(c) 1986-1992 Lengeling", "(c) 1986-2026 Lengeling"},
}};

/* where CREATOR_MAIN keeps the info line (its DATA segment): 0x134F55 is the year */
inline constexpr std::uint32_t info_line_area = 0x134F00;
inline constexpr std::uint32_t info_line_area_bytes = 0x100;

}  // namespace port_texts

/* port_texts.c: changes every text of port_texts::replacements found in `bytes` */
void port_texts_apply(std::span<unsigned char> bytes);
/* port_texts.c: the same in the program's info line area (called once at start-up) */
void port_texts_apply_to_program();
