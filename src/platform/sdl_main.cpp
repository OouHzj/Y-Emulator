// ============================================================================
// sdl_main.cpp -- Cross-platform SDL2 desktop frontend (Linux / macOS / Windows)
//
// Features (when compiled with SDL2 development headers):
//   - 48 kHz stereo audio via AudioDsp + lock-free AudioRing SDL callback
//   - Single-screen & NDS dual-screen rendering (vertical / horizontal toggle)
//   - Aspect-ratio-preserving scaling, nearest/linear filter, fullscreen toggle
//   - Mouse-to-NDS-touchscreen mapping, software mic blow & lid toggle
//   - NDS HD 2.0 external pack loading & live 1x-6x scale cycling
//   - .zip / .7z / .cso / .chd / .m3u container auto-resolution
//   - Automatic battery SRAM load, periodic flush & atomic exit flush
//   - Save states (slots 1-5, atomic writes), rewind, fast-forward & screenshots
//   - Plug-and-play SDL2 GameController hotplug support
//
// Graceful fallback when SDL2 headers are absent so CMake/CI builds never fail.
// ============================================================================
#include "core/android_bridge.h"
#include "core/audio_dsp.h"
#include "core/core_api.h"
#include "core/engine.h"
#include "core/nds_hd.h"
#include "common.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#if __has_include(<SDL2/SDL.h>)
#define YCORE_HAVE_SDL2 1
#include "core/psx_gpu.h"
#include "core/retro_hd.h"
#include "core/retro_hd_pack.h"
#include "core/library.h"
#include <SDL2/SDL.h>
#elif __has_include(<SDL.h>)
#define YCORE_HAVE_SDL2 1
#include "core/psx_gpu.h"
#include "core/retro_hd.h"
#include "core/retro_hd_pack.h"
#include "core/library.h"
#include <SDL.h>
#endif

void LogInit(const char* path) { (void)path; }

void LogWrite(LogLevel lv, const char* fmt, ...)
{
    static const char* kTag[] = { "[DBG] ", "[INF] ", "[WRN] ", "[ERR] " };
    const int idx = (int)lv;
    if (idx < 1) return;
    std::fputs(kTag[(idx >= 0 && idx <= 3) ? idx : 1], stderr);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

#ifdef YCORE_HAVE_SDL2
namespace {

struct AudioCtx {
    yaudio::AudioRing ring{ 16384u };
    yaudio::AudioDsp dsp;
    std::atomic<bool> paused{ false };
};

void SDLCALL SdlAudioCallback(void* userdata, Uint8* stream, int len)
{
    auto* ctx = static_cast<AudioCtx*>(userdata);
    auto* out = reinterpret_cast<int16_t*>(stream);
    const uint32_t pairs = (uint32_t)(len / (int)(sizeof(int16_t) * 2));
    if (!ctx || ctx->paused.load(std::memory_order_relaxed)) {
        std::memset(stream, 0, (size_t)len);
        return;
    }
    ctx->dsp.PullForOutput(ctx->ring, out, pairs);
}

std::string StemWithExt(const std::string& path, const std::string& newExt)
{
    const size_t dot = path.find_last_of('.');
    const size_t sep = path.find_last_of("/\\");
    if (dot == std::string::npos || (sep != std::string::npos && dot < sep))
        return path + newExt;
    return path.substr(0, dot) + newExt;
}

bool SaveBmpRgb565(const std::string& path, const uint16_t* fb, int w, int h)
{
    if (!fb || w <= 0 || h <= 0) return false;
    const int rowBytes = w * 4;
    const int imgSize = rowBytes * h;
    const int fileSize = 54 + imgSize;
    std::vector<uint8_t> out((size_t)fileSize, 0);
    out[0] = 'B'; out[1] = 'M';
    auto put32 = [&](int at, uint32_t v) {
        out[(size_t)at] = (uint8_t)v;
        out[(size_t)at + 1] = (uint8_t)(v >> 8);
        out[(size_t)at + 2] = (uint8_t)(v >> 16);
        out[(size_t)at + 3] = (uint8_t)(v >> 24);
    };
    put32(2, (uint32_t)fileSize);
    put32(10, 54u);
    put32(14, 40u);
    put32(18, (uint32_t)w);
    put32(22, (uint32_t)(-h));
    out[26] = 1; out[28] = 32;
    put32(34, (uint32_t)imgSize);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint16_t c = fb[(size_t)y * (size_t)w + (size_t)x];
            const int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
            const size_t o = 54u + (size_t)y * (size_t)rowBytes + (size_t)x * 4u;
            out[o + 0] = (uint8_t)(b * 255 / 31);
            out[o + 1] = (uint8_t)(g * 255 / 63);
            out[o + 2] = (uint8_t)(r * 255 / 31);
            out[o + 3] = 255;
        }
    }
    return yandroid::AtomicWriteFile(path, out.data(), out.size());
}

uint32_t MapKeyboardKey(SDL_Keycode k)
{
    switch (k) {
    case SDLK_x: return KEY_A;
    case SDLK_z: return KEY_B;
    case SDLK_s: return KEY_X;
    case SDLK_a: return KEY_Y;
    case SDLK_q: return KEY_L;
    case SDLK_e: return KEY_R;
    case SDLK_RETURN: return KEY_START;
    case SDLK_RSHIFT: return KEY_SELECT;
    case SDLK_UP: case SDLK_w: return KEY_UP;
    case SDLK_DOWN: return KEY_DOWN;
    case SDLK_LEFT: return KEY_LEFT;
    case SDLK_RIGHT: case SDLK_d: return KEY_RIGHT;
    default: return 0;
    }
}

uint32_t ReadGamepadKeys(SDL_GameController* pad, bool& outFastFwd, bool& outRewind)
{
    outFastFwd = false;
    outRewind = false;
    if (!pad || !SDL_GameControllerGetAttached(pad)) return 0;
    uint32_t m = 0;
    auto btn = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad, b) != 0; };
    if (btn(SDL_CONTROLLER_BUTTON_B)) m |= KEY_A;
    if (btn(SDL_CONTROLLER_BUTTON_A)) m |= KEY_B;
    if (btn(SDL_CONTROLLER_BUTTON_Y)) m |= KEY_X;
    if (btn(SDL_CONTROLLER_BUTTON_X)) m |= KEY_Y;
    if (btn(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) m |= KEY_L;
    if (btn(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) m |= KEY_R;
    if (btn(SDL_CONTROLLER_BUTTON_START)) m |= KEY_START;
    if (btn(SDL_CONTROLLER_BUTTON_BACK)) m |= KEY_SELECT;
    if (btn(SDL_CONTROLLER_BUTTON_DPAD_UP)) m |= KEY_UP;
    if (btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) m |= KEY_DOWN;
    if (btn(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) m |= KEY_LEFT;
    if (btn(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) m |= KEY_RIGHT;

    const Sint16 lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    const Sint16 ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    constexpr Sint16 kDead = 12000;
    if (lx < -kDead) m |= KEY_LEFT;
    if (lx >  kDead) m |= KEY_RIGHT;
    if (ly < -kDead) m |= KEY_UP;
    if (ly >  kDead) m |= KEY_DOWN;

    outFastFwd = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
    outRewind  = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT)  > 16000;
    return m;
}

struct ScreenTex {
    SDL_Texture* tex = nullptr;
    int w = 0;
    int h = 0;
    bool linear = false;
    std::vector<uint16_t> scratch;

    void Destroy()
    {
        if (tex) { SDL_DestroyTexture(tex); tex = nullptr; }
        w = h = 0;
    }

    bool Update(SDL_Renderer* ren, const uint16_t* fb, int nw, int nh, bool wantLinear, int upscale = 1)
    {
        if (!ren || !fb || nw <= 0 || nh <= 0) return false;
        int effScale = 1;
        if (upscale > 1) {
            effScale = (nw > 400 && upscale > 2) ? 2 : std::clamp(upscale, 1, 4);
        }
        const int tw = nw * effScale;
        const int th = nh * effScale;
        if (!tex || w != tw || h != th || linear != wantLinear) {
            Destroy();
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, wantLinear ? "1" : "0");
            tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, tw, th);
            if (!tex) return false;
            w = tw; h = th; linear = wantLinear;
        }
        void* pixels = nullptr;
        int pitch = 0;
        if (SDL_LockTexture(tex, nullptr, &pixels, &pitch) != 0 || !pixels) return false;
        const int rowBytes = tw * (int)sizeof(uint16_t);
        if (effScale <= 1) {
            if (pitch == rowBytes) {
                std::memcpy(pixels, fb, (size_t)rowBytes * (size_t)th);
            } else {
                auto* dstBytes = static_cast<uint8_t*>(pixels);
                for (int y = 0; y < th; ++y) {
                    std::memcpy(dstBytes + (size_t)y * (size_t)pitch,
                                fb + (size_t)y * (size_t)tw, (size_t)rowBytes);
                }
            }
        } else if (pitch == rowBytes) {
            const char* cn = yeng::CoreName();
            if (!retrohd::ApplyTiledFrame(cn, fb, nw, nh, effScale, static_cast<uint16_t*>(pixels))) {
                yhd::Upscale565(fb, nw, nh, effScale, static_cast<uint16_t*>(pixels));
            }
        } else {
            scratch.resize((size_t)tw * (size_t)th);
            const char* cn = yeng::CoreName();
            if (!retrohd::ApplyTiledFrame(cn, fb, nw, nh, effScale, scratch.data())) {
                yhd::Upscale565(fb, nw, nh, effScale, scratch.data());
            }
            auto* dstBytes = static_cast<uint8_t*>(pixels);
            for (int y = 0; y < th; ++y) {
                std::memcpy(dstBytes + (size_t)y * (size_t)pitch,
                            scratch.data() + (size_t)y * (size_t)tw, (size_t)rowBytes);
            }
        }
        SDL_UnlockTexture(tex);
        return true;
    }
};

void ComputeDualRects(int winW, int winH, int w0, int h0, bool hasS1, int w1, int h1,
                      bool sideBySide, bool integerScale, SDL_Rect& r0, SDL_Rect& r1)
{
    r0 = { 0, 0, 0, 0 };
    r1 = { 0, 0, 0, 0 };
    if (winW <= 0 || winH <= 0 || w0 <= 0 || h0 <= 0) return;

    if (!hasS1 || w1 <= 0 || h1 <= 0) {
        if (integerScale) {
            const int k = std::min(winW / w0, winH / h0);
            if (k >= 1) {
                const int dw = w0 * k;
                const int dh = h0 * k;
                r0 = { (winW - dw) / 2, (winH - dh) / 2, dw, dh };
                return;
            }
        }
        const double s = std::min((double)winW / (double)w0, (double)winH / (double)h0);
        const int dw = std::max(1, (int)(w0 * s));
        const int dh = std::max(1, (int)(h0 * s));
        r0 = { (winW - dw) / 2, (winH - dh) / 2, dw, dh };
        return;
    }

    if (sideBySide) {
        const int totalWi = w0 + w1;
        const int maxHi = std::max(h0, h1);
        if (integerScale) {
            const int k = std::min(winW / totalWi, winH / maxHi);
            if (k >= 1) {
                const int dw0 = w0 * k, dh0 = h0 * k;
                const int dw1 = w1 * k, dh1 = h1 * k;
                const int ox = (winW - (dw0 + dw1)) / 2;
                r0 = { ox, (winH - dh0) / 2, dw0, dh0 };
                r1 = { ox + dw0, (winH - dh1) / 2, dw1, dh1 };
                return;
            }
        }
        const double s = std::min((double)winW / (double)totalWi, (double)winH / (double)maxHi);
        const int dw0 = std::max(1, (int)(w0 * s));
        const int dh0 = std::max(1, (int)(h0 * s));
        const int dw1 = std::max(1, (int)(w1 * s));
        const int dh1 = std::max(1, (int)(h1 * s));
        const int ox = (winW - (dw0 + dw1)) / 2;
        r0 = { ox, (winH - dh0) / 2, dw0, dh0 };
        r1 = { ox + dw0, (winH - dh1) / 2, dw1, dh1 };
    } else {
        const int maxWi = std::max(w0, w1);
        const int totalHi = h0 + h1;
        if (integerScale) {
            const int k = std::min(winW / maxWi, winH / totalHi);
            if (k >= 1) {
                const int dw0 = w0 * k, dh0 = h0 * k;
                const int dw1 = w1 * k, dh1 = h1 * k;
                const int oy = (winH - (dh0 + dh1)) / 2;
                r0 = { (winW - dw0) / 2, oy, dw0, dh0 };
                r1 = { (winW - dw1) / 2, oy + dh0, dw1, dh1 };
                return;
            }
        }
        const double s = std::min((double)winW / (double)maxWi, (double)winH / (double)totalHi);
        const int dw0 = std::max(1, (int)(w0 * s));
        const int dh0 = std::max(1, (int)(h0 * s));
        const int dw1 = std::max(1, (int)(w1 * s));
        const int dh1 = std::max(1, (int)(h1 * s));
        const int oy = (winH - (dh0 + dh1)) / 2;
        r0 = { (winW - dw0) / 2, oy, dw0, dh0 };
        r1 = { (winW - dw1) / 2, oy + dh0, dw1, dh1 };
    }
}

void PrintUsage()
{
    std::printf(
        "ycore-sdl -- Cross-platform SDL2 desktop frontend for Y-Emulator\n"
        "Usage:\n"
        "  ycore-sdl [--core <id>] [--rom] <file(.nds/.gba/.gb/.nes/.sfc/.md/.zip/.7z/...)>\n"
        "            [--hd-scale <1..6>] [--hd-dir <dir>] [--layout vertical|horizontal]\n"
        "            [--retro-hd <1..4>] [--retro-pack <file.yhdp>] [--lcd-color] [--integer-scale]\n"
        "            [--psx-scale <1|2>] [--psx-aa] [--vb-palette <0|1|2>] [--fullscreen] [--no-audio]\n"
        "\nHotkeys:\n"
        "  Arrows/W/D: D-Pad   X/Z/S/A: A/B/X/Y   Q/E: L/R   Enter/RShift: Start/Select\n"
        "  Mouse on NDS bottom screen: Touch   F2: Dual layout   F3: Retro HD / NDS HD\n"
        "  F4: LCD color (Shift+F4: Filter)    F5/F7: Save/Load state   1-5: Slot\n"
        "  F8: Integer scale   F10: PS1 2x 3D  Backspace: Rewind   Tab: Fast-forward\n"
        "  Space: Pause   M: Mute   F6: NDS Mic (hold) / VB 3D Palette   F9: NDS Lid\n"
        "  F11/Alt+Enter: Fullscreen   F12: Screenshot   Ctrl+R: Reset   Esc: Quit\n");
}

}  // namespace

int main(int argc, char** argv)
{
    std::string romArg;
    std::string coreArg;
    std::string hdDir = "nds-hd";
    std::string retroPackPath;
    int hdScale = 1;
    int retroHd = 1;
    int psxScale = 1;
    int vbPalette = 0;
    bool lcdColor = false;
    bool integerScale = false;
    bool psxAa = false;
    bool sideBySide = false;
    bool fullscreen = false;
    bool noAudio = false;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-h" || a == "--help") { PrintUsage(); return 0; }
        if (a == "--rom" && i + 1 < argc) { romArg = argv[++i]; continue; }
        if (a == "--core" && i + 1 < argc) { coreArg = argv[++i]; continue; }
        if (a == "--hd-dir" && i + 1 < argc) { hdDir = argv[++i]; continue; }
        if (a == "--hd-scale" && i + 1 < argc) { hdScale = std::atoi(argv[++i]); continue; }
        if (a == "--retro-hd" && i + 1 < argc) { retroHd = std::clamp(std::atoi(argv[++i]), 1, 4); continue; }
        if (a == "--retro-pack" && i + 1 < argc) { retroPackPath = argv[++i]; continue; }
        if (a == "--lcd-color") { lcdColor = true; continue; }
        if (a == "--integer-scale") { integerScale = true; continue; }
        if (a == "--psx-scale" && i + 1 < argc) { psxScale = (std::atoi(argv[++i]) == 2) ? 2 : 1; continue; }
        if (a == "--psx-aa") { psxAa = true; continue; }
        if (a == "--vb-palette" && i + 1 < argc) { vbPalette = std::clamp(std::atoi(argv[++i]), 0, 2); continue; }
        if (a == "--layout" && i + 1 < argc) { sideBySide = (std::string(argv[++i]) == "horizontal"); continue; }
        if (a == "--fullscreen") { fullscreen = true; continue; }
        if (a == "--no-audio") { noAudio = true; continue; }
        if (romArg.empty()) romArg = a;
    }
    if (romArg.empty()) { PrintUsage(); return 2; }

    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string cacheDir = (fs::temp_directory_path(ec) / "ycore_sdl_cache").string();
    std::string resolvedRom, detectedCore, resolveErr;
    if (!yandroid::ResolveRomPath(romArg, cacheDir, resolvedRom, detectedCore, resolveErr)) {
        std::fprintf(stderr, "Failed to resolve ROM '%s': %s\n", romArg.c_str(), resolveErr.c_str());
        return 3;
    }
    const std::string core = coreArg.empty() ? detectedCore : coreArg;
    std::string err;
    if (yeng::Load(core, resolvedRom, err) != 0) {
        std::fprintf(stderr, "Failed to load (%s) '%s': %s\n", core.c_str(), resolvedRom.c_str(), err.c_str());
        return 4;
    }

    const std::string savPath = StemWithExt(romArg, ".sav");
    if (yeng::HasBattery()) {
        yeng::LoadBatteryFile(savPath);
    }

    const bool isNds = (std::string(yeng::CoreName()) == "nds");
    const bool isPsx = (std::string(yeng::CoreName()) == "psx");
    if (isNds) {
        ndshd::ConfigureRoot(hdDir);
        const int loadedTiles = ndshd::LoadPack(hdDir);
        if (loadedTiles > 0 && hdScale <= 1) hdScale = 3;
        if (hdScale > 1) yeng::SetNdsHdScale(hdScale);
    }
    if (lcdColor) {
        yeng::SetGbaColorCorrection(true);
        yeng::SetGbColorCorrection(true);
    }
    if (psxScale == 2) {
        yeng::SetPsxGpuScale(2);
    }
    if (psxAa) {
        g_gpu.aaOn = true;
    }
    if (vbPalette != 0) {
        yeng::SetVbPaletteMode(vbPalette);
    }
    if (!retroPackPath.empty()) {
        const int nTiles = yeng::LoadRetroHdPack(core, retroPackPath);
        if (nTiles > 0 && retroHd <= 1) retroHd = std::clamp(retrohd::PackScale(core.c_str()), 2, 4);
    }

    // Enable ring-buffer rewind (~9 seconds at 60 fps, 64 MiB max).
    yeng::RewindConfigure(true, 90, 64 * 1024 * 1024, 6);

    int w0 = 0, h0 = 0, w1 = 0, h1 = 0;
    const uint16_t* fb0 = yeng::Screen(0, w0, h0);
    if (!fb0 || w0 <= 0 || h0 <= 0) {
        std::fprintf(stderr, "Core '%s' reported no framebuffer.\n", core.c_str());
        yeng::Unload();
        return 5;
    }
    const bool hasS1 = (yeng::ScreenCount() >= 2 && yeng::Screen(1, w1, h1) != nullptr);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        yeng::Unload();
        return 6;
    }

    const int initW = hasS1 ? (sideBySide ? (w0 + w1) * 2 : std::max(w0, w1) * 2) : (h0 <= 240 ? w0 * 3 : w0);
    const int initH = hasS1 ? (sideBySide ? std::max(h0, h1) * 2 : (h0 + h1) * 2) : (h0 <= 240 ? h0 * 3 : h0);
    SDL_Window* win = SDL_CreateWindow("Y-Emulator", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       std::min(initW, 1440), std::min(initH, 960),
                                       SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (!win || !ren) {
        std::fprintf(stderr, "SDL window/renderer creation failed: %s\n", SDL_GetError());
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_Quit();
        yeng::Unload();
        return 7;
    }

    AudioCtx audio;
    SDL_AudioDeviceID audioDev = 0;
    bool muted = noAudio;
    if (!noAudio) {
        const int coreRate = yeng::SampleRate() > 0 ? yeng::SampleRate() : 48000;
        audio.dsp.Configure(coreRate, 48000);
        audio.dsp.SetGain(0.85f, false);
        SDL_AudioSpec want{};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 1024;
        want.callback = SdlAudioCallback;
        want.userdata = &audio;
        audioDev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        if (audioDev != 0) SDL_PauseAudioDevice(audioDev, 0);
    }

    SDL_GameController* pads[2] = { nullptr, nullptr };
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) continue;
        if (!pads[0]) pads[0] = SDL_GameControllerOpen(i);
        else if (!pads[1]) { pads[1] = SDL_GameControllerOpen(i); break; }
    }

    ScreenTex tex[2];
    SDL_Rect rect0{}, rect1{};
    std::vector<int16_t> pcmBuf(4096 * 2);
    bool running = true;
    bool paused = false;
    bool linearFilter = false;
    bool fastFwdKey = false;
    bool rewindKey = false;
    bool micHeld = false;
    bool lidClosed = false;
    bool mouseDown = false;
    int mouseX = 0, mouseY = 0;
    int slot = 1;
    int shotIdx = 1;
    uint32_t kbKeys = 0;
    uint64_t frameCount = 0;
    uint64_t fpsFrames = 0;
    double fpsShown = 60.0;
    uint64_t lastFpsTick = SDL_GetPerformanceCounter();
    const uint64_t perfFreqInt = SDL_GetPerformanceFrequency();
    const double perfFreq = (perfFreqInt > 0) ? (double)perfFreqInt : 1000.0;
    const uint64_t targetFrameTicks = (uint64_t)(perfFreq / 60.0 + 0.5);
    uint64_t nextFrameTick = SDL_GetPerformanceCounter();
    std::string toast;
    uint64_t toastUntilTick = 0;

    auto setToast = [&](const std::string& msg) {
        toast = msg;
        toastUntilTick = SDL_GetPerformanceCounter() + (uint64_t)(perfFreq * 2.0);
    };

    auto statePathForSlot = [&](int s) {
        return StemWithExt(romArg, ".slot" + std::to_string(s) + ".state");
    };

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT:
                running = false;
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (SDL_IsGameController(e.cdevice.which)) {
                    if (!pads[0]) { pads[0] = SDL_GameControllerOpen(e.cdevice.which); if (pads[0]) setToast("P1 Gamepad Connected"); }
                    else if (!pads[1]) { pads[1] = SDL_GameControllerOpen(e.cdevice.which); if (pads[1]) setToast("P2 Gamepad Connected"); }
                }
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                for (int pi = 0; pi < 2; ++pi) {
                    if (pads[pi] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[pi])) == e.cdevice.which) {
                        SDL_GameControllerClose(pads[pi]);
                        pads[pi] = nullptr;
                        setToast(pi == 0 ? "P1 Gamepad Removed" : "P2 Gamepad Removed");
                    }
                }
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.button == SDL_BUTTON_LEFT) { mouseDown = true; mouseX = e.button.x; mouseY = e.button.y; }
                break;
            case SDL_MOUSEBUTTONUP:
                if (e.button.button == SDL_BUTTON_LEFT) { mouseDown = false; }
                break;
            case SDL_MOUSEMOTION:
                mouseX = e.motion.x; mouseY = e.motion.y;
                break;
            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                const bool down = (e.type == SDL_KEYDOWN);
                const SDL_Keycode sym = e.key.keysym.sym;
                const uint32_t bit = MapKeyboardKey(sym);
                if (bit) {
                    if (down) kbKeys |= bit; else kbKeys &= ~bit;
                }
                if (sym == SDLK_TAB) fastFwdKey = down;
                if (sym == SDLK_BACKSPACE) rewindKey = down;
                if (sym == SDLK_F6 && isNds) {
                    micHeld = down;
                    yeng::SetNdsMicBlow(micHeld);
                }
                if (!down || e.key.repeat) break;

                if (sym == SDLK_ESCAPE) { running = false; break; }
                if (sym == SDLK_SPACE) {
                    paused = !paused;
                    audio.paused.store(paused, std::memory_order_relaxed);
                    setToast(paused ? "Paused" : "Resumed");
                } else if (sym == SDLK_m) {
                    muted = !muted;
                    audio.dsp.SetGain(0.85f, muted);
                    setToast(muted ? "Muted" : "Unmuted");
                } else if (sym == SDLK_F2 && hasS1) {
                    sideBySide = !sideBySide;
                    setToast(sideBySide ? "Layout: Horizontal" : "Layout: Vertical");
                } else if (sym == SDLK_F3) {
                    if (isNds) {
                        static const int kScales[] = { 1, 2, 3, 4, 6 };
                        int cur = yeng::GetNdsHdScale();
                        int next = 1;
                        for (int k = 0; k < 5; ++k) if (kScales[k] == cur) { next = kScales[(k + 1) % 5]; break; }
                        yeng::SetNdsHdScale(next);
                        setToast("NDS HD: " + std::to_string(next) + "x");
                    } else {
                        retroHd = (retroHd % 4) + 1;
                        setToast("Retro HD: " + std::to_string(retroHd) + "x");
                    }
                } else if (sym == SDLK_F4) {
                    if (e.key.keysym.mod & KMOD_SHIFT) {
                        linearFilter = !linearFilter;
                        setToast(linearFilter ? "Filter: Linear" : "Filter: Nearest");
                    } else {
                        lcdColor = !lcdColor;
                        yeng::SetGbaColorCorrection(lcdColor);
                        yeng::SetGbColorCorrection(lcdColor);
                        setToast(lcdColor ? "LCD Color: ON" : "LCD Color: OFF");
                    }
                } else if (sym == SDLK_F8) {
                    integerScale = !integerScale;
                    setToast(integerScale ? "Scale: Integer" : "Scale: Aspect Fit");
                } else if (sym == SDLK_F10) {
                    const int nextScale = (yeng::GetPsxGpuScale() == 2) ? 1 : 2;
                    yeng::SetPsxGpuScale(nextScale);
                    setToast(nextScale == 2 ? "PS1 3D: 2x (640x480)" : "PS1 3D: 1x (320x240)");
                } else if (sym == SDLK_F5) {
                    std::string blob;
                    if (yeng::SaveState(blob) && yandroid::AtomicWriteFile(
                            statePathForSlot(slot), reinterpret_cast<const uint8_t*>(blob.data()), blob.size())) {
                        setToast("Saved Slot " + std::to_string(slot));
                    } else {
                        setToast("Save Failed");
                    }
                } else if (sym == SDLK_F7) {
                    std::vector<uint8_t> raw;
                    if (yandroid::ReadBinaryFile(statePathForSlot(slot), raw, 32u * 1024u * 1024u) &&
                        yeng::LoadState(std::string(reinterpret_cast<const char*>(raw.data()), raw.size()))) {
                        setToast("Loaded Slot " + std::to_string(slot));
                    } else {
                        setToast("Load Failed");
                    }
                } else if (sym == SDLK_F6 && !isNds) {
                    const int nextPal = (yeng::GetVbPaletteMode() + 1) % 3;
                    yeng::SetVbPaletteMode(nextPal);
                    static const char* kVbLbl[3] = { "VB: Red-Black", "VB: Red-Cyan 3D", "VB: Grayscale" };
                    setToast(kVbLbl[nextPal]);
                } else if (sym == SDLK_F9 && isNds) {
                    lidClosed = !lidClosed;
                    yeng::SetNdsLidClosed(lidClosed);
                    setToast(lidClosed ? "NDS Lid Closed" : "NDS Lid Open");
                } else if (sym == SDLK_F11 || (sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT))) {
                    fullscreen = !fullscreen;
                    SDL_SetWindowFullscreen(win, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                } else if (sym == SDLK_F12) {
                    int sw = 0, sh = 0;
                    const uint16_t* sfb = yeng::Screen(0, sw, sh);
                    const std::string sp = "ycore-shot-" + std::to_string(shotIdx++) + ".bmp";
                    setToast(SaveBmpRgb565(sp, sfb, sw, sh) ? ("Shot: " + sp) : "Shot Failed");
                } else if (sym == SDLK_r && (e.key.keysym.mod & KMOD_CTRL)) {
                    yeng::Reset();
                    setToast("Reset");
                } else if (sym >= SDLK_1 && sym <= SDLK_5) {
                    slot = (int)(sym - SDLK_0);
                    setToast("Slot " + std::to_string(slot));
                }
                break;
            }
            default:
                break;
            }
        }

        bool padFastFwd = false, padRewind = false;
        bool pad2Ff = false, pad2Rw = false;
        const uint32_t padKeys1 = ReadGamepadKeys(pads[0], padFastFwd, padRewind);
        const uint32_t padKeys2 = ReadGamepadKeys(pads[1], pad2Ff, pad2Rw);
        yeng::SetKeys(kbKeys | padKeys1, padKeys2);

        if (isNds && hasS1) {
            bool touchOn = false;
            int tx = 0, ty = 0;
            if (mouseDown && rect1.w > 0 && rect1.h > 0 &&
                mouseX >= rect1.x && mouseX < rect1.x + rect1.w &&
                mouseY >= rect1.y && mouseY < rect1.y + rect1.h) {
                touchOn = true;
                tx = std::clamp((mouseX - rect1.x) * 256 / rect1.w, 0, 255);
                ty = std::clamp((mouseY - rect1.y) * 192 / rect1.h, 0, 191);
            }
            yeng::SetTouch(touchOn, tx, ty);
        }

        if (!paused) {
            if (rewindKey || padRewind) {
                yeng::RewindPop();
            } else {
                const bool ff = fastFwdKey || padFastFwd;
                if (ff) yeng::RunFramesPresent(3);
                else yeng::RunFrames(1);

                if (audioDev != 0) {
                    const int sr = yeng::SampleRate();
                    if (sr > 0 && sr != audio.dsp.InputRate()) audio.dsp.Configure(sr, 48000);
                    int got = yeng::PopAudio(pcmBuf.data(), (int)(pcmBuf.size() / 2));
                    while (got > 0) {
                        if (!ff) audio.dsp.ProcessAndPush(pcmBuf.data(), got, audio.ring, true);
                        got = yeng::PopAudio(pcmBuf.data(), (int)(pcmBuf.size() / 2));
                    }
                }
            }
            ++frameCount;
            if (yeng::HasBattery() && (frameCount % 600u) == 0u) {
                yeng::FlushBatteryFile(savPath, false);
            }
        }

        int cw0 = 0, ch0 = 0, cw1 = 0, ch1 = 0;
        const uint16_t* cfb0 = yeng::Screen(0, cw0, ch0);
        const uint16_t* cfb1 = hasS1 ? yeng::Screen(1, cw1, ch1) : nullptr;
        const int upscale0 = (!hasS1 && !isNds) ? retroHd : 1;
        const bool okTex0 = (cfb0 != nullptr) && tex[0].Update(ren, cfb0, cw0, ch0, linearFilter, upscale0);
        const bool okTex1 = (cfb1 != nullptr) && tex[1].Update(ren, cfb1, cw1, ch1, linearFilter, 1);

        int winW = 0, winH = 0;
        SDL_GetRendererOutputSize(ren, &winW, &winH);
        const int dispW0 = okTex0 ? tex[0].w : cw0;
        const int dispH0 = okTex0 ? tex[0].h : ch0;
        const int dispW1 = okTex1 ? tex[1].w : cw1;
        const int dispH1 = okTex1 ? tex[1].h : ch1;
        ComputeDualRects(winW, winH, dispW0, dispH0, cfb1 != nullptr, dispW1, dispH1,
                         sideBySide, integerScale, rect0, rect1);

        SDL_SetRenderDrawColor(ren, 8, 12, 18, 255);
        SDL_RenderClear(ren);
        if (okTex0) {
            SDL_RenderCopy(ren, tex[0].tex, nullptr, &rect0);
        }
        if (okTex1) {
            SDL_RenderCopy(ren, tex[1].tex, nullptr, &rect1);
        }
        SDL_RenderPresent(ren);

        ++fpsFrames;
        const uint64_t now = SDL_GetPerformanceCounter();
        const double elapsed = (double)(now - lastFpsTick) / perfFreq;
        if (elapsed >= 0.5) {
            fpsShown = (double)fpsFrames / elapsed;
            fpsFrames = 0;
            lastFpsTick = now;
            char title[320];
            const char* activeToast = (now < toastUntilTick && !toast.empty()) ? toast.c_str() : "";
            std::string hdTag;
            if (isNds) {
                hdTag = " · HD " + std::to_string(yeng::GetNdsHdScale()) + "x";
            } else {
                if (isPsx && yeng::GetPsxGpuScale() == 2) hdTag += " · PS1 2x";
                if (retroHd > 1) hdTag += " · RetroHD " + std::to_string(retroHd) + "x";
                if (lcdColor) hdTag += " · LCD";
                if (integerScale) hdTag += " · INT";
            }
            std::snprintf(title, sizeof(title),
                          "Y-Emulator · %s · %.1f fps · Slot %d%s%s%s%s",
                          yeng::CoreName(), fpsShown, slot,
                          hdTag.c_str(),
                          paused ? " · PAUSED" : "",
                          micHeld ? " · MIC" : "",
                          activeToast[0] ? (std::string(" · ") + activeToast).c_str() : "");
            SDL_SetWindowTitle(win, title);
        }

        // Precision 60Hz frame pacer via SDL_GetPerformanceCounter / Frequency
        if (!fastFwdKey && !padFastFwd) {
            nextFrameTick += targetFrameTicks;
            const uint64_t curTick = SDL_GetPerformanceCounter();
            if (curTick < nextFrameTick) {
                const double remMs = (double)(nextFrameTick - curTick) * 1000.0 / perfFreq;
                if (remMs > 2.0) {
                    SDL_Delay((Uint32)(remMs - 1.5));
                }
                while (SDL_GetPerformanceCounter() < nextFrameTick) {
                    // Sub-ms finish for steady 60.00 Hz pacing
                }
            } else if (curTick - nextFrameTick > targetFrameTicks * 2u) {
                nextFrameTick = curTick;
            }
        } else {
            nextFrameTick = SDL_GetPerformanceCounter();
        }
    }

    if (yeng::HasBattery()) {
        yeng::FlushBatteryFile(savPath, true);
    }
    if (frameCount >= 30) {
        int cw = 0, ch = 0;
        const uint16_t* cfb = yeng::Screen(0, cw, ch);
        if (cfb && cw > 0 && ch > 0) {
            GameLibrary::SaveCoverThumbnail565(StemWithExt(romArg, ".cover.bmp"), cfb, cw, ch);
        }
    }
    for (int pi = 0; pi < 2; ++pi) {
        if (pads[pi]) SDL_GameControllerClose(pads[pi]);
    }
    if (audioDev != 0) SDL_CloseAudioDevice(audioDev);
    tex[0].Destroy();
    tex[1].Destroy();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    yeng::Unload();
    return 0;
}
#else
int main()
{
    std::printf(
        "ycore-sdl: built without SDL2 development headers (stub fallback).\n"
        "Linux:   sudo apt install libsdl2-dev  && cmake -S . -B build-cli -DYBUILD_SDL=ON\n"
        "macOS:   brew install sdl2             && cmake -S . -B build-cli -DYBUILD_SDL=ON\n"
        "Headless CLI is always available: ./ycore-cli --rom <file> --frames 60 --hash\n");
    return 1;
}
#endif
