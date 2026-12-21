// ============================================================================
// sdl_main.cpp —— ★ 第 162 轮：Linux / macOS 桌面外壳（SDL2 单窗口）
//
//   为什么用 SDL2：Linux/macOS 上没有 Win32，而 SDL2 是这两个平台上最省事的"窗口 + 输入 +
//   音频"抽象（macOS 也能用，Linux 各发行版都有包）。核心逻辑一行不用改 —— 全都走 engine 门面。
//
//   ★ 本机（Windows）没有 SDL2 开发包，所以这里用 `__has_include` 做了**优雅降级**：
//     没有头文件时编出一个"只会打印提示"的程序。这样：
//       · CMake/CI 在缺 SDL2 的机器上不会因为找不到头而炸；
//       · 仍然能验证"这份源码本身语法正确、能链接"。
//     有 SDL2 时（Linux/macOS）走上面那条真实现。
//
//   构建：
//     cmake -S . -B build-linux -DYBUILD_SDL=ON && cmake --build build-linux -j
//   运行：
//     ./ycore-sdl --core md --rom gba/hmds-mddemo.bin
// ============================================================================
#include "core/engine.h"

#include <cstdio>
#include <cstring>
#include <string>

#if __has_include(<SDL2/SDL.h>)
#define YCORE_HAVE_SDL2 1
#include <SDL2/SDL.h>
#endif

#ifdef YCORE_HAVE_SDL2
namespace {

const char* CoreForPath(const std::string& path)
{
    const size_t dot = path.find_last_of('.');
    const std::string ext = (dot == std::string::npos) ? std::string() : path.substr(dot);
    if (ext == ".gba") return "gba";
    if (ext == ".gb" || ext == ".gbc") return "gb";
    if (ext == ".nes") return "nes";
    if (ext == ".md" || ext == ".gen" || ext == ".smd" || ext == ".bin") return "md";
    if (ext == ".pce" || ext == ".tg16") return "pce";
    if (ext == ".ws" || ext == ".wsc") return "wsc";
    if (ext == ".sfc" || ext == ".smc") return "sfc";
    if (ext == ".n64" || ext == ".z64" || ext == ".v64") return "n64";
    if (ext == ".com") return "dos";
    return "nds";
}

// 键位映射沿用 core_api.h 的掩码（与桌面 Win32 端一致）
uint32_t MapKey(SDL_Keycode k)
{
    switch (k) {
    case SDLK_z: return KEY_A;
    case SDLK_x: return KEY_B;
    case SDLK_a: return KEY_Y;
    case SDLK_s: return KEY_X;
    case SDLK_q: return KEY_L;
    case SDLK_w: return KEY_R;
    case SDLK_RETURN: return KEY_START;
    case SDLK_RSHIFT: return KEY_SELECT;
    case SDLK_UP: return KEY_UP;
    case SDLK_DOWN: return KEY_DOWN;
    case SDLK_LEFT: return KEY_LEFT;
    case SDLK_RIGHT: return KEY_RIGHT;
    default: return 0;
    }
}

}  // namespace

int main(int argc, char** argv)
{
    std::string rom;
    std::string core;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--rom" && i + 1 < argc) { rom = argv[++i]; continue; }
        if (a == "--core" && i + 1 < argc) { core = argv[++i]; continue; }
        if (rom.empty()) rom = a;
    }
    if (rom.empty()) { printf("用法: ycore-sdl --rom <卡带> [--core <id>]\n"); return 2; }
    if (core.empty()) core = CoreForPath(rom);

    std::string err;
    if (yeng::Load(core, rom, err) != 0) { printf("装载失败: %s\n", err.c_str()); return 3; }

    int w = 0, h = 0;
    if (!yeng::Screen(0, w, h)) { printf("没有画面\n"); return 4; }
    const int scale = (h <= 240) ? 2 : 1;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) { printf("SDL_Init 失败: %s\n", SDL_GetError()); return 5; }
    SDL_Window* win = SDL_CreateWindow("Y", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       w * scale, h * scale, SDL_WINDOW_RESIZABLE);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!win || !ren || !tex) { printf("SDL 初始化失败: %s\n", SDL_GetError()); return 6; }

    bool running = true;
    uint32_t keys = 0;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
                const uint32_t bit = MapKey(e.key.keysym.sym);
                if (e.type == SDL_KEYDOWN) keys |= bit; else keys &= ~bit;
                if (e.key.keysym.sym == SDLK_ESCAPE) running = false;
            }
        }
        yeng::SetKeys(keys, 0);
        yeng::RunFrames(1);
        int cw = 0, ch = 0;
        const uint16_t* fb = yeng::Screen(0, cw, ch);
        if (fb) SDL_UpdateTexture(tex, nullptr, fb, cw * (int)sizeof(uint16_t));
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    yeng::Unload();
    return 0;
}
#else
int main()
{
    printf("ycore-sdl：本机编译时没有找到 SDL2 开发包，因此只生成了占位程序。\n"
           "Linux:   sudo apt install libsdl2-dev   然后重新 cmake -DYBUILD_SDL=ON\n"
           "macOS:   brew install sdl2              然后重新 cmake -DYBUILD_SDL=ON\n"
           "没有窗口时仍可用 headless 版：ycore-cli --rom <卡带> --frames 60 --shot out.bmp\n");
    return 1;
}
#endif
