// R1904: one isolated process per ROM, scale and resource mode. No save I/O.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include "common.h"
#include "core/core_api.h"
#include "core/engine.h"
#include "core/nds.h"
#include "core/nds_hw3d.h"
#ifdef BENCH_HD_PACK
#include "core/nds_hd.h"
#endif

void LogInit(const char*) {}
void LogWrite(LogLevel, const char*, ...) {}

namespace {
using Clock = std::chrono::steady_clock;
double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

template<class T> T extension(const char* name)
{
    auto fn = wglGetProcAddress(name);
    const auto addr = reinterpret_cast<intptr_t>(fn);
    if (!fn || addr == -1 || addr == 1 || addr == 2 || addr == 3)
        throw std::runtime_error(std::string("OpenGL lacks ") + name);
    T result;
    static_assert(sizeof(result) == sizeof(fn));
    std::memcpy(&result, &fn, sizeof(fn));
    return result;
}

// Optional Windows offscreen reference only. This is not Android GLES timing.
// Each query covers two RGB565 uploads and draws into a 2560x1440 FBO.
struct Gpu {
    HWND window{};
    HDC dc{};
    HGLRC ctx{};
    GLuint textures[3]{}, fbo{}, query{};
    PFNGLBEGINQUERYPROC begin{};
    PFNGLENDQUERYPROC end{};
    PFNGLGETQUERYOBJECTUI64VPROC result{};

    ~Gpu() {
        if (ctx) { wglMakeCurrent(nullptr, nullptr); wglDeleteContext(ctx); }
        if (dc) ReleaseDC(window, dc);
        if (window) DestroyWindow(window);
    }
    void init(int w, int h) {
        window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
        if (!window || !(dc = GetDC(window))) throw std::runtime_error("no desktop DC");
        PIXELFORMATDESCRIPTOR fmt{};
        fmt.nSize = sizeof(fmt);
        fmt.nVersion = 1;
        fmt.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
        fmt.iPixelType = PFD_TYPE_RGBA;
        fmt.cColorBits = 32;
        const int id = ChoosePixelFormat(dc, &fmt);
        if (!id || !SetPixelFormat(dc, id, &fmt) || !(ctx = wglCreateContext(dc)) || !wglMakeCurrent(dc, ctx))
            throw std::runtime_error("cannot create WGL context");
        const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        if (!renderer || !std::strcmp(renderer, "GDI Generic")) throw std::runtime_error("no hardware OpenGL driver");
        begin = extension<PFNGLBEGINQUERYPROC>("glBeginQuery");
        end = extension<PFNGLENDQUERYPROC>("glEndQuery");
        result = extension<PFNGLGETQUERYOBJECTUI64VPROC>("glGetQueryObjectui64v");
        extension<PFNGLGENQUERIESPROC>("glGenQueries")(1, &query);
        glGenTextures(3, textures);
        for (int i = 0; i < 3; ++i) {
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, i == 2 ? 2560 : w, i == 2 ? 1440 : h,
                         0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, nullptr);
        }
        extension<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers")(1, &fbo);
        extension<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_FRAMEBUFFER, fbo);
        extension<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D")(
            GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[2], 0);
        if (extension<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus")(GL_FRAMEBUFFER)
            != GL_FRAMEBUFFER_COMPLETE || glGetError() != GL_NO_ERROR)
            throw std::runtime_error("offscreen framebuffer is unavailable");
        glEnable(GL_TEXTURE_2D);
        std::printf("renderer %s\n", renderer);
    }
    double render(const uint16_t* const pixels[], int w, int h) {
        begin(GL_TIME_ELAPSED, query);
        glClear(GL_COLOR_BUFFER_BIT);
        for (int i = 0; i < 2; ++i) {
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels[i]);
            glViewport(i * 1280, 240, 1280, 960);
            glBegin(GL_QUADS);
            glTexCoord2f(0, 1); glVertex2f(-1,-1);
            glTexCoord2f(1, 1); glVertex2f( 1,-1);
            glTexCoord2f(1, 0); glVertex2f( 1, 1);
            glTexCoord2f(0, 0); glVertex2f(-1, 1);
            glEnd();
        }
        end(GL_TIME_ELAPSED);
        GLuint64 ns = 0;
        result(query, GL_QUERY_RESULT, &ns);
        if (glGetError() != GL_NO_ERROR || ns == 0) throw std::runtime_error("invalid OpenGL timer result");
        return double(ns) / 1e6;
    }
};

uint64_t hashScreen(uint64_t key, const uint16_t* p, int size) {
    for (int i = 0; i < size; ++i) key = (key ^ p[i]) * 1099511628211ULL;
    return key;
}

// Feed an original triangle into the normal NDS hardware path. The tiny
// historical fan ROM uses the legacy FIFO instead. Timing covers GE through
// VBlank rasterization, then verify that engine A displays it on the sample cartridge.
bool triangle(int scale) {
    const auto ge = [](u32 cmd, u32 value) { nds3d::WriteGe(0x400u + 4u * cmd, value, 4); };
    const auto vertex = [&](int x, int y) {
        ge(0x23, u32(u16(x)) | (u32(u16(y)) << 16));
        ge(0x23, 0);
    };
    const u32 before = nds3d::SwapCount();
    ge(0x29, 0x001F00C0);
    ge(0x20, 0x001F);
    ge(0x40, 0);
    vertex(-3072, -3072);
    vertex(3072, -3072);
    vertex(0, 3072);
    ge(0x41, 0);
    ge(0x50, 0);
    nds3d::OnVBlank(g_nds);
    const int center = 96 * 256 + 128;
    return nds3d::SwapCount() == before + 1 && nds3d::LastTriDrawn() == 1 &&
           nds3d::LastRenderScale() == (scale > 3 ? 3 : scale) &&
           nds3d::FrameAlpha()[center] == 31 && nds3d::FrameColor()[center] == 0xf800 &&
           nds3d::FrameAlpha()[0] == 0;
}

int run(int scale, int warm, int count, bool gpu, bool inject) {
    std::string err;
#ifdef BENCH_HD_PACK
    // This variable is private to the probe, never an implicit gameplay option.
    if (const wchar_t* dir = _wgetenv(L"HMDS_HD_PACK"); dir && *dir) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, dir, -1, nullptr, 0, nullptr, nullptr);
        if (n <= 1) return 2;
        std::string root(n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, dir, -1, root.data(), n, nullptr, nullptr);
        root.pop_back();
        ndshd::ConfigureRoot(root);
    }
#endif
    if (yeng::Load("nds", "bench.nds", err) != 0) {
        std::fprintf(stderr, "ROM load failed: %s\n", err.c_str());
        return 2;
    }
    yeng::SetNdsHdScale(scale);
    const int width = 256 * scale, height = 192 * scale;
    Gpu gl;
    if (gpu) gl.init(width, height);
    int16_t audio[4096];
    const uint16_t* screens[2]{};
    for (int frame = -warm; frame < count; ++frame) {
        if (inject) g_nds.WriteIO(0, 0x04000000u, 0x00010108u, 4);
        const auto start = Clock::now();
        if (inject && !triangle(scale)) {
            std::fprintf(stderr, "hardware probe mismatch: triangles=%u scale=%d swaps=%u\n",
                         unsigned(nds3d::LastTriDrawn()), nds3d::LastRenderScale(), unsigned(nds3d::SwapCount()));
            return 6;
        }
        const auto rasterized = inject ? Clock::now() : start;
        yeng::RunFrames(1);
        const auto simulated = Clock::now();
        for (int i = 0; i < 2; ++i) {
            int w = 0, h = 0;
            screens[i] = yeng::Screen(i, w, h);
            if (!screens[i] || w != width || h != height) return 3;
        }
        const auto composed = Clock::now();
        if (inject && frame >= 0 && screens[NdsIsEngineAOnTop() ? 0 : 1][96 * scale * width + 128 * scale] != 0xf800) {
            std::fprintf(stderr, "triangle absent in composited frame %d\n", frame);
            return 7;
        }
        const double gpuMs = gpu ? gl.render(screens, width, height) : 0;
        const auto finished = Clock::now();
        yeng::PopAudio(audio, 2048);
        if (frame < 0) continue;
        unsigned matched = 0;
#ifdef BENCH_HD_PACK
        matched = static_cast<unsigned>(ndshd::MatchedPixels());
#endif
        std::printf("frame %.6f %.6f %.6f %.6f %u %d %u %.6f\n", ms(simulated - rasterized),
                    ms(composed - simulated), ms(finished - start), gpuMs,
                    matched, nds3d::LastRenderScale(), unsigned(nds3d::LastTriDrawn()), ms(rasterized - start));
    }
    PROCESS_MEMORY_COUNTERS mem{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &mem, sizeof(mem))) return 4;
    uint64_t native = 14695981039346656037ULL, display = native;
    native = hashScreen(native, g_nds.screenTop, 256 * 192);
    native = hashScreen(native, g_nds.screenBot, 256 * 192);
    for (auto p : screens) display = hashScreen(display, p, width * height);
    std::printf("final %llu %016llx %016llx\n", (unsigned long long)mem.PeakWorkingSetSize,
                (unsigned long long)native, (unsigned long long)display);
    yeng::Unload();
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 6) return 1;
    const int scale = std::atoi(argv[1]), warm = std::atoi(argv[2]), count = std::atoi(argv[3]);
    if (scale < 1 || scale > 6 || warm < 0 || count < 1) return 1;
    try {
        return run(scale, warm, count, std::atoi(argv[4]) != 0, std::atoi(argv[5]) != 0);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 5;
    }
}
