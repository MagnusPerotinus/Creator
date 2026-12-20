/* Shared AES dimensions and the layout passed from the parser to the VDI drawing code. */
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace gem {
inline constexpr int cell_width = 8;
inline constexpr int cell_height = 16;
inline constexpr int screen_width = 640;
inline constexpr int screen_height = 400;

struct Box {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    [[nodiscard]] bool holds(int point_x, int point_y) const { return point_x >= left && point_y >= top
                                                              && point_x < left + width && point_y < top + height; }
};

/* TOS 1.04's form_alert as measured on the original in Hatari (window check, 2026-12-01). The AES builds the box
   in character cells (fm_build): a cell of margin, the icon (4 cells) and a cell after it, the longest line or
   all buttons side by side, a cell of margin; each button is one cell wider than the longest button text, with
   2 cells between buttons. The box is centred on the desk; up to 4 lines it is 120 pixels high. */
namespace alert_layout {
inline constexpr int margin_cells = 1;
inline constexpr int icon_cells = 4;
inline constexpr int button_gap_cells = 2;
inline constexpr int icon_top = 16;                      /* pixels below the box's top line */
inline constexpr int icon_size = 32;
inline constexpr int first_line_top = 3;
inline constexpr int button_top = 96;                    /* with up to 4 lines */
inline constexpr int lines_before_growing = 4;
inline constexpr int space_below_buttons = 24;
inline constexpr int outline = 3;                        /* OUTLINED: a black line 3 pixels out, white inside it */
inline constexpr int normal_button_border = 2;           /* EXIT: outside the button */
inline constexpr int default_button_border = 3;          /* EXIT and DEFAULT */
inline constexpr std::size_t most_lines = 5;
inline constexpr std::size_t longest_line = 40;
inline constexpr std::size_t most_buttons = 3;
inline constexpr std::size_t longest_button = 20;
}  // namespace alert_layout

struct Alert {
    int icon = 0;                                 /* 1 note (!), 2 question (?), 3 stop */
    std::vector<std::string> lines;
    std::vector<std::string> buttons;
    Box box;
    std::vector<Box> button_boxes;
};

Alert alert_of(const char *string);
}  // namespace gem
