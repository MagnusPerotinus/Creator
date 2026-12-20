/* The window centres the 640x400 picture and preserves its aspect ratio.
   Apply the automatic display profile to every frame, with software rendering
   available on systems without OpenGL 3.3. */
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

const char *setting(const char *name);            /* settings.c */
const char *settings_file();

void display_save(HWND window);
bool crt_auto_render(std::vector<std::uint32_t> &pixels, int width, int height, const unsigned char *screen, bool invert);

namespace {

constexpr int st_width = 640;
constexpr int st_height = 400;
constexpr std::size_t st_pixels = std::size_t{st_width} * st_height;
constexpr std::size_t st_screen_bytes = st_pixels / 8;
constexpr int white_level = 255;

struct DisplayState {
    bool full_screen = false;
    bool changing_mode = false;                  /* SetWindowPos sends WM_SIZE synchronously */
    WINDOWPLACEMENT placement_before_full{};       /* (its length is set when it is filled) */

    /* the CRT filter */
    int map_width = 0;
    int map_height = 0;
    std::vector<int> map_source;                  /* per picture pixel: ST pixel index */
    std::vector<unsigned char> map_weight;        /* per picture pixel: scanline x corner darkening, 0-255 */
    std::vector<std::uint32_t> crt_pixels;        /* the filtered picture, 32-bit BGRX */
    std::array<unsigned char, st_screen_bytes> last_screen{};
    bool last_invert = false;
    bool crt_valid = false;
    bool opengl = false;            /* OpenGL returns bottom-up rows, software returns top-down */
    std::vector<unsigned char> light = std::vector<unsigned char>(st_pixels);   /* work areas of the filter */
    std::vector<unsigned char> glow = std::vector<unsigned char>(st_pixels);
    std::vector<unsigned char> blur = std::vector<unsigned char>(st_pixels);
};

DisplayState &display()
{
    static DisplayState state;
    return state;
}

/* ---- layout ---- */

/* the picture's rectangle inside the client area: centred, 640:400, black bars around it */
RECT picture_rect(RECT client, const DisplayState &state = display())
{
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    const int scale = std::min(width / st_width, height / st_height);
    int box_width = 0;
    int box_height = 0;
    if (width * st_height < height * st_width) {   /* proportional fit */
        box_width = width;
        box_height = width * st_height / st_width;
    } else {
        box_height = height;
        box_width = height * st_width / st_height;
    }
    // Windowed pictures use whole steps at 2x and half steps at 3x and 4x.
    // Full screen always uses the largest proportional picture.
    if (!state.full_screen && scale >= 2 && scale < 5) {
        const int step = scale == 2 ? st_height : st_height / 2;
        box_height = box_height / step * step;
        box_width = box_height * st_width / st_height;
    }
    box_width = std::max(box_width, 1);
    box_height = std::max(box_height, 1);
    RECT rect = {(width - box_width) / 2, (height - box_height) / 2, 0, 0};
    rect.right = rect.left + box_width;
    rect.bottom = rect.top + box_height;
    return rect;
}

/* ---- the CRT filter ---- */

/* The filter's loops run over every pixel of the picture each time the screen changes; their indices come
   from the loop bounds, so they use unchecked access. */
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-bounds-pointer-arithmetic)

/* software filter: for each picture pixel, the ST pixel it shows and its brightness weight */
void build_map(DisplayState &state, int width, int height)
{
    constexpr double coarse_lines = 0.6;          /* ST lines per pixel from which scanlines are not drawn */
    constexpr double scanline_depth = 0.42;
    constexpr double corner_x = 0.18;             /* darkening towards the left and right edges */
    constexpr double corner_y = 0.25;
    constexpr double half = 0.5;

    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    state.map_source.assign(pixels, 0);
    state.map_weight.assign(pixels, 0);
    state.crt_pixels.assign(pixels, 0);
    state.map_width = width;
    state.map_height = height;
    const double lines_per_pixel = static_cast<double>(st_height) / height;
    for (int y_position = 0; y_position < height; y_position++) {
        const auto row_start = static_cast<std::size_t>(y_position) * static_cast<std::size_t>(width);
        for (int x_position = 0; x_position < width; x_position++) {
            /* flat screen: picture point (-1..1) = ST screen point */
            const double screen_u = (x_position + half) / width * 2 - 1;
            const double screen_v = (y_position + half) / height * 2 - 1;
            const std::size_t index = row_start + static_cast<std::size_t>(x_position);
            const double source_x = (screen_u + 1) / 2 * st_width;
            const double source_y = (screen_v + 1) / 2 * st_height;
            state.map_source[index] = static_cast<int>(source_y) * st_width + static_cast<int>(source_x);
            /* scanlines: darker between the ST's lines, only where a line is several pixels high */
            double scan = 1.0;
            if (lines_per_pixel < coarse_lines) {
                const double line_phase = (source_y - std::floor(source_y)) * 2 - 1;   /* -1..1 across one ST line */
                scan = 1.0 - scanline_depth * line_phase * line_phase * line_phase * line_phase;
            }
            /* slightly darker towards the corners */
            const double edge = (1 - screen_u * screen_u * corner_x) * (1 - screen_v * screen_v * corner_y);
            const double weight = scan * edge;
            state.map_weight[index] = static_cast<unsigned char>(weight < 0 ? 0 : weight > 1 ? white_level : weight * white_level);
        }
    }
    state.crt_valid = false;
}

/* a box blur along one direction: `count` values `step` apart, read from `from`, written to `output` */
void box_blur(const unsigned char *from, unsigned char *output, int count, std::ptrdiff_t step)
{
    constexpr int radius = 2;                     /* a 5-pixel box */
    constexpr int box = 2 * radius + 1;
    int sum = 0;
    for (int index = -radius; index < count + radius; index++) {
        if (index + radius < count) {
            sum += from[(index + radius) * step];
        }
        if (index - radius - 1 >= 0) {
            sum -= from[(index - radius - 1) * step];
        }
        if (index >= 0 && index < count) {
            output[index * step] = static_cast<unsigned char>(sum / box);
        }
    }
}

/* software filter: the monochrome ST screen (1 bit per pixel, MSB first) to tinted BGRX pixels with glow */
void render_crt(DisplayState &state, std::span<const unsigned char, st_screen_bytes> screen, bool invert)
{
    /* paper-white phosphor, a little blue; black is a very dark grey (the tube is never fully black) */
    constexpr int tint_red = 228;
    constexpr int tint_green = 236;
    constexpr int tint_blue = 255;
    constexpr int floor_level = 10;
    constexpr int light_percent = 82;
    constexpr int glow_percent = 30;
    constexpr int percent = 100;
    constexpr unsigned red_shift = 16;
    constexpr unsigned green_shift = 8;
    constexpr unsigned bit_index_mask = 7;
    constexpr unsigned byte_shift = 3;

    for (std::size_t index = 0; index < st_pixels; index++) {
        /* bit 1 = black on the ST */
        const bool black = ((screen[index >> byte_shift] >> (bit_index_mask - (index & bit_index_mask))) & 1U) != 0;
        state.light[index] = (black != invert) ? 0 : white_level;
    }
    /* glow: a 5x5 box blur (two separable passes) */
    for (int y_position = 0; y_position < st_height; y_position++) {
        box_blur(&state.light[static_cast<std::size_t>(y_position) * st_width],
                 &state.blur[static_cast<std::size_t>(y_position) * st_width], st_width, 1);
    }
    for (int x_position = 0; x_position < st_width; x_position++) {
        box_blur(&state.blur[static_cast<std::size_t>(x_position)], &state.glow[static_cast<std::size_t>(x_position)], st_height, st_width);
    }
    const std::size_t pixels = state.crt_pixels.size();
    for (std::size_t index = 0; index < pixels; index++) {
        const auto source = static_cast<std::size_t>(state.map_source[index]);
        int level = state.light[source] * light_percent / percent + state.glow[source] * glow_percent / percent;
        level = std::min(level, white_level);
        level = floor_level + level * (white_level - floor_level) / white_level;
        level = level * state.map_weight[index] / white_level;
        state.crt_pixels[index] = static_cast<std::uint32_t>(level * tint_red / white_level) << red_shift |
                              static_cast<std::uint32_t>(level * tint_green / white_level) << green_shift |
                              static_cast<std::uint32_t>(level * tint_blue / white_level);
    }
    std::ranges::copy(screen, state.last_screen.begin());
    state.last_invert = invert;
    state.crt_valid = true;
}

// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,cppcoreguidelines-pro-bounds-pointer-arithmetic)

/* refresh state.crt_pixels: the OpenGL profile (crt_auto.cpp) if it renders, else the software filter */
void crt_update(DisplayState &state, int width, int height, const unsigned char *screen_bytes, bool invert)
{
    const std::span<const unsigned char, st_screen_bytes> screen(screen_bytes, st_screen_bytes);
    const bool resized = width != state.map_width || height != state.map_height;
    if (!resized && state.crt_valid && invert == state.last_invert && std::ranges::equal(screen, state.last_screen)) {
        return; // All crt-auto profiles are static. Skip texture upload and GPU readback when idle.
    }
    if (crt_auto_render(state.crt_pixels, width, height, screen_bytes, invert)) {
        state.map_width = width;
        state.map_height = height;
        state.opengl = true;
        std::ranges::copy(screen, state.last_screen.begin());
        state.last_invert = invert;
        state.crt_valid = true;
        return;
    }
    if (resized || state.opengl) {
        build_map(state, width, height);
    }
    state.opengl = false;
    render_crt(state, screen, invert);
}

/* ---- settings: section [window] of %APPDATA%\CreatorPort\creator.ini (settings.c) ---- */

void write_int(const char *key, int value)
{
    if (settings_file() != nullptr) {
        WritePrivateProfileStringA("window", key, std::to_string(value).c_str(), settings_file());
    }
}

int read_int(const char *key, int otherwise)
{
    return settings_file() != nullptr ? static_cast<int>(GetPrivateProfileIntA("window", key, otherwise, settings_file()))
                                      : otherwise;
}

void write_placement(const WINDOWPLACEMENT &placement)
{
    write_int("left", placement.rcNormalPosition.left);
    write_int("top", placement.rcNormalPosition.top);
    write_int("right", placement.rcNormalPosition.right);
    write_int("bottom", placement.rcNormalPosition.bottom);
    write_int("maximized", placement.showCmd == SW_SHOWMAXIMIZED ? 1 : 0);
}

MONITORINFO monitor_info(HMONITOR monitor)
{
    MONITORINFO info = {};
    info.cbSize = sizeof info;
    GetMonitorInfo(monitor, &info);
    return info;
}

void write_bytes(std::ostream &file, const void *data, std::size_t size)
{
    file.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
}

}  // namespace

bool display_full_screen() { return display().full_screen; }

int display_cursor_size(RECT client)
{
    // Match the visible picture, independent of DPI and black bars. Keep a
    // minimum of one physical pixel per original pixel for small windows.
    const RECT picture = picture_rect(client, display());
    /* 16 cursor pixels per 400 picture lines, as on the ST; 16 to 128 pixels */
    return std::clamp(MulDiv(picture.bottom - picture.top, 16, st_height), 16, 128);
}

/* client pixel -> ST pixel; false outside the picture (the point is clamped to the screen then) */
bool display_map_mouse(RECT client, int pixel_x, int pixel_y, int *x_position, int *y_position)
{
    constexpr double pixel_centre = 0.5;
    const RECT rect = picture_rect(client);
    const double fraction_x = (pixel_x - rect.left + pixel_centre) / static_cast<double>(rect.right - rect.left);
    const double fraction_y = (pixel_y - rect.top + pixel_centre) / static_cast<double>(rect.bottom - rect.top);
    const bool inside = fraction_x >= 0 && fraction_x < 1 && fraction_y >= 0 && fraction_y < 1;
    *x_position = std::clamp(static_cast<int>(std::floor(fraction_x * st_width)), 0, st_width - 1);
    *y_position = std::clamp(static_cast<int>(std::floor(fraction_y * st_height)), 0, st_height - 1);
    return inside;
}

/* ST pixel -> client pixel (the pixel's centre; for the keyboard mouse) */
POINT display_unmap(RECT client, int x_position, int y_position)
{
    constexpr double pixel_centre = 0.5;
    const RECT rect = picture_rect(client);
    return POINT{rect.left + static_cast<int>((x_position + pixel_centre) * (rect.right - rect.left) / st_width),
                 rect.top + static_cast<int>((y_position + pixel_centre) * (rect.bottom - rect.top) / st_height)};
}

/* ---- painting ---- */

void display_paint(HDC device_context, RECT client, const unsigned char *screen, bool invert)
{
    DisplayState &state = display();
    constexpr WORD bits_per_pixel = 32;
    const RECT rect = picture_rect(client, state);
    const auto black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    const std::array<RECT, 4> bars{{{0, 0, client.right, rect.top},
                                    {0, rect.bottom, client.right, client.bottom},
                                    {0, rect.top, rect.left, rect.bottom},
                                    {rect.right, rect.top, client.right, rect.bottom}}};
    for (const RECT &bar : bars) {
        if (bar.right > bar.left && bar.bottom > bar.top) {
            FillRect(device_context, &bar, black);
        }
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    crt_update(state, width, height, screen, invert);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = state.opengl ? height : -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = bits_per_pixel;
    info.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(device_context, rect.left, rect.top, width, height, 0, 0, 0, static_cast<UINT>(height),
                      state.crt_pixels.data(), &info, DIB_RGB_COLORS);
}

/* tests and screenshots: the filtered picture at width x height as a 24-bit BMP */
bool display_write_crt_bmp(const char *path, const unsigned char *screen, int width, int height)
{
    constexpr WORD bmp_magic = 0x4D42;            /* "BM" */
    constexpr WORD bits_per_pixel = 24;
    constexpr std::size_t bytes_per_pixel = 3;
    constexpr unsigned byte_mask = 0xFF;
    constexpr unsigned green_shift = 8;
    constexpr unsigned red_shift = 16;

    if (width < 1 || height < 1) return false;
    DisplayState state;
    const RECT picture = picture_rect({0, 0, width, height}, state);
    const int image_width = picture.right - picture.left;
    const int image_height = picture.bottom - picture.top;
    crt_update(state, image_width, image_height, screen, false);
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    const std::size_t row_bytes = (static_cast<std::size_t>(width) * bytes_per_pixel + 3) & ~std::size_t{3};
    BITMAPFILEHEADER file_header = {bmp_magic, 0, 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    file_header.bfSize = file_header.bfOffBits + static_cast<DWORD>(row_bytes * static_cast<std::size_t>(height));
    const BITMAPINFOHEADER info = {sizeof info, width, height, 1, bits_per_pixel, BI_RGB, 0, 0, 0, 0, 0};
    write_bytes(file, &file_header, sizeof file_header);
    write_bytes(file, &info, sizeof info);
    std::vector<unsigned char> row(row_bytes);
    const std::span<const std::uint32_t> pixels(state.crt_pixels);
    for (int y_position = height - 1; y_position >= 0; y_position--) {
        if (y_position < picture.top || y_position >= picture.bottom) {
            std::ranges::fill(row, 0);
            write_bytes(file, row.data(), row.size());
            continue;
        }
        auto out = row.begin() + static_cast<std::ptrdiff_t>(picture.left * bytes_per_pixel);
        const int y = state.opengl ? picture.bottom - 1 - y_position : y_position - picture.top;
        const auto line = pixels.subspan(static_cast<std::size_t>(y) * image_width, image_width);
        for (const std::uint32_t pixel : line) {
            *out++ = static_cast<unsigned char>(pixel & byte_mask);
            *out++ = static_cast<unsigned char>((pixel >> green_shift) & byte_mask);
            *out++ = static_cast<unsigned char>((pixel >> red_shift) & byte_mask);
        }
        write_bytes(file, row.data(), row.size());
    }
    return file.good();
}

/* the window rectangle for the start: the saved one if it is still on a monitor, else the largest whole
   scale that fits the work area of the monitor under the pointer (setting scale = n forces n) */
RECT display_start_rect(DWORD style, bool *maximized, bool *start_full)
{
    constexpr int least_width = 200;              /* a saved window smaller than this is not used */
    constexpr int least_height = 150;
    constexpr int largest_scale = 8;

    *maximized = read_int("maximized", 0) != 0;
    *start_full = read_int("fullscreen", 1) != 0;
    const RECT saved = {read_int("left", 0), read_int("top", 0), read_int("right", 0), read_int("bottom", 0)};
    const char *forced = setting("scale");        /* CREATOR_SCALE or creator.ini */
    if (forced == nullptr && saved.right - saved.left >= least_width && saved.bottom - saved.top >= least_height &&
        MonitorFromRect(&saved, MONITOR_DEFAULTTONULL) != nullptr) {
        return saved;
    }
    POINT pointer = {};
    GetCursorPos(&pointer);
    const RECT work = monitor_info(MonitorFromPoint(pointer, MONITOR_DEFAULTTOPRIMARY)).rcWork;
    RECT frame = {0, 0, 0, 0};
    AdjustWindowRect(&frame, style, FALSE);
    const int frame_w = frame.right - frame.left;
    const int frame_h = frame.bottom - frame.top;
    int scale = 1;
    while ((scale + 1) * st_width + frame_w <= work.right - work.left &&
           (scale + 1) * st_height + frame_h <= work.bottom - work.top) {
        scale++;
    }
    if (forced != nullptr) {
        const std::string_view text(forced);
        int wanted = 0;
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars takes a pointer range
        std::from_chars(text.data(), text.data() + text.size(), wanted);
        if (wanted >= 1 && wanted <= largest_scale) {
            scale = wanted;
            *start_full = false;                 /* honour an explicit window scale */
        }
    }
    const int width = scale * st_width + frame_w;
    const int height = scale * st_height + frame_h;
    RECT rect = {work.left + (work.right - work.left - width) / 2, work.top + (work.bottom - work.top - height) / 2, 0, 0};
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    *maximized = false;
    return rect;
}

void display_save(HWND window)
{
    const DisplayState &state = display();
    if (state.changing_mode || IsIconic(window)) {
        return;
    }
    if (state.full_screen) {                      /* remember the window as it was before */
        write_int("fullscreen", 1);
        write_placement(state.placement_before_full);
    } else {
        WINDOWPLACEMENT placement = {};
        placement.length = sizeof placement;
        GetWindowPlacement(window, &placement);
        write_int("fullscreen", 0);
        write_placement(placement);
    }
}

namespace {

// Cover rcMonitor, including the taskbar, without changing the display mode.
// A DPI transition can target another screen before the HWND has moved.
void fit_monitor(HWND window, const RECT *suggested)
{
    const HMONITOR monitor = suggested ? MonitorFromRect(suggested, MONITOR_DEFAULTTONEAREST)
                                       : MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    const RECT screen = monitor_info(monitor).rcMonitor;
    SetWindowPos(window, nullptr, screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top,
                 SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
}

// Toggle between the decorated window and borderless full screen; the window placement is restored on leaving.
void switch_mode(HWND window, DisplayState &state, bool restore_maximized = false)
{
    if (state.changing_mode) return;
    state.changing_mode = true;
    const auto style = static_cast<DWORD>(GetWindowLongW(window, GWL_STYLE));
    if (!state.full_screen) {
        auto &placement = state.placement_before_full;
        placement = {};
        placement.length = sizeof placement;
        GetWindowPlacement(window, &placement);
        // Startup enters before ShowWindow so there is no decorated-window flash.
        if (restore_maximized) placement.showCmd = SW_SHOWMAXIMIZED;
        else if (placement.showCmd == SW_HIDE) placement.showCmd = SW_SHOWNORMAL;
        const DWORD borderless = (style & ~static_cast<DWORD>(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE)) | WS_POPUP;
        SetWindowLongW(window, GWL_STYLE, static_cast<LONG>(borderless));
        state.full_screen = true;
        fit_monitor(window, nullptr);
    } else {
        state.full_screen = false;
        const DWORD decorated = (style & ~static_cast<DWORD>(WS_POPUP)) | WS_OVERLAPPEDWINDOW;
        SetWindowLongW(window, GWL_STYLE, static_cast<LONG>(decorated));
        SetWindowPlacement(window, &state.placement_before_full);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    state.changing_mode = false;
    InvalidateRect(window, nullptr, FALSE);
}

} // namespace

void display_show(HWND window, bool maximized, bool start_full)
{
    if (start_full) switch_mode(window, display(), maximized);
    ShowWindow(window, maximized && !start_full ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    display_save(window);
}

void display_toggle_full_screen(HWND window)
{
    switch_mode(window, display());
    display_save(window);
}

void display_monitor_changed(HWND window, const RECT *suggested)
{
    auto &state = display();
    if (state.changing_mode || IsIconic(window)) return;
    if (state.full_screen) {
        state.changing_mode = true;
        fit_monitor(window, suggested);
        state.changing_mode = false;
    } else if (suggested) {
        SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

/* per-monitor DPI awareness (Windows 10 1703+): the picture keeps whole pixels on scaled monitors */
void display_dpi_aware()
{
    using SetContext = BOOL(WINAPI *)(HANDLE);
    constexpr std::intptr_t per_monitor_aware_v2 = -4;   /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */

    const HMODULE user = GetModuleHandleA("user32.dll");
    // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): Win32 procedure and DPI handle
    const SetContext set = user != nullptr ? reinterpret_cast<SetContext>(GetProcAddress(user, "SetProcessDpiAwarenessContext")) : nullptr;
    if (set == nullptr || set(reinterpret_cast<HANDLE>(per_monitor_aware_v2)) == FALSE) {
        SetProcessDPIAware();
    }
    // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
}
