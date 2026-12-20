/* Decode an AES alert string and calculate its layout in character cells. */
#include <algorithm>
#include <array>
#include <charconv>
#include <string_view>

#include "gem_alert.hpp"
#include "gem_tree.hpp"

namespace gem {
namespace {

/* ---- alerts ---- */

/* the first `most` parts of `text` between `separator`s, without empty ones, each at most `longest` characters */
std::vector<std::string> split(std::string_view text, char separator, std::size_t most, std::size_t longest)
{
    std::vector<std::string> parts;
    while (!text.empty() && parts.size() < most) {
        const std::size_t end = text.find(separator);
        const std::string_view part = text.substr(0, end);
        if (!part.empty()) {
            parts.emplace_back(part.substr(0, longest));
        }
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    return parts;
}

/* "[icon][line|line][button|button]": the texts between the brackets */
std::array<std::string, 3> alert_parts(const char *string)
{
    constexpr std::size_t longest = 255;
    std::array<std::string, 3> parts;
    std::string_view rest(string != nullptr ? string : "");
    for (std::string &part : parts) {
        const std::size_t open = rest.find('[');
        const std::size_t close = open == std::string_view::npos ? open : rest.find(']', open);
        if (close == std::string_view::npos) {
            break;
        }
        part = rest.substr(open + 1, std::min(close - open - 1, longest));
        rest.remove_prefix(close + 1);
    }
    return parts;
}

int longest_of(const std::vector<std::string> &texts)
{
    std::size_t longest = 0;
    for (const std::string &text_part : texts) {
        longest = std::max(longest, text_part.size());
    }
    return static_cast<int>(longest);
}

}  // namespace


/* The alert's icon, texts and buttons, with the box centred below the menu bar and the buttons centred in a row
   (sizes from alert_layout in gem_alert.hpp). */
Alert alert_of(const char *string)
{
    namespace layout = alert_layout;
    Alert alert;
    const std::array<std::string, 3> parts = alert_parts(string);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars takes a pointer range
    std::from_chars(parts.front().data(), parts.front().data() + parts.front().size(), alert.icon);
    alert.lines = split(parts.at(1), '|', layout::most_lines, layout::longest_line);
    alert.buttons = split(parts.at(2), '|', layout::most_buttons, layout::longest_button);
    const int button_cells = longest_of(alert.buttons) + 1;
    const int count = static_cast<int>(alert.buttons.size());
    const int all_buttons = count * button_cells + (count - 1) * layout::button_gap_cells;
    const int text_start = layout::margin_cells + (alert.icon != 0 ? layout::icon_cells + 1 : 0);
    const int width_cells = text_start + std::max(longest_of(alert.lines), all_buttons) + layout::margin_cells;
    const int extra_lines = std::max(0, static_cast<int>(alert.lines.size()) - layout::lines_before_growing);
    const int button_top = layout::button_top + extra_lines * cell_height;
    const int width = width_cells * cell_width;
    const int height = button_top + layout::space_below_buttons;
    alert.box = Box{(screen_width - width) / 2, menu_height + (screen_height - menu_height - height) / 2, width, height};
    int button_x = alert.box.left + (width_cells - all_buttons) / 2 * cell_width;
    for (int index = 0; index < count; index++) {
        alert.button_boxes.push_back(Box{button_x, alert.box.top + button_top, button_cells * cell_width, cell_height});
        button_x += (button_cells + layout::button_gap_cells) * cell_width;
    }
    return alert;
}

}  // namespace gem
