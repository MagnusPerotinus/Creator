/* AES windows and graf_*. GEM windows are drawn into the ST screen like on
   the ST: a frame of 19-pixel elements (title bar with closer/fuller, info line, vertical/horizontal
   sliders with arrows, sizer) around a work area the program draws itself after a WM_REDRAW message.
   Clicks on the frame become messages (WM_CLOSED, WM_FULLED, WM_ARROWED, WM_VSLID/HSLID, WM_MOVED,
   WM_SIZED, WM_TOPPED); the rectangle list (WF_FIRSTXYWH/NEXTXYWH) is the visible part of the work area. */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

#include "creator.h"
#include "input.h"
#include "script_wait.h"
#include "stubs.h"

void vdi_push();
void vdi_pop();
void vdi_set_font(int index);
void aes_post_message(short type, short handle, short word_1, short word_2, short word_3, short word_4);   /* gem_events.c */
short gem_choose_file(char *path, char *file, be<short> *button);   /* gem_file_selector.c */
void screen_set_cursor(int shape);                /* screen_window.c */

namespace {

/* window kinds (the parts of its frame) */
constexpr unsigned kind_name = 0x001;
constexpr unsigned kind_closer = 0x002;
constexpr unsigned kind_fuller = 0x004;
constexpr unsigned kind_mover = 0x008;
constexpr unsigned kind_info = 0x010;
constexpr unsigned kind_sizer = 0x020;
constexpr unsigned kind_up_arrow = 0x040;
constexpr unsigned kind_down_arrow = 0x080;
constexpr unsigned kind_vslide = 0x100;
constexpr unsigned kind_left_arrow = 0x200;
constexpr unsigned kind_right_arrow = 0x400;
constexpr unsigned kind_hslide = 0x800;
constexpr unsigned kind_top = kind_name | kind_closer | kind_fuller | kind_mover;
constexpr unsigned kind_right = kind_vslide | kind_up_arrow | kind_down_arrow | kind_sizer;
constexpr unsigned kind_bottom = kind_hslide | kind_left_arrow | kind_right_arrow;

/* wind_get / wind_set fields */
constexpr short wf_name = 2;
constexpr short wf_info = 3;
constexpr short wf_workxywh = 4;
constexpr short wf_currxywh = 5;
constexpr short wf_prevxywh = 6;
constexpr short wf_fullxywh = 7;
constexpr short wf_hslide = 8;
constexpr short wf_vslide = 9;
constexpr short wf_top = 10;
constexpr short wf_firstxywh = 11;
constexpr short wf_nextxywh = 12;
constexpr short wf_newdesk = 14;
constexpr short wf_hslsize = 15;
constexpr short wf_vslsize = 16;

/* messages */
constexpr short wm_redraw = 20;
constexpr short wm_topped = 21;
constexpr short wm_closed = 22;
constexpr short wm_fulled = 23;
constexpr short wm_arrowed = 24;
constexpr short wm_hslid = 25;
constexpr short wm_vslid = 26;
constexpr short wm_sized = 27;
constexpr short wm_moved = 28;
/* WM_ARROWED: one line or column */
constexpr short arrow_up = 2;
constexpr short arrow_down = 3;
constexpr short arrow_left = 6;
constexpr short arrow_right = 7;

/* The TOS 1.04 frame in high resolution, measured on the original in Hatari (window check, 2026-12-01): every
   gadget is a 19 x 19 box with its border lines; gadgets above each other and the right column with the
   window's border share one line, the title bar starts right after the closer. Creator's window is 643 pixels
   wide (from wind_calc), so its right line is off the screen. Text in a gadget sits half a pixel right and down
   of the middle (TOS rounds up). */
constexpr int gadget_size = 19;
constexpr int gadget_step = gadget_size - 1;      /* gadgets in a column share one border line */
constexpr short pattern_title = 2;                /* dither of the top window's title bar */
constexpr int title_gap_before = 14;              /* white gap before the title text (as TOS 1.04 draws it) */
constexpr int title_gap_after = 1;                /* and after it */
constexpr int desk_top = 19;
constexpr int screen_width = 640;
constexpr int screen_height = 400;
constexpr std::size_t max_windows = 8;            /* handle 0 (the desktop) and windows 1-7 */
constexpr std::size_t max_rectangles = 64;        /* longest rectangle list kept */
constexpr int slider_range = 1000;                /* GEM uses thousandths of the available space. */
constexpr int smallest_thumb = 16;
constexpr short smallest_window = 80;
constexpr DWORD poll_ms = 20;

/* VDI values */
constexpr short mode_replace = 1;
constexpr short mode_transparent = 2;
constexpr short mode_xor = 3;
constexpr short interior_hollow = 0;
constexpr short interior_solid = 1;
constexpr short interior_pattern = 2;
constexpr short pattern_light = 1;                /* dither styles (vsf_style with interior 2) */
constexpr short pattern_desktop = 4;
constexpr short line_user = 7;                    /* vsl_type: the vsl_udsty pattern */
constexpr short dotted_line = 0x5555;             /* every other pixel */
constexpr int black = 1;
constexpr int white = 0;
constexpr int system_font = 2;
constexpr int char_width = 8;
constexpr int char_height = 16;
constexpr int baseline = 13;

struct Rect {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    [[nodiscard]] int right() const { return left + width; }
    [[nodiscard]] int bottom() const { return top + height; }
    [[nodiscard]] bool holds(int point_x, int point_y) const { return width > 0 && point_x >= left && point_y >= top
                                                              && point_x < right() && point_y < bottom(); }
};

struct Window {
    bool used = false;
    bool open = false;
    unsigned kind = 0;
    Rect current;
    Rect previous;
    std::string name;
    std::string info;
    int hslide = 1;                               /* A size of -1 selects the default thumb. */
    int vslide = 1;
    int hsize = -1;
    int vsize = -1;
};

struct WindowsState {
    std::array<Window, max_windows> windows;      /* index = handle; 0 = desktop */
    std::vector<int> stack;                       /* open windows, top first */
    std::vector<Rect> visible;                    /* rectangle list: the work area minus the windows above it */
    std::size_t visible_next = 0;
};

WindowsState &state()
{
    static WindowsState windows_state;
    return windows_state;
}

Window &window(int handle) { return state().windows.at(static_cast<std::size_t>(handle)); }
bool valid_handle(int handle) { return handle > 0 && static_cast<std::size_t>(handle) < max_windows; }

constexpr Rect desktop() { return Rect{0, desk_top, screen_width, screen_height - desk_top}; }

/* ---- geometry ---- */

/* what each part of the frame takes from the work area (beside the 1-pixel border) */
int top_height(unsigned kind) { return (kind & kind_top) != 0 ? gadget_step : 0; }
int info_height(unsigned kind) { return (kind & kind_info) != 0 ? gadget_step : 0; }
int right_width(unsigned kind) { return (kind & kind_right) != 0 ? gadget_step : 0; }
/* a sizer alone also takes the bottom row (TOS 1.04: Creator's page ends above it, the row stays empty) */
int bottom_height(unsigned kind) { return (kind & (kind_bottom | kind_sizer)) != 0 ? gadget_step : 0; }

Rect work_of(unsigned kind, Rect rect)               /* border box -> work area (1-pixel border) */
{
    const int top = top_height(kind) + info_height(kind);
    return Rect{rect.left + 1, rect.top + 1 + top, rect.width - 2 - right_width(kind), rect.height - 2 - top - bottom_height(kind)};
}

Rect border_of(unsigned kind, Rect width)
{
    const int top = top_height(kind) + info_height(kind);
    return Rect{width.left - 1, width.top - 1 - top, width.width + 2 + right_width(kind), width.height + 2 + top + bottom_height(kind)};
}

/* the part two rectangles share (w or h <= 0: none) */
Rect intersection(const Rect &first_item, const Rect &second_item)
{
    const int start_x = std::max(first_item.left, second_item.left);
    const int start_y = std::max(first_item.top, second_item.top);
    return Rect{start_x, start_y, std::min(first_item.right(), second_item.right()) - start_x,
                std::min(first_item.bottom(), second_item.bottom()) - start_y};
}

std::array<be<short>, 4> corners(const Rect &rect)
{
    std::array<be<short>, 4> pxy{};
    pxy.at(0) = static_cast<short>(rect.left);
    pxy.at(1) = static_cast<short>(rect.top);
    pxy.at(2) = static_cast<short>(rect.right() - 1);
    pxy.at(3) = static_cast<short>(rect.bottom() - 1);
    return pxy;
}

void store(const Rect &rect, be<short> *x_position, be<short> *y_position, be<short> *width, be<short> *height)
{
    *x_position = static_cast<short>(rect.left);
    *y_position = static_cast<short>(rect.top);
    *width = static_cast<short>(rect.width);
    *height = static_cast<short>(rect.height);
}

/* ---- drawing ---- */

void box(const Rect &rect, short interior, short style, int color)
{
    std::array<be<short>, 4> pxy = corners(rect);
    vswr_mode(0, mode_replace);
    vsf_color(0, static_cast<short>(color));
    vsf_interior(0, interior);
    vsf_style(0, style);
    vr_recfl(0, pxy.data());
}

void outline(const Rect &rect)
{
    box(Rect{rect.left, rect.top, rect.width, 1}, interior_solid, 1, black);
    box(Rect{rect.left, rect.bottom() - 1, rect.width, 1}, interior_solid, 1, black);
    box(Rect{rect.left, rect.top, 1, rect.height}, interior_solid, 1, black);
    box(Rect{rect.right() - 1, rect.top, 1, rect.height}, interior_solid, 1, black);
}

void label(int x_position, int y_position, const std::string &text)
{
    std::string copy = text;                      /* (the ST binding takes char *) */
    vdi_set_font(system_font);
    vst_color(0, black);
    vswr_mode(0, mode_transparent);
    v_gtext(0, static_cast<short>(x_position), static_cast<short>(y_position + baseline), copy.data());
}

void gadget(const Rect &rect, std::string_view symbol = {})
{
    box(rect, interior_hollow, 0, white);
    outline(rect);
    if (!symbol.empty()) {
        label(rect.left + (rect.width - char_width + 1) / 2, rect.top + (rect.height - char_height + 1) / 2, std::string(symbol));
    }
}

/* TOS 1.04 draws one gadget for a size of -1. In the ROLAND Arrange
   capture the 309-pixel track starts at 55. At position 90 the thumb
   covers 81 through 99 inclusive. A size of 1000 fills the track. */
void slider(const Rect &rect, bool vertical, int position, int size)
{
    box(rect, interior_pattern, pattern_light, black);   /* track: light grey */
    outline(rect);
    const int length = vertical ? rect.height : rect.width;
    const int requested = size < 0 ? gadget_size : std::max(size * length / slider_range, smallest_thumb);
    const int thumb = std::min(requested, length);
    const int offset = (length - thumb) * std::clamp(position, 0, slider_range) / slider_range;
    gadget(vertical ? Rect{rect.left, rect.top + offset, rect.width, thumb} : Rect{rect.left + offset, rect.top, thumb, rect.height});
}

/* the parts of a window's frame (w = 0: the window has none) */
struct Parts {
    Rect closer, fuller, title, info, up_arrow, down_arrow, vtrack, bottom_row, left, right, htrack, sizer, work;
};

Parts parts_of(const Window &win)
{
    const Rect rect = win.current;
    const unsigned window_kind = win.kind;
    const int top = top_height(window_kind);
    const int info = info_height(window_kind);
    const int right = right_width(window_kind);
    const int bottom = bottom_height(window_kind);
    const int right_column = rect.right() - gadget_size;             /* x of the right column's left line */
    const int last_line = rect.bottom() - 1;                          /* y of the window's bottom line */
    Parts parts;
    if (top != 0) {
        int left = rect.left;
        int end = right != 0 || (window_kind & kind_fuller) != 0 ? right_column : rect.right();
        if ((window_kind & kind_closer) != 0) {
            parts.closer = Rect{left, rect.top, gadget_size, gadget_size};
            left += gadget_size;
        }
        if ((window_kind & kind_fuller) != 0) {
            parts.fuller = Rect{right_column, rect.top, gadget_size, gadget_size};
        }
        parts.title = Rect{left, rect.top, end - left, gadget_size};
    }
    if (info != 0) {
        const int end = right != 0 ? right_column + 1 : rect.right();
        parts.info = Rect{rect.left, rect.top + top, end - rect.left, gadget_size};
    }
    if (right != 0) {
        int y_position = rect.top + top + info;                       /* shares the line above */
        int end = bottom != 0 ? last_line - gadget_step : last_line;   /* y of the lowest line of the column */
        if ((window_kind & kind_up_arrow) != 0) {
            parts.up_arrow = Rect{right_column, y_position, gadget_size, gadget_size};
            y_position += gadget_step;
        }
        if ((window_kind & kind_sizer) != 0) {
            parts.sizer = Rect{right_column, last_line - gadget_step, gadget_size, gadget_size};
            end = last_line - gadget_step;
        }
        if ((window_kind & kind_down_arrow) != 0) {
            parts.down_arrow = Rect{right_column, end - gadget_step, gadget_size, gadget_size};
            end -= gadget_step;
        }
        if ((window_kind & kind_vslide) != 0) {
            parts.vtrack = Rect{right_column, y_position, gadget_size, end - y_position + 1};
        }
    }
    if (bottom != 0) {
        const int y_position = last_line - gadget_step;
        int x_position = rect.left;
        int end = right != 0 ? right_column : rect.right() - 1;      /* x of the row's last line */
        parts.bottom_row = Rect{rect.left, y_position, end - rect.left + 1, gadget_size};
        if ((window_kind & kind_left_arrow) != 0) {
            parts.left = Rect{x_position, y_position, gadget_size, gadget_size};
            x_position += gadget_step;
        }
        if ((window_kind & kind_right_arrow) != 0) {
            parts.right = Rect{end - gadget_step, y_position, gadget_size, gadget_size};
            end -= gadget_step;
        }
        if ((window_kind & kind_hslide) != 0) {
            parts.htrack = Rect{x_position, y_position, end - x_position + 1, gadget_size};
        }
    }
    parts.work = work_of(window_kind, rect);
    return parts;
}

void gadget_if_there(const Rect &rect, std::string_view symbol)
{
    if (rect.width != 0) {
        gadget(rect, symbol);
    }
}

/* draws a window's border and gadgets (not its work area); the gadget symbols are characters of the system font */
void draw_frame(int handle)
{
    constexpr int title_margin = 4;
    const Window &win = window(handle);
    const Parts parts = parts_of(win);
    const bool top = !state().stack.empty() && state().stack.front() == handle;
    vdi_push();
    outline(win.current);
    if (parts.title.width > 0) {
        box(parts.title, top ? interior_pattern : interior_hollow, pattern_title, black);   /* dots on the top window */
        outline(parts.title);
        const int length = static_cast<int>(win.name.size()) * char_width;
        const int text_x = parts.title.left + (parts.title.width - length + 1) / 2;
        const int gap_left = std::max(text_x - title_gap_before, parts.title.left + 1);
        const int gap_right = std::min(text_x + length + title_gap_after, parts.title.right() - 1);
        box(Rect{gap_left, parts.title.top + 1, gap_right - gap_left, parts.title.height - 2}, interior_hollow, 0, white);
        label(text_x, parts.title.top + (parts.title.height - char_height + 1) / 2, win.name);
    }
    gadget_if_there(parts.closer, "\x05");        /* 1-4 arrows up, down, right, left; 5 closer, 6 sizer, 7 fuller */
    gadget_if_there(parts.fuller, "\x07");
    if (parts.info.width != 0) {
        gadget(parts.info);
        label(parts.info.left + title_margin, parts.info.top + 2, win.info);
    }
    gadget_if_there(parts.up_arrow, "\x01");
    gadget_if_there(parts.down_arrow, "\x02");
    if (parts.vtrack.width != 0) {
        slider(parts.vtrack, true, win.vslide, win.vsize);
    }
    gadget_if_there(parts.bottom_row, {});
    gadget_if_there(parts.left, "\x04");
    gadget_if_there(parts.right, "\x03");
    if (parts.htrack.width != 0) {
        slider(parts.htrack, false, win.hslide, win.hsize);
    }
    gadget_if_there(parts.sizer, "\x06");
    vdi_pop();
}

void subtract(std::vector<Rect> &list, const Rect &cut);

/* the grey desktop in `area`, where no window covers it (the AES draws the desktop around the windows, so a
   window's work area keeps what the program drew there) */
void draw_desktop(const Rect &area)
{
    std::vector<Rect> uncovered{intersection(area, desktop())};
    for (const int handle : state().stack) {
        subtract(uncovered, window(handle).current);
    }
    vdi_push();
    for (const Rect &piece : uncovered) {
        if (piece.width > 0 && piece.height > 0) {
            std::array<be<short>, 4> clip = corners(piece);
            vs_clip(0, 1, clip.data());
            box(desktop(), interior_pattern, pattern_desktop, black);   /* GEM desktop: grey */
        }
    }
    vdi_pop();
}

void post(short type, int handle, const Rect &rect = {})
{
    aes_post_message(type, static_cast<short>(handle), static_cast<short>(rect.left), static_cast<short>(rect.top),
                     static_cast<short>(rect.width), static_cast<short>(rect.height));
}

enum class WorkRedraw { full, exposed };

/* Moving a window can expose its new work area outside the old bounds.
   FMD_FINISH only uncovers the part previously covered by the dialog. */
void redraw_area(const Rect &area, WorkRedraw mode = WorkRedraw::full)
{
    draw_desktop(area);
    const std::vector<int> &stack = state().stack;
    for (auto handle = stack.rbegin(); handle != stack.rend(); ++handle) {
        draw_frame(*handle);
        const Window &win = window(*handle);
        const Rect work = work_of(win.kind, win.current);
        const Rect damage = mode == WorkRedraw::exposed ? intersection(area, work) : work;
        if (damage.width > 0 && damage.height > 0) {
            post(wm_redraw, *handle, damage);
        }
    }
}

void remove_from_stack(int handle) { std::erase(state().stack, handle); }

void to_top(int handle)
{
    remove_from_stack(handle);
    state().stack.insert(state().stack.begin(), handle);
}

/* ---- rectangle list ---- */

/* `cut` taken out of every rectangle of the list (up to four pieces remain of each) */
void subtract(std::vector<Rect> &list, const Rect &cut)
{
    std::vector<Rect> out;
    const auto add = [&out](const Rect &rect) {
        if (out.size() < max_rectangles) {
            out.push_back(rect);
        }
    };
    for (const Rect &rect : list) {
        const Rect common = intersection(rect, cut);
        if (common.width <= 0 || common.height <= 0) {
            add(rect);
            continue;
        }
        if (common.top > rect.top) {
            add(Rect{rect.left, rect.top, rect.width, common.top - rect.top});
        }
        if (common.bottom() < rect.bottom()) {
            add(Rect{rect.left, common.bottom(), rect.width, rect.bottom() - common.bottom()});
        }
        if (common.left > rect.left) {
            add(Rect{rect.left, common.top, common.left - rect.left, common.height});
        }
        if (common.right() < rect.right()) {
            add(Rect{common.right(), common.top, rect.right() - common.right(), common.height});
        }
    }
    list = out;
}

/* the rectangle list of a window: its work area on the desktop minus every window above it in the stack */
void build_rectangles(int handle)
{
    WindowsState &windows = state();
    const Rect seen = intersection(work_of(window(handle).kind, window(handle).current), desktop());
    windows.visible.clear();
    if (seen.width > 0 && seen.height > 0) {
        windows.visible.push_back(seen);
    }
    for (const int above : windows.stack) {
        if (above == handle) {
            break;
        }
        subtract(windows.visible, window(above).current);
    }
    windows.visible_next = 0;
}

Rect next_rectangle()
{
    WindowsState &windows = state();
    if (windows.visible_next >= windows.visible.size()) {
        return Rect{};
    }
    return windows.visible.at(windows.visible_next++);
}

/* ---- graf ---- */

/* the dotted rubber-band frame of graf_dragbox/graf_rubberbox; XOR, so drawing it twice removes it */
void xor_frame(const Rect &rect)
{
    constexpr std::size_t point_words = 10;
    vdi_push();
    const int right = rect.right() - 1;
    const int bottom = rect.bottom() - 1;
    const std::array<int,
    point_words> points{rect.left, rect.top, right, rect.top, right, bottom, rect.left, bottom, rect.left,
            rect.top + 1};
    std::array<be<short>, point_words> pxy{};
    std::ranges::transform(points, pxy.begin(), [](int value) { return static_cast<short>(value); });
    vswr_mode(0, mode_xor);
    vsl_type(0, line_user);
    vsl_udsty(0, dotted_line);
    v_pline(0, static_cast<short>(point_words / 2), pxy.data());
    vdi_pop();
}

struct Mouse {
    int x_position = 0;
    int y_position = 0;
    int buttons = 0;
    int shift = 0;
    [[nodiscard]] bool left_down() const { return (static_cast<unsigned>(buttons) & 1U) != 0; }
};

Mouse mouse_now()
{
    Mouse mouse;
    input_state(&mouse.x_position, &mouse.y_position, &mouse.buttons, &mouse.shift);
    return mouse;
}

void drop_pending_input()
{
    InputEvent rest{};
    while (input_pop(&rest)) {
    }
}

/* the frame moves from `from` to `to` on the screen */
void move_frame(Rect &from, const Rect &target)
{
    if (target.left != from.left || target.top != from.top || target.width != from.width || target.height != from.height) {
        xor_frame(from);
        from = target;
        xor_frame(from);
    }
}

}  // namespace

/* type 0 (WC_BORDER): work area -> whole window; type 1 (WC_WORK): whole window -> work area */
short wind_calc(short type, short kind, short x_position, short y_position, short width, short height,
                be<short> *result_x, be<short> *result_y, be<short> *result_width, be<short> *result_height)
{
    const unsigned parts = static_cast<std::uint16_t>(kind);
    const Rect input{x_position, y_position, width, height};
    store(type == 0 ? border_of(parts, input) : work_of(parts, input), result_x, result_y, result_width, result_height);
    return 1;
}

/* ---- window calls ---- */

short wind_create(short kind, short x_position, short y_position, short width, short height)
{
    for (int handle = 1; valid_handle(handle); handle++) {
        Window &win = window(handle);
        if (!win.used) {
            win = Window();
            win.used = true;
            win.kind = static_cast<std::uint16_t>(kind);
            win.current = Rect{x_position, y_position, width, height};
            log_note("wind_create {}: kind 0x{:X}, {},{} {}x{}", handle, kind, x_position, y_position, width, height);
            return static_cast<short>(handle);
        }
    }
    return -1;
}

short wind_open(short handle, short x_position, short y_position, short width, short height)
{
    if (!valid_handle(handle) || !window(handle).used) {
        return 0;
    }
    Window &win = window(handle);
    win.open = true;
    win.previous = win.current;
    win.current = Rect{x_position, y_position, width, height};
    /* TOS leaves the work area as it was, the desktop where no other window lies: Creator's page is 620 pixels
       wide and the original shows the desktop pattern in the work area's last three columns (x 621-623, window
       check 2026-12-02). The port never drew the desktop under the window, so it draws it now, before the
       window joins the stack. */
    draw_desktop(work_of(win.kind, win.current));
    to_top(handle);
    draw_frame(handle);
    post(wm_redraw, handle, work_of(win.kind, win.current));
    return 1;
}

short wind_close(short handle)
{
    if (!valid_handle(handle) || !window(handle).open) {
        return 0;
    }
    window(handle).open = false;
    remove_from_stack(handle);
    redraw_area(window(handle).current);
    return 1;
}

short wind_delete(short handle)
{
    if (!valid_handle(handle)) {
        return 0;
    }
    if (window(handle).open) {
        wind_close(handle);
    }
    window(handle).used = false;
    return 1;
}

short wind_update(short mode)
{
    constexpr short end_mouse_control = 2;        /* END_MCTRL; the other modes change nothing here */
    if (mode == end_mouse_control) {
        script_page_unlocked();
    }
    return 1;
}

short wind_get(short handle, short field, be<short> *word_1, be<short> *word_2, be<short> *word_3, be<short> *word_4)
{
    *word_1 = *word_2 = *word_3 = *word_4 = 0;
    const bool desk = handle == 0;
    if (!desk && (!valid_handle(handle) || !window(handle).used)) {
        return 0;
    }
    const Window &win = window(handle);
    Rect rect;
    switch (field) {
    case wf_workxywh:
        rect = desk ? desktop() : work_of(win.kind, win.current);
        break;
    case wf_currxywh:
        rect = desk ? desktop() : win.current;
        break;
    case wf_prevxywh:
        rect = win.previous;
        break;
    case wf_fullxywh:
        rect = desktop();
        break;
    case wf_top:
        *word_1 = static_cast<short>(state().stack.empty() ? 0 : state().stack.front());
        return 1;
    case wf_hslide:
        *word_1 = static_cast<short>(win.hslide);
        return 1;
    case wf_vslide:
        *word_1 = static_cast<short>(win.vslide);
        return 1;
    case wf_hslsize:
        *word_1 = static_cast<short>(win.hsize);
        return 1;
    case wf_vslsize:
        *word_1 = static_cast<short>(win.vsize);
        return 1;
    case wf_firstxywh:
        if (desk) {
            rect = desktop();
            state().visible.clear();
        } else {
            build_rectangles(handle);
            rect = next_rectangle();
        }
        break;
    case wf_nextxywh:
        rect = next_rectangle();
        break;
    default:
        log_note("wind_get field {} not handled", field);
        return 1;
    }
    store(rect, word_1, word_2, word_3, word_4);
    return 1;
}

short wind_set(short handle, short field, short word_1, short word_2, short word_3, short word_4)
{
    constexpr unsigned word_shift = 16;
    if (handle < 0 || static_cast<std::size_t>(handle) >= max_windows) {
        return 0;
    }
    Window &win = window(handle);
    /* name/info: an address in two words; the program passes ST addresses of its own strings (0x134F24) */
    const auto text = [word_1, word_2]() -> std::string {
        const std::uint32_t high = static_cast<std::uint16_t>(word_1);
        const std::uint32_t address = (high << word_shift) | static_cast<std::uint16_t>(word_2);
        const char *string = static_cast<const char *>(static_cast<const void *>(ATARI_PTR(address)));
        return string != nullptr ? std::string(string) : std::string();
    };
    switch (field) {
    case wf_name:
        win.name = text();
        break;
    case wf_info:
        win.info = text();
        break;
    case wf_currxywh: {
        const Rect old = win.current;
        win.previous = old;
        win.current = Rect{word_1, word_2, word_3, word_4};
        if (win.open) {
            redraw_area(old);
        }
        return 1;
    }
    case wf_hslide:
        win.hslide = word_1;
        break;
    case wf_vslide:
        win.vslide = word_1;
        break;
    case wf_hslsize:
        win.hsize = word_1;
        break;
    case wf_vslsize:
        win.vsize = word_1;
        break;
    case wf_top:
        if (win.open) {
            to_top(handle);
            draw_frame(handle);
        }
        return 1;
    case wf_newdesk:
        return 1;
    default:
        log_note("wind_set field {} not handled", field);
        return 1;
    }
    if (win.open) {
        // Creator draws the song name directly on the title bar. A slider
        // change must repaint only its track or the file name disappears.
        const bool vertical = field == wf_vslide || field == wf_vslsize;
        if (vertical || field == wf_hslide || field == wf_hslsize) {
            const Parts parts = parts_of(win);
            const Rect &track = vertical ? parts.vtrack : parts.htrack;
            if (track.width > 0 && track.height > 0) {
                vdi_push();
                slider(track, vertical, vertical ? win.vslide : win.hslide, vertical ? win.vsize : win.hsize);
                vdi_pop();
            }
        } else {
            draw_frame(handle);
        }
    }
    return 1;
}

/* A box follows the mouse while the left button is down (inside the bounds); the end position. */
short graf_dragbox(short width, short height, short beginx, short beginy, short boundx, short boundy, short boundw,
                   short boundh, be<short> *endx, be<short> *endy)
{
    const Mouse start = mouse_now();
    if (!input_available() || !start.left_down()) {
        *endx = beginx;
        *endy = beginy;
        return 1;
    }
    Rect frame{beginx, beginy, width, height};
    xor_frame(frame);
    for (Mouse mouse = start; mouse.left_down();) {
        input_wait(poll_ms);
        mouse = mouse_now();
        int x_position = std::max<int>(beginx + mouse.x_position - start.x_position, boundx);
        int y_position = std::max<int>(beginy + mouse.y_position - start.y_position, boundy);
        if (x_position + width > boundx + boundw) {
            x_position = boundx + boundw - width;
        }
        if (y_position + height > boundy + boundh) {
            y_position = boundy + boundh - height;
        }
        move_frame(frame, Rect{x_position, y_position, width, height});
    }
    xor_frame(frame);
    drop_pending_input();
    *endx = static_cast<short>(frame.left);
    *endy = static_cast<short>(frame.top);
    return 1;
}

short graf_rubberbox(short x_position, short y_position, short minwidth, short minheight, be<short> *lastwidth, be<short> *lastheight)
{
    Mouse mouse = mouse_now();
    if (!input_available() || !mouse.left_down()) {
        *lastwidth = minwidth;
        *lastheight = minheight;
        return 1;
    }
    Rect frame{x_position, y_position, minwidth, minheight};
    xor_frame(frame);
    while (mouse.left_down()) {
        input_wait(poll_ms);
        mouse = mouse_now();
        move_frame(frame,
                   Rect{x_position, y_position, std::max<int>(mouse.x_position - x_position + 1, minwidth),
                std::max<int>(mouse.y_position - y_position + 1, minheight)});
    }
    xor_frame(frame);
    drop_pending_input();
    *lastwidth = static_cast<short>(frame.width);
    *lastheight = static_cast<short>(frame.height);
    return 1;
}

short graf_growbox(short /*sx*/, short /*sy*/, short /*sw*/, short /*sh*/, short /*fx*/, short /*fy*/, short /*fw*/, short /*fh*/)
{
    return 1;                                     /* the zoom effect is left out */
}

/* Mouse shapes: 0 arrow, 1 text cursor, 2 busy bee, 3 pointing hand, 4 flat hand, 5-7 crosses, 255 own
   form, 256 hide, 257 show. The host supplies shapes 0-7 from pointers.inc. */
short graf_mouse(short number, void * /*form*/)
{
    screen_set_cursor(number);
    return 1;
}

/* ---- window frame clicks (from evnt_multi) ---- */

/* a click on the frame of the top window: the message for the part hit */
void frame_click(int handle, const Window &win, const Parts &parts, int x_position, int y_position)
{
    /* a click on a track jumps there: WM_VSLID/HSLID with the position in thousandths (1-1000) */
    const auto slider_position = [](int offset, int length) {
        return static_cast<short>(std::clamp(offset * slider_range / std::max(length, 1), 1, slider_range));
    };
    const Rect rect = win.current;
    if (parts.closer.holds(x_position, y_position)) {
        post(wm_closed, handle);
    } else if (parts.fuller.holds(x_position, y_position)) {
        post(wm_fulled, handle);
    } else if (parts.up_arrow.holds(x_position, y_position)) {
        aes_post_message(wm_arrowed, static_cast<short>(handle), arrow_up, 0, 0, 0);
    } else if (parts.down_arrow.holds(x_position, y_position)) {
        aes_post_message(wm_arrowed, static_cast<short>(handle), arrow_down, 0, 0, 0);
    } else if (parts.left.holds(x_position, y_position)) {
        aes_post_message(wm_arrowed, static_cast<short>(handle), arrow_left, 0, 0, 0);
    } else if (parts.right.holds(x_position, y_position)) {
        aes_post_message(wm_arrowed, static_cast<short>(handle), arrow_right, 0, 0, 0);
    } else if (parts.vtrack.holds(x_position, y_position)) {
        aes_post_message(wm_vslid, static_cast<short>(handle),
                         slider_position(y_position - parts.vtrack.top, parts.vtrack.height), 0, 0, 0);
    } else if (parts.htrack.holds(x_position, y_position)) {
        aes_post_message(wm_hslid, static_cast<short>(handle),
                         slider_position(x_position - parts.htrack.left, parts.htrack.width), 0, 0, 0);
    } else if (parts.sizer.holds(x_position, y_position)) {
        be<short> width{};
        be<short> height{};
        graf_rubberbox(static_cast<short>(rect.left), static_cast<short>(rect.top), smallest_window, smallest_window, &width, &height);
        post(wm_sized, handle, Rect{rect.left, rect.top, width, height});
    } else if (parts.title.holds(x_position, y_position) && (win.kind & kind_mover) != 0) {
        be<short> new_x{};
        be<short> new_y{};
        const Rect desk = desktop();
        graf_dragbox(static_cast<short>(rect.width), static_cast<short>(rect.height), static_cast<short>(rect.left),
                     static_cast<short>(rect.top),
                     static_cast<short>(desk.left), static_cast<short>(desk.top), static_cast<short>(desk.width),
                     static_cast<short>(desk.height), &new_x, &new_y);
        if (new_x != rect.left || new_y != rect.top) {
            post(wm_moved, handle, Rect{new_x, new_y, rect.width, rect.height});
        }
    }
}

/* A button press at (x, y): true when it hit a window frame (a message was posted) or a lower window. */
bool window_frame_click(int x_position, int y_position)
{
    const std::vector<int> stack = state().stack;   /* (a copy: the messages may change the stack) */
    bool top = true;
    for (const int handle : stack) {
        const Window &win = window(handle);
        if (!win.current.holds(x_position, y_position)) {
            top = false;
            continue;
        }
        const Parts parts = parts_of(win);
        if (top && parts.work.holds(x_position, y_position)) {
            return false;                         /* work area of the top window: the program's click */
        }
        if (!top) {
            post(wm_topped, handle);
            return true;
        }
        frame_click(handle, win, parts, x_position, y_position);
        return true;
    }
    return false;
}

/* form_dial(FMD_FINISH) (gem_objects.c): TOS redraws the desktop and the window frames in the dialog's box and
   sends the windows a WM_REDRAW; it does not put back the pixels from before. The program redraws its page when
   its main loop gets the message, so an alert raised before that still shows the closed dialog behind it, as
   on the ST (Copy > Track with the same source and destination). */
void aes_redraw_area(short x_position, short y_position, short width, short height)
{
    redraw_area(Rect{x_position, y_position, width, height}, WorkRedraw::exposed);
}

/* GEM's file selector is a box over the program's window: when it closes, the window gets a WM_REDRAW for that
   area, and the program does its after-load work in draw_work_area (FUN_001231A8: the song's NOTEPAD when its
   object 7 text starts with '!' - the original shows it after Load Song). The port's selector is a
   Windows dialog (or the test answer), so the redraw is posted here. */
short fsel_input(char *path, char *file, be<short> *button)
{
    constexpr Rect selector_box{160, 56, 320, 304};
    const short result = gem_choose_file(path, file, button);
    script_file_selected(file, result != 0 && *button != 0);
    redraw_area(selector_box);
    return result;
}
