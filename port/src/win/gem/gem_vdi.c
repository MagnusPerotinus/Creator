/* VDI on Windows: one workstation on an ST high-resolution screen (640x400, 1 plane), drawing into
   ST-format screen memory - the logical screen set by XBIOS Setscreen (screen_logical). Covers what the
   program calls: polylines with line styles, filled rectangles and circles with fill styles, clipping,
   raster copies (vro_cpyfm) and the attribute calls. Text (v_gtext) and the mouse cursor: see below.
   Pixel rule of all drawing: a pattern bit 1 is drawn in the colour, 0 is "background", and the writing
   mode decides: 1 replace (background = colour 0), 2 transparent (background left), 3 XOR (bit 1 inverts),
   4 reverse transparent (only background bits drawn). Colour 0 = white (bit 0), 1 = black (bit 1). */
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "creator.h"
#include "input.h"
#include "stubs.h"
#include "tos_patterns.hpp"

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the ST's logical screen (bios_xbios.c)
extern unsigned char *screen_logical;              /* bios_xbios.c */

namespace {

constexpr int screen_width = 640;
constexpr int screen_height = 400;
constexpr int line_bytes = 80;                    /* 640 pixels, 1 bit each */
constexpr int screen_bytes = line_bytes * screen_height;
constexpr int pattern_bits = 16;                  /* fill and line patterns are 16-pixel words */
constexpr unsigned short solid = 0xFFFF;
constexpr unsigned char leftmost_pixel = 0x80;

constexpr std::size_t dest_y = 5;                 /* vro_cpyfm: the destination's y in the point array */
constexpr std::size_t traced_characters = 40;     /* of a text in the trace */

/* an element of a VDI array (bounds-checked) */
template <typename Values>
auto &item(Values values, std::size_t index)
{
    if (index >= values.size()) {
        throw std::out_of_range("VDI array index");
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): checked above
    return values[index];
}

// NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): VDI values, passed to and from the program as shorts
enum WriteMode : short { mode_replace = 1, mode_transparent = 2, mode_xor = 3, mode_reverse_transparent = 4 };
// NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): VDI values, passed to and from the program as shorts
enum Interior : short { interior_hollow = 0, interior_solid = 1, interior_dither = 2, interior_hatch = 3 };
constexpr short user_line_type = 7;               /* vsl_type 7: the pattern set by vsl_udsty */

struct Attributes {
    short write_mode = mode_replace;
    short fill_color = 1;
    short fill_interior = interior_hollow;
    short fill_style = 1;
    short line_type = 1;
    short line_color = 1;
    unsigned short line_user = solid;
    short text_color = 1;
    bool clipping = false;
    std::array<short, 4> clip = { 0, 0, screen_width - 1, screen_height - 1 };
    int text_font = 2;                             /* 0 = 6x6, 1 = 8x8, 2 = 8x16 */
};

struct VdiState {
    Attributes current;
    Attributes saved;                              /* vdi_push / vdi_pop (the AES draws with the same VDI) */
    int cursor_hidden = 0;
    int trace_left = -1;                           /* CREATOR_VDI_TRACE: drawing calls still to log */
};

VdiState &vdi()
{
    static VdiState state;
    return state;
}

Attributes &attributes() { return vdi().current; }

/* Fill patterns: the TOS 1.04 VDI's own tables (tos_patterns.hpp). */
constexpr std::size_t narrow_hatch_styles = tos_patterns::narrow_hatch.size();
/* Line styles 1-6 (solid, long dash, dot, dash-dot, dash, dash-dot-dot); 7 = user (vsl_udsty). */
constexpr std::array<unsigned short, 6> line_styles = { 0xFFFF, 0xFFF0, 0xC0C0, 0xFF18, 0xFF00, 0xF191 };

/* the logical screen (32000 bytes of ST screen memory) */
std::span<unsigned char> logical_screen() { return { screen_logical, static_cast<std::size_t>(screen_bytes) }; }

/* CREATOR_VDI_TRACE=n: log the first n drawing calls with the attributes in force. */
bool trace_call()
{
    int &left = vdi().trace_left;
    if (left < 0) {
        left = 0;
        if (const char *text = std::getenv("CREATOR_VDI_TRACE"); text != nullptr) {    // NOLINT(concurrency-mt-unsafe): read at start-up
            const std::string_view value(text);
            // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): end of the text
            std::from_chars(value.data(), value.data() + value.size(), left);
        }
    }
    return left > 0 && left-- > 0;
}

template <typename... Arguments>
void trace(std::format_string<Arguments...> format, Arguments &&...arguments)
{
    if (trace_call()) {
        log_note(format, std::forward<Arguments>(arguments)...);
    }
}

/* a style table entry for a style number (1-based; out of range: the first) */
template <typename Table>
const auto &style_entry(const Table &table, short style)
{
    return table.at(style >= 1 && static_cast<std::size_t>(style) <= table.size() ? static_cast<std::size_t>(style) - 1 : 0);
}

/* the 16-pixel fill pattern word of screen line y for the current interior and style */
unsigned short fill_pattern(int y_position)
{
    const Attributes &current_attributes = attributes();
    const auto line = static_cast<std::size_t>(y_position);
    const short style = current_attributes.fill_style;
    switch (current_attributes.fill_interior) {
    case interior_hollow: return 0x0000;
    case interior_dither: return style_entry(tos_patterns::dither, style).at(line % tos_patterns::dither_lines);
    case interior_hatch:
        if (style > static_cast<short>(narrow_hatch_styles)) {
            return style_entry(tos_patterns::wide_hatch,
                               static_cast<short>(style - narrow_hatch_styles)).at(line % tos_patterns::wide_hatch_lines);
        }
        return style_entry(tos_patterns::narrow_hatch, style).at(line % tos_patterns::narrow_hatch_lines);
    default: return solid;                          /* solid; user patterns not used by the program */
    }
}

/* on the screen and, when clipping is on, inside the clip rectangle (corners included) */
bool inside(int x_position, int y_position)
{
    if (x_position < 0 || y_position < 0 || x_position >= screen_width || y_position >= screen_height) {
        return false;
    }
    const Attributes &current_attributes = attributes();
    return !current_attributes.clipping
    || (x_position >= current_attributes.clip.at(0) && y_position >= current_attributes.clip.at(1)
            && x_position <= current_attributes.clip.at(2) && y_position <= current_attributes.clip.at(3));
}

/* Monochrome: the TOS VDI sets every colour index past the last one (1) to 1, so all but 0 are black
   (window check 2026-12-01: the program's buttons use colours 2 and 3). */
bool is_ink(short color) { return color != 0; }

/* One pixel with pattern bit `bit` in colour `color`, by the writing mode. */
void plot(int x_position, int y_position, bool bit, short color)
{
    if (!inside(x_position, y_position)) {
        return;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): inside the clipped area
    unsigned char &byte = logical_screen()[static_cast<std::size_t>(y_position * line_bytes + (x_position >> 3))];
    const auto mask = static_cast<unsigned char>(leftmost_pixel >> (x_position & 7));
    bool black = false;
    switch (attributes().write_mode) {
    case mode_transparent:
        if (!bit) {
            return;
        }
        black = is_ink(color);
        break;
    case mode_xor:
        if (bit) {
            byte ^= mask;
        }
        return;
    case mode_reverse_transparent:
        if (bit) {
            return;
        }
        black = is_ink(color);
        break;
    default:
        black = bit && is_ink(color);
        break;
    }
    if (black) {
        byte |= mask;
    } else {
        byte &= static_cast<unsigned char>(~mask);
    }
}

/* bit `position` of a 16-pixel pattern, the leftmost pixel in the top bit; the pattern repeats every 16 */
bool pattern_bit(unsigned short pattern, int position)
{
    return ((pattern >> (pattern_bits - 1 - (position & (pattern_bits - 1)))) & 1) != 0;
}

void fill_span(int start_x, int end_x, int y_position)
{
    const unsigned short pattern = fill_pattern(y_position);
    for (int x_position = start_x; x_position <= end_x; x_position++) {
        plot(x_position, y_position, pattern_bit(pattern, x_position), attributes().fill_color);
    }
}

/* a line in a 16-bit style; `step` carries the style position on to the next line of a polyline */
void line(int start_x, int start_y, int end_x, int end_y, unsigned short style, int &step, bool include_end = true)
{
    const int delta_x = std::abs(end_x - start_x);
    const int delta_y = std::abs(end_y - start_y);
    const int step_x = start_x < end_x ? 1 : -1;
    const int step_y = start_y < end_y ? 1 : -1;
    int error = delta_x - delta_y;
    for (;;) {
        if (!include_end && start_x == end_x && start_y == end_y) {
            break;
        }
        plot(start_x, start_y, pattern_bit(style, step), attributes().line_color);
        step++;
        if (start_x == end_x && start_y == end_y) {
            break;
        }
        const int twice = 2 * error;
        if (twice > -delta_y) {
            error -= delta_y;
            start_x += step_x;
        }
        if (twice < delta_x) {
            error += delta_x;
            start_y += step_y;
        }
    }
}

/* the program's coordinate array (pairs of be<short>) */
std::span<be<short>> points(be<short> *pxy, std::size_t count) { return { pxy, count }; }

}  // namespace

void vdi_trace_start(int calls) { vdi().trace_left = calls; }   /* script command "trace n" (screen_window.c) */

/* ---- workstation ---- */

/* Opens the virtual workstation: fills work_out like the ST's high resolution (only the entries below are set). */
void v_opnvwk([[maybe_unused]] be<short> *work_in, be<short> *handle, be<short> *work_out)
{
    constexpr std::size_t work_out_size = 57;
    constexpr short pixel_micrometres = 372;          /* 0.372 mm per pixel, square */
    constexpr short colours = 2;
    constexpr std::size_t colours_index = 13;         /* work_out[13]: colours at once */
    constexpr std::size_t colours_available_index = 39;   /* work_out[39]: colours in the palette */
    stub_once("v_opnvwk");
    const std::span<be<short>> out(work_out, work_out_size);
    std::fill(out.begin(), out.end(), be<short>(0));
    item(out, 0) = screen_width - 1;
    item(out, 1) = screen_height - 1;
    item(out, 3) = pixel_micrometres;                   /* pixel width */
    item(out, 4) = pixel_micrometres;                   /* pixel height */
    item(out, colours_index) = colours;                            /* colours */
    item(out, colours_available_index) = colours;                            /* colours available */
    *handle = 2;
}

void v_clsvwk([[maybe_unused]] short handle) { }

/* ---- output ---- */

void v_pline([[maybe_unused]] short handle, short count, be<short> *pxy)
{
    const Attributes &current_attributes = attributes();
    const unsigned short style = current_attributes.line_type == user_line_type ? current_attributes.line_user : style_entry(line_styles,
            current_attributes.line_type);
    const auto point_list = points(pxy, static_cast<std::size_t>(std::max<short>(count, 1)) * 2);
    trace("v_pline {} points from {},{} to {},{} mode {} type {} clip {}", count, short{item(point_list, 0)}, short{item(point_list, 1)},
          short{item(point_list, point_list.size() - 2)}, short{item(point_list, point_list.size() - 1)},
          current_attributes.write_mode, current_attributes.line_type, current_attributes.clipping);
    int step = 0;
    for (std::size_t index = 0; index + 1 < static_cast<std::size_t>(count); index++) {
        // In XOR mode the next segment draws the shared corner. The last
        // endpoint still toggles the first pixel again on a closed path.
        const bool include_end = current_attributes.write_mode != mode_xor || index + 2 == point_list.size() / 2;
        line(item(point_list, 2 * index), item(point_list, 2 * index + 1), item(point_list, 2 * index + 2),
             item(point_list, 2 * index + 3), style, step, include_end);
    }
    if (count == 1) {                             /* a single point */
        line(item(point_list, 0), item(point_list, 1), item(point_list, 0), item(point_list, 1), style, step);
    }
}

void vr_recfl([[maybe_unused]] short handle, be<short> *pxy)   /* filled rectangle, no border */
{
    const auto point_list = points(pxy, 4);
    int start_x = item(point_list, 0);
    int start_y = item(point_list, 1);
    int end_x = item(point_list, 2);
    int end_y = item(point_list, 3);
    const Attributes &current_attributes = attributes();
    trace("vr_recfl {},{}-{},{} mode {} colour {} interior {} style {} clip {}", start_x, start_y, end_x, end_y,
          current_attributes.write_mode,
          current_attributes.fill_color, current_attributes.fill_interior, current_attributes.fill_style, current_attributes.clipping);
    if (start_x > end_x) {
        std::swap(start_x, end_x);
    }
    if (start_y > end_y) {
        std::swap(start_y, end_y);
    }
    for (int y_position = start_y; y_position <= end_y; y_position++) {
        fill_span(start_x, end_x, y_position);
    }
}

void v_circle([[maybe_unused]] short handle, short x_position, short y_position, short radius)   /* filled, with its outline */
{
    for (int delta_y = -radius; delta_y <= radius; delta_y++) {
        int delta_x = 0;
        while ((delta_x + 1) * (delta_x + 1) + delta_y * delta_y <= radius * radius) {
            delta_x++;
        }
        fill_span(x_position - delta_x, x_position + delta_x, y_position + delta_y);
    }
    constexpr int degrees = 360;
    constexpr double to_radians = std::numbers::pi / 180.0;
    const auto point = [&](int angle, bool vertical) {
        const double value = vertical ? std::sin(angle * to_radians) : std::cos(angle * to_radians);
        return (vertical ? y_position : x_position) + static_cast<int>(std::lround(radius * value));
    };
    int step = 0;
    for (int angle = 0; angle < degrees; angle++) {  /* outline as a polygon of short lines */
        line(point(angle, false), point(angle, true), point(angle + 1, false), point(angle + 1, true), solid, step);
    }
}

/* Raster copy between memory forms (MFDB; fd_addr 0 = the screen); logic operation mode 0-15 on (s, d). */
void vro_cpyfm([[maybe_unused]] short handle, short mode, be<short> *pxy, MFDB *source, MFDB *target)
{
    /* a memory form as bytes: the screen, or fd_wdwidth words per line for fd_h lines */
    struct Form {
        std::span<unsigned char> bytes;
        int line_width;
        int width;
        int height;
        bool screen;
    };
    const auto form = [](const MFDB &mfdb) {
        auto *address = static_cast<unsigned char *>(static_cast<void *>(mfdb.fd_addr));
        if (address == nullptr) {
            return Form{ logical_screen(), line_bytes, screen_width, screen_height, true };
        }
        const int width = short{mfdb.fd_wdwidth} * 2;
        const int height = short{mfdb.fd_h};
        return Form{ { address, static_cast<std::size_t>(width * height) }, width, short{mfdb.fd_w}, height, false };
    };
    const Form from = form(*source);
    const Form target_form = form(*target);
    const auto point_list = points(pxy, 6);
    trace("vro_cpyfm mode {} {},{}-{},{} -> {},{} {} -> {}", mode, short{item(point_list, 0)},
          short{item(point_list, 1)}, short{item(point_list, 2)}, short{item(point_list, 3)},
          short{item(point_list, 4)}, short{item(point_list, dest_y)}, from.screen ? "screen" : "form",
          target_form.screen ? "screen" : "form");
    const int source_x = item(point_list, 0);
    const int source_y = item(point_list, 1);
    const int box_width = item(point_list, 2) - item(point_list, 0) + 1;
    const int box_height = item(point_list, 3) - item(point_list, 1) + 1;
    const int delta_x = item(point_list, 4);
    const int delta_y = item(point_list, dest_y);
    /* rows and columns in an order that is safe when source and target overlap */
    const bool same = target_form.bytes.data() == from.bytes.data();
    const bool upwards = same && delta_y > source_y;
    const bool leftwards = same && delta_y == source_y && delta_x > source_x;
    for (int row_index = 0; row_index < box_height; row_index++) {
        const int row = upwards ? box_height - 1 - row_index : row_index;
        for (int column_index = 0; column_index < box_width; column_index++) {
            const int col = leftwards ? box_width - 1 - column_index : column_index;
            const int x_position = delta_x + col;
            const int y_position = delta_y + row;
            if (x_position < 0 || y_position < 0 || x_position >= target_form.width || y_position >= target_form.height
                || (target_form.screen && !inside(x_position, y_position))) {
                continue;
            }
            const int pixel_x = source_x + col;
            const int pixel_y = source_y + row;
            const auto source_index = static_cast<std::size_t>(pixel_y * from.line_width + (pixel_x >> 3));
            // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): inside the clipped area
            const bool source_bit = ((from.bytes[source_index] >> (7 - (pixel_x & 7))) & 1) != 0;
            // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): inside the clipped area
            unsigned char &byte = target_form.bytes[static_cast<std::size_t>(y_position * target_form.line_width + (x_position >> 3))];
            const auto mask = static_cast<unsigned char>(leftmost_pixel >> (x_position & 7));
            const bool destination_bit = (byte & mask) != 0;
            /* bit order of the VDI modes: the result for source s, destination d is bit 3 - (2s + d) of mode
               (so 3 = S_ONLY, 6 = S_XOR_D, 7 = S_OR_D) */
            const bool result = ((mode >> (3 - ((source_bit ? 2 : 0) | (destination_bit ? 1 : 0)))) & 1) != 0;
            if (result) {
                byte |= mask;
            } else {
                byte &= static_cast<unsigned char>(~mask);
            }
        }
    }
}

/* ---- attributes ---- */

void vs_clip([[maybe_unused]] short handle, short flag, be<short> *pxy)
{
    Attributes &current_attributes = attributes();
    current_attributes.clipping = flag != 0;
    if (current_attributes.clipping) {
        const auto point_list = points(pxy, 4);
        current_attributes.clip = { std::min<short>(item(point_list, 0), item(point_list, 2)),
                                   std::min<short>(item(point_list, 1), item(point_list, 3)),
                   std::max<short>(item(point_list, 0), item(point_list, 2)), std::max<short>(item(point_list, 1), item(point_list, 3)) };
    }
}

short vswr_mode([[maybe_unused]] short handle, short mode)
{
    attributes().write_mode = mode >= mode_replace && mode <= mode_reverse_transparent ? mode : short{mode_replace};
    return attributes().write_mode;
}
short vsf_color([[maybe_unused]] short handle, short color) { attributes().fill_color = color; return color; }
short vsf_interior([[maybe_unused]] short handle, short style) { attributes().fill_interior = style; return style; }
short vsf_style([[maybe_unused]] short handle, short style) { attributes().fill_style = style; return style; }
short vsl_type([[maybe_unused]] short handle, short style) { attributes().line_type = style; return style; }
void vsl_udsty([[maybe_unused]] short handle, short pattern) { attributes().line_user = static_cast<unsigned short>(pattern); }
short vst_color([[maybe_unused]] short handle, short color) { attributes().text_color = color; return color; }
void vs_color([[maybe_unused]] short handle, [[maybe_unused]] short index, [[maybe_unused]] be<short> *rgb) { }   /* monochrome */

/* ---- text: the three system fonts from linea.c ---- */

const unsigned char *linea_font(int index, int *width, int *height, int *form_width, int *top);

/* The largest system font whose size is at most point (high resolution: 6x6 = 8 pt, 8x8 = 9, 8x16 = 10). */
short vst_point([[maybe_unused]] short handle, short point, be<short> *char_width, be<short> *char_height,
                be<short> *cell_width, be<short> *cell_height)
{
    constexpr std::array<short, 3> points_of_font = { 8, 9, 10 };
    int &font = attributes().text_font;
    font = point >= points_of_font.at(2) ? 2 : point >= points_of_font.at(1) ? 1 : 0;
    int width = 0;
    int height = 0;
    int form_width = 0;
    int top = 0;
    linea_font(font, &width, &height, &form_width, &top);
    *char_width = static_cast<short>(width);
    *char_height = static_cast<short>(top);
    *cell_width = static_cast<short>(width);
    *cell_height = static_cast<short>(height);
    return points_of_font.at(static_cast<std::size_t>(font));
}

/* Text with its baseline at y (GEM default alignment), in the text colour and writing mode. */
void v_gtext([[maybe_unused]] short handle, short x_position, short y_position, char *text)
{
    int width = 0;
    int height = 0;
    int form_width = 0;
    int top = 0;
    const Attributes &current_attributes = attributes();
    const unsigned char *form = linea_font(current_attributes.text_font, &width, &height, &form_width, &top);
    const std::string_view characters(text);
    trace("v_gtext {},{} font {} mode {}: {}", x_position, y_position, current_attributes.text_font,
          current_attributes.write_mode, characters.substr(0, traced_characters));
    const std::span<const unsigned char> font_form(form, static_cast<std::size_t>(form_width * height));
    const std::size_t row_bytes = static_cast<std::size_t>(form_width);
    int left = x_position;
    for (const char character : characters) {
        const int bit_start = static_cast<unsigned char>(character) * width;
        for (int row = 0; row < height; row++) {
            const auto line_bits = font_form.subspan(static_cast<std::size_t>(row) * row_bytes, row_bytes);
            for (int column = 0; column < width; column++) {
                const int bit = bit_start + column;
                // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): inside the clipped area
                const bool set = ((line_bits[static_cast<std::size_t>(bit >> 3)] >> (7 - (bit & 7))) & 1) != 0;
                plot(left + column, y_position - top + row, set, current_attributes.text_color);
            }
        }
        left += width;
    }
}

/* Mouse cursor: Windows draws its own; the program hides it while drawing (count as in GEM). */
void v_hide_c([[maybe_unused]] short handle) { vdi().cursor_hidden++; }
void v_show_c([[maybe_unused]] short handle, short reset)
{
    int &hidden = vdi().cursor_hidden;
    hidden = reset == 0 ? 0 : std::max(hidden - 1, 0);
}

/* The AES (gem_objects.c) draws with the same VDI but must leave the program's attributes as they were. */
void vdi_push()
{
    vdi().saved = vdi().current;
    attributes().clipping = false;
    attributes().write_mode = mode_replace;
}
void vdi_pop() { vdi().current = vdi().saved; }
void vdi_set_font(int index) { attributes().text_font = index; }       /* 0 = 6x6, 2 = 8x16 */

/* ---- input ---- */

/* VDI 124: buttons, position */
void vq_mouse([[maybe_unused]] short handle, be<short> *status, be<short> *x_position, be<short> *y_position)
{
    constexpr int poll_microseconds = 250;
    st_time(poll_microseconds);                   /* polling loops count these calls (st_timing.c) */
    int mouse_x = 0;
    int mouse_y = 0;
    int buttons = 0;
    int shift = 0;
    input_state(&mouse_x, &mouse_y, &buttons, &shift);
    *status = static_cast<short>(buttons);        /* bit 0 left, bit 1 right (as InputEvent) */
    *x_position = static_cast<short>(mouse_x);
    *y_position = static_cast<short>(mouse_y);
}

void vq_key_s([[maybe_unused]] short handle, be<short> *status)   /* VDI 128: Shift, Control, Alternate (Kbshift bits 0-3) */
{
    constexpr int shift_keys = 0x0F;
    int mouse_x = 0;
    int mouse_y = 0;
    int buttons = 0;
    int shift = 0;
    input_state(&mouse_x, &mouse_y, &buttons, &shift);
    *status = static_cast<short>(shift & shift_keys);
}
