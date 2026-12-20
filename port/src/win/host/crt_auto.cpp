// Automatic display profiles for Creator's single-scanned 640x400 framebuffer.
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <iomanip>
#include <locale>
#include <sstream>
#include "crt_auto_sources.hpp"

namespace {
constexpr int columns = 640, rows = 400;
// Non-doubled 400-line output never needs the fake double-scan variant.
enum class Profile : unsigned { sharp, vga1080, vga1440, vga4k, count };
// Chooses by whole multiples of the 400 ST lines: below 2x sharp, 2x VGA 1080p, 3x 1440p, 4x and more 4K.
constexpr Profile select_profile(int height)
{
    if (height >= 4 * rows)
        return Profile::vga4k;
    if (height >= 3 * rows)
        return Profile::vga1440;
    if (height >= 2 * rows)
        return Profile::vga1080;
    return Profile::sharp;
}

struct Context {
    HWND holder = nullptr;
    HDC dib = nullptr;
    HGLRC rc = nullptr;
    GLuint fbo{}, vao{}, vbo{};
    bool initialized{}, available{};
    std::array<GLuint, static_cast<unsigned>(Profile::count)> program{};
    GLuint input{}, output{};
    int output_width{}, output_height{};
    std::vector<unsigned char> original;
#define API_ENTRY(type, name) type name = nullptr
    API_ENTRY(PFNGLCREATESHADERPROC, createShader);
    API_ENTRY(PFNGLSHADERSOURCEPROC, shaderSource);
    API_ENTRY(PFNGLCOMPILESHADERPROC, compileShader);
    API_ENTRY(PFNGLGETSHADERIVPROC, getShaderiv);
    API_ENTRY(PFNGLGETSHADERINFOLOGPROC, getShaderInfoLog);
    API_ENTRY(PFNGLDELETESHADERPROC, deleteShader);
    API_ENTRY(PFNGLCREATEPROGRAMPROC, createProgram);
    API_ENTRY(PFNGLATTACHSHADERPROC, attachShader);
    API_ENTRY(PFNGLLINKPROGRAMPROC, linkProgram);
    API_ENTRY(PFNGLGETPROGRAMIVPROC, getProgramiv);
    API_ENTRY(PFNGLUSEPROGRAMPROC, useProgram);
    API_ENTRY(PFNGLGETUNIFORMLOCATIONPROC, getUniformLocation);
    API_ENTRY(PFNGLUNIFORM1IPROC, uniform1i);
    API_ENTRY(PFNGLUNIFORM1FPROC, uniform1f);
    API_ENTRY(PFNGLUNIFORM2FPROC, uniform2f);
    API_ENTRY(PFNGLGENFRAMEBUFFERSPROC, genFramebuffers);
    API_ENTRY(PFNGLBINDFRAMEBUFFERPROC, bindFramebuffer);
    API_ENTRY(PFNGLFRAMEBUFFERTEXTURE2DPROC, framebufferTexture2D);
    API_ENTRY(PFNGLCHECKFRAMEBUFFERSTATUSPROC, checkFramebufferStatus);
    API_ENTRY(PFNGLGENVERTEXARRAYSPROC, genVertexArrays);
    API_ENTRY(PFNGLBINDVERTEXARRAYPROC, bindVertexArray);
    API_ENTRY(PFNGLGENBUFFERSPROC, genBuffers);
    API_ENTRY(PFNGLBINDBUFFERPROC, bindBuffer);
    API_ENTRY(PFNGLBUFFERDATAPROC, bufferData);
    API_ENTRY(PFNGLENABLEVERTEXATTRIBARRAYPROC, enableVertexAttribArray);
    API_ENTRY(PFNGLVERTEXATTRIBPOINTERPROC, vertexAttribPointer);
#undef API_ENTRY
    ~Context()
    {
        if (rc) {
            if (wglGetCurrentContext() == rc)
                wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(rc);
        }
        if (dib)
            ReleaseDC(holder, dib);
        if (holder)
            DestroyWindow(holder);
    }
    template <class T> bool bind(T &address, const char *name)
    {
        const auto proc = wglGetProcAddress(name);
        // Some drivers return 1, 2, 3 or -1 instead of null for a missing function.
        if (!proc || reinterpret_cast<uintptr_t>(proc) <= 3 || reinterpret_cast<intptr_t>(proc) == -1)
            return false;
        static_assert(sizeof(proc) == sizeof(address));
        std::memcpy(&address, &proc, sizeof(proc));
        return true;
    }
    // Read GLSL defaults first and then apply the upstream [parameters] overrides.
    bool parameters(GLuint pipeline, const char *source, bool preset)
    {
        std::istringstream lines(source);
        std::string line;
        while (std::getline(lines, line)) {
            std::istringstream fields(line);
            fields.imbue(std::locale::classic());
            std::string key, label;
            if (!(fields >> key))
                continue;
            if (preset) {
                if (key == "[parameters]" || key.front() == ';' || key.front() == '#')
                    continue;
                char equals{};
                if (!(fields >> equals) || equals != '=')
                    return false;
            } else {
                if (key != "#pragma" || !(fields >> key) || key != "parameter")
                    continue;
                if (!(fields >> key >> std::quoted(label)))
                    return false;
            }
            float value{};
            if (!(fields >> value))
                return false;
            uniform1f(getUniformLocation(pipeline, key.c_str()), value);
        }
        return true;
    }
    // Compiles one shader file as both stages (VERTEX / FRAGMENT defined) and applies its parameters.
    bool build(Profile profile, const char *body, const char *preset = nullptr)
    {
        GLuint pipeline = createProgram();
        for (const auto kind : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
            // Skip the file's own first line (#version) so the stage #define can follow a single #version.
            const char *cut = std::strchr(body, '\n');
            if (!cut)
                return false;
            const char *source[] = {"#version 330 core\n",
                                    kind == GL_VERTEX_SHADER ? "#define VERTEX 1\n" : "#define FRAGMENT 1\n",
                                    cut + 1};
            const GLuint unit = createShader(kind);
            shaderSource(unit, 3, source, nullptr);
            compileShader(unit);
            GLint compiled{};
            getShaderiv(unit, GL_COMPILE_STATUS, &compiled);
            if (!compiled) {
                char reason[1024]{};
                getShaderInfoLog(unit, sizeof reason, nullptr, reason);
                OutputDebugStringA(reason);
                return false;
            }
            attachShader(pipeline, unit);
            deleteShader(unit);
        }
        linkProgram(pipeline);
        GLint linked{};
        getProgramiv(pipeline, GL_LINK_STATUS, &linked);
        if (!linked)
            return false;
        program[static_cast<unsigned>(profile)] = pipeline;
        useProgram(pipeline);
        uniform1i(getUniformLocation(pipeline, "INPUT_TEXTURE_0"), 0);
        uniform2f(getUniformLocation(pipeline, "INPUT_SIZE_0"), columns, rows);
        // FBO includes only the picture. GDI adds the letterbox bars later.
        uniform2f(getUniformLocation(pipeline, "OUTPUT_START_OFFSET"), 0, 0);
        return parameters(pipeline, body, false) && (!preset || parameters(pipeline, preset, true));
    }
    // Creates a hidden 1x1 window only to own the OpenGL context, loads the GL 3.3 entry points,
    // and builds all four profiles. Any failure leaves the software filter in display.c in use.
    bool init()
    {
        WNDCLASSW type{};
        type.hInstance = GetModuleHandleW(nullptr);
        type.style = CS_OWNDC;
        type.lpszClassName = L"CreatorCrtAutoOffscreen";
        type.lpfnWndProc = DefWindowProcW;
        if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
        holder = CreateWindowExW(WS_EX_TOOLWINDOW, type.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                 type.hInstance, nullptr);
        if (!holder || !(dib = GetDC(holder)))
            return false;
        PIXELFORMATDESCRIPTOR descriptor{};
        descriptor.nSize = sizeof descriptor;
        descriptor.nVersion = 1;
        descriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
        descriptor.iPixelType = PFD_TYPE_RGBA;
        descriptor.cColorBits = 32;
        const int chosen = ChoosePixelFormat(dib, &descriptor);
        if (!chosen || !SetPixelFormat(dib, chosen, &descriptor))
            return false;
        rc = wglCreateContext(dib);
        if (!rc || !wglMakeCurrent(dib, rc))
            return false;
#define LOAD(name, field)                                                                                            \
    if (!bind(field, "gl" #name))                                                                                    \
    return false
        LOAD(CreateShader, createShader);
        LOAD(ShaderSource, shaderSource);
        LOAD(CompileShader, compileShader);
        LOAD(GetShaderiv, getShaderiv);
        LOAD(GetShaderInfoLog, getShaderInfoLog);
        LOAD(DeleteShader, deleteShader);
        LOAD(CreateProgram, createProgram);
        LOAD(AttachShader, attachShader);
        LOAD(LinkProgram, linkProgram);
        LOAD(GetProgramiv, getProgramiv);
        LOAD(UseProgram, useProgram);
        LOAD(GetUniformLocation, getUniformLocation);
        LOAD(Uniform1i, uniform1i);
        LOAD(Uniform1f, uniform1f);
        LOAD(Uniform2f, uniform2f);
        LOAD(GenFramebuffers, genFramebuffers);
        LOAD(BindFramebuffer, bindFramebuffer);
        LOAD(FramebufferTexture2D, framebufferTexture2D);
        LOAD(CheckFramebufferStatus, checkFramebufferStatus);
        LOAD(GenVertexArrays, genVertexArrays);
        LOAD(BindVertexArray, bindVertexArray);
        LOAD(GenBuffers, genBuffers);
        LOAD(BindBuffer, bindBuffer);
        LOAD(BufferData, bufferData);
        LOAD(EnableVertexAttribArray, enableVertexAttribArray);
        LOAD(VertexAttribPointer, vertexAttribPointer);
#undef LOAD
        constexpr GLfloat quad[]{-1, -1, 1, -1, -1, 1, 1, 1};
        genVertexArrays(1, &vao);
        bindVertexArray(vao);
        genBuffers(1, &vbo);
        bindBuffer(GL_ARRAY_BUFFER, vbo);
        bufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
        enableVertexAttribArray(0);
        vertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        genFramebuffers(1, &fbo);
        bindFramebuffer(GL_FRAMEBUFFER, fbo);
        glGenTextures(1, &input);
        glGenTextures(1, &output);
        allocate(input, columns, rows);
        original.resize(columns * rows * 4);
        return build(Profile::sharp, sharp_glsl) && build(Profile::vga1080, vga_1080p_glsl) &&
               build(Profile::vga1440, crt_hyllian_glsl, vga_1440p_preset) &&
               build(Profile::vga4k, crt_hyllian_glsl, vga_4k_preset) && glGetError() == GL_NO_ERROR;
    }
    void allocate(GLuint texture, int width, int height)
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    bool render(std::vector<std::uint32_t> &pixels, int width, int height, const unsigned char *screen, bool invert)
    {
        if (!initialized) {
            initialized = true;
            available = init();
        }
        if (!available || (wglGetCurrentContext() != rc && !wglMakeCurrent(dib, rc)))
            return false;
        if (width != output_width || height != output_height) {
            allocate(output, width, height);
            framebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, output, 0);
            if (checkFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE || glGetError() != GL_NO_ERROR) {
                output_width = output_height = 0;
                return false;
            }
            output_width = width;
            output_height = height;
        }
        // A DIB starts at the top here, whereas OpenGL's texture origin is the lower left.
        for (int y = 0; y < rows; y++) {
            auto *out = original.data() + (rows - 1 - y) * columns * 4;
            for (int x = 0; x < columns; x++) {
                const bool ink = (screen[y * 80 + x / 8] & (128 >> (x % 8))) != 0;   // 80 bytes per ST line
                const unsigned char value = ink != invert ? 0 : 255;
                *out++ = value;
                *out++ = value;
                *out++ = value;
                *out++ = 255;
            }
        }
        glBindTexture(GL_TEXTURE_2D, input);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, columns, rows, GL_RGBA, GL_UNSIGNED_BYTE, original.data());
        const auto shader = program[static_cast<unsigned>(select_profile(height))];
        useProgram(shader);
        glViewport(0, 0, width, height);
        uniform2f(getUniformLocation(shader, "OUTPUT_SIZE"), static_cast<float>(width), static_cast<float>(height));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        pixels.resize(static_cast<size_t>(width) * height);
        glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());
        return glGetError() == GL_NO_ERROR;
    }
};
} // namespace

bool crt_auto_render(std::vector<std::uint32_t> &pixels, int width, int height, const unsigned char *screen,
                     bool invert)
{
    static thread_local Context gpu;
    return gpu.render(pixels, width, height, screen, invert);
}
