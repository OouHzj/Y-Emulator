// ============================================================================
// cli_main.cpp —— ★ 第 158 轮：跨平台 headless 入口（Linux / macOS / 也能在 Windows 上验）
//
//   为什么需要它：桌面端的 main.cpp 绑死了 Win32（WinMain/GDI/waveOut）。
//   Linux/macOS 想跑核心，必须有一个**不带任何窗口**的入口：
//     ycore-cli --core md --rom gba/hmds-mddemo.bin --frames 60 --hash
//   这样在 CI/服务器上也能跑帧、出图、抓回归 —— 也是"多端共用核心"的最硬证据：
//   **这份文件只依赖 engine.h 与标准库，没有一行 windows.h。**
// ============================================================================
#include "core/engine.h"
#include "common.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// ★ 第 158 轮踩到的真问题：核心（nds.cpp 等）会调 `LogWrite`，而它的实现原本在
//   **桌面外壳 main.cpp** 里 —— 也就是说"核心其实依赖外壳"。CLI 这里补一个最简实现，
//   把这条隐式依赖显式化（以后要么下沉到 core，要么像这里一样每个外壳各给一份）。
void LogInit(const char* path) { (void)path; }

void LogWrite(LogLevel lv, const char* fmt, ...)
{
    static const char* tag[] = { "[DBG] ", "[INF] ", "[WRN] ", "[ERR] " };
    const int idx = (int)lv;
    fputs(tag[(idx >= 0 && idx <= 3) ? idx : 1], stderr);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

namespace {

// 32 位 BMP（BGRA，自顶向下）——支持单屏或双屏垂直堆叠，不依赖任何图形库
bool SaveBmpScreens(const char* path, const std::vector<const uint16_t*>& fbs,
                    const std::vector<int>& ws, const std::vector<int>& hs)
{
    if (fbs.empty()) return false;
    const int w = ws[0];
    int totalH = 0;
    for (size_t s = 0; s < fbs.size(); ++s) {
        if (!fbs[s] || ws[s] != w || hs[s] <= 0) return false;
        totalH += hs[s];
    }
    if (w <= 0 || totalH <= 0) return false;
    const int rowBytes = w * 4;
    const int imgSize = rowBytes * totalH;
    const int fileSize = 54 + imgSize;
    std::vector<uint8_t> out((size_t)fileSize, 0);
    out[0] = 'B'; out[1] = 'M';
    auto put32 = [&](int at, uint32_t v) {
        out[(size_t)at] = (uint8_t)v; out[(size_t)at + 1] = (uint8_t)(v >> 8);
        out[(size_t)at + 2] = (uint8_t)(v >> 16); out[(size_t)at + 3] = (uint8_t)(v >> 24);
    };
    put32(2, (uint32_t)fileSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, (uint32_t)w);
    put32(22, (uint32_t)(-totalH));
    out[26] = 1; out[28] = 32;
    put32(34, (uint32_t)imgSize);
    int yOut = 0;
    for (size_t s = 0; s < fbs.size(); ++s) {
        const uint16_t* fb = fbs[s];
        const int h = hs[s];
        for (int y = 0; y < h; y++, yOut++) {
            for (int x = 0; x < w; x++) {
                const uint16_t c = fb[(size_t)y * (size_t)w + (size_t)x];
                const int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
                const size_t o = 54u + (size_t)yOut * (size_t)rowBytes + (size_t)x * 4u;
                out[o] = (uint8_t)(b * 255 / 31);
                out[o + 1] = (uint8_t)(g * 255 / 63);
                out[o + 2] = (uint8_t)(r * 255 / 31);
                out[o + 3] = 255;
            }
        }
    }
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const size_t n = fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return n == out.size();
}

std::string EscapeJson(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c < 0x20u) out += ' ';
        else out.push_back((char)c);
    }
    return out;
}

// 按扩展名挑核心（与 Android 侧、桌面 --play 同一套规则）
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
    if (ext == ".ngp" || ext == ".ngc") return "ngp";
    if (ext == ".vb"  || ext == ".vboy") return "vb";
    if (ext == ".elf" || ext == ".prx" || ext == ".psp" || ext == ".pbp") return "psp";
    if (ext == ".sfc" || ext == ".smc") return "sfc";
    return "nds";
}

void Usage()
{
    printf("ycore-cli -- Cross-platform headless core runner\n"
           "Usage:\n"
           "  ycore-cli --rom <rom> [--core <id>] [--frames N] [--shot out.bmp] [--hash] [--json]\n"
           "            [--key-at <frame>:<hexmask>] [--touch <x>,<y>]\n"
           "  ycore-cli --selftest\n"
           "Core IDs: nds gba gb nes md pce wsc sfc psx sms msx zx dos n64 ss cps1 cps2 neogeo\n");
}

int SelfTest()
{
    // 不依赖任何 ROM：验门面在"没装载"时的行为是否稳（不崩、返回空）
    int fails = 0;
    if (yeng::Loaded()) { printf("[FAIL] 初始状态不应已装载\n"); fails++; }
    int w = 0, h = 0;
    if (yeng::Screen(0, w, h) != nullptr) { printf("[FAIL] 未装载时 Screen 应为空\n"); fails++; }
    if (yeng::ScreenCount() != 0) { printf("[FAIL] 未装载时 ScreenCount 应为 0\n"); fails++; }
    std::string tmp;
    if (yeng::SaveState(tmp)) { printf("[FAIL] 未装载时不该能存档\n"); fails++; }
    if (yeng::LoadState("x")) { printf("[FAIL] 未装载时不该能读档\n"); fails++; }
    yeng::RunFrames(3);   // 不该崩
    printf("ycore-cli 自检: %s\n", fails == 0 ? "通过" : "失败");
    return fails == 0 ? 0 : 1;
}

struct KeyEvent {
    int frame = 0;
    uint32_t mask = 0;
};

}  // namespace

int main(int argc, char** argv)
{
    std::string rom, core, shot;
    int frames = 60;
    bool wantHash = false;
    bool wantJson = false;
    bool wantTouch = false;
    int touchX = 0, touchY = 0;
    std::vector<KeyEvent> keyEvents;

    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--help" || a == "-h") { Usage(); return 0; }
        if (a == "--selftest") return SelfTest();
        if (a == "--rom" && i + 1 < argc) { rom = argv[++i]; continue; }
        if (a == "--core" && i + 1 < argc) { core = argv[++i]; continue; }
        if (a == "--shot" && i + 1 < argc) { shot = argv[++i]; continue; }
        if (a == "--frames" && i + 1 < argc) { frames = atoi(argv[++i]); continue; }
        if (a == "--hash") { wantHash = true; continue; }
        if (a == "--json") { wantJson = true; wantHash = true; continue; }
        if (a == "--key-at" && i + 1 < argc) {
            const std::string spec = argv[++i];
            const size_t colon = spec.find(':');
            if (colon != std::string::npos) {
                KeyEvent ev;
                ev.frame = atoi(spec.substr(0, colon).c_str());
                ev.mask = (uint32_t)strtoul(spec.substr(colon + 1).c_str(), nullptr, 16);
                keyEvents.push_back(ev);
            }
            continue;
        }
        if (a == "--touch" && i + 1 < argc) {
            const std::string spec = argv[++i];
            const size_t comma = spec.find(',');
            if (comma != std::string::npos) {
                touchX = atoi(spec.substr(0, comma).c_str());
                touchY = atoi(spec.substr(comma + 1).c_str());
                wantTouch = true;
            }
            continue;
        }
        if (!a.empty() && a[0] == '-') { printf("未知参数 %s\n", a.c_str()); Usage(); return 2; }
        if (rom.empty()) rom = a;
    }

    if (rom.empty()) { Usage(); return 2; }
    if (core.empty()) core = CoreForPath(rom);

    std::string err;
    const int rc = yeng::Load(core, rom, err);
    if (rc != 0) {
        if (wantJson) {
            printf("{\"error\":\"%s\",\"code\":%d}\n", EscapeJson(err).c_str(), rc);
        } else {
            printf("装载失败(%d): %s\n", rc, err.c_str());
        }
        return 3;
    }
    if (!wantJson) printf("核心=%s 卡带=%s\n", yeng::CoreName(), rom.c_str());

    if (wantTouch) yeng::SetTouch(true, touchX, touchY);
    if (keyEvents.empty()) {
        yeng::RunFrames(frames);
    } else {
        uint32_t curKeys = 0;
        for (int f = 0; f < frames; ++f) {
            for (const auto& ev : keyEvents) {
                if (ev.frame == f) curKeys = ev.mask;
            }
            yeng::SetKeys(curKeys, 0);
            yeng::RunFrames(1);
        }
    }
    if (wantTouch) yeng::SetTouch(false, 0, 0);

    const int sc = yeng::ScreenCount();
    if (sc <= 0) {
        if (wantJson) printf("{\"error\":\"no screens\"}\n");
        else printf("没有画面\n");
        yeng::Unload();
        return 4;
    }

    std::vector<const uint16_t*> fbs;
    std::vector<int> ws, hs, nonBlacks;
    std::vector<uint64_t> hashes;
    fbs.reserve((size_t)sc);
    ws.reserve((size_t)sc);
    hs.reserve((size_t)sc);
    nonBlacks.reserve((size_t)sc);
    hashes.reserve((size_t)sc);

    for (int s = 0; s < sc; ++s) {
        int w = 0, h = 0;
        const uint16_t* fb = yeng::Screen(s, w, h);
        if (!fb || w <= 0 || h <= 0) {
            if (wantJson) printf("{\"error\":\"screen %d unavailable\"}\n", s);
            else printf("没有画面(屏%d)\n", s);
            yeng::Unload();
            return 4;
        }
        uint64_t hh = 1469598103934665603ull;
        int nb = 0;
        const int total = w * h;
        for (int i = 0; i < total; ++i) {
            hh ^= (uint64_t)fb[i];
            hh *= 1099511628211ull;
            if (fb[i]) nb++;
        }
        fbs.push_back(fb);
        ws.push_back(w);
        hs.push_back(h);
        nonBlacks.push_back(nb);
        hashes.push_back(hh);
    }

    if (wantJson) {
        printf("{\"core\":\"%s\",\"rom\":\"%s\",\"frames\":%d,\"screen_count\":%d,\"screens\":[",
               EscapeJson(yeng::CoreName()).c_str(), EscapeJson(rom).c_str(), frames, sc);
        for (int s = 0; s < sc; ++s) {
            if (s > 0) putchar(',');
            printf("{\"index\":%d,\"width\":%d,\"height\":%d,\"non_black\":%d,\"total_pixels\":%d,\"hash\":\"%016llX\"}",
                   s, ws[(size_t)s], hs[(size_t)s], nonBlacks[(size_t)s],
                   ws[(size_t)s] * hs[(size_t)s], (unsigned long long)hashes[(size_t)s]);
        }
        printf("]}\n");
    } else {
        const int total0 = ws[0] * hs[0];
        printf("帧=%d 尺寸=%dx%d 非黑=%.2f%%\n", frames, ws[0], hs[0],
               total0 ? 100.0 * nonBlacks[0] / total0 : 0.0);
        if (wantHash) printf("屏幕哈希=%016llX\n", (unsigned long long)hashes[0]);
        if (sc > 1) {
            for (int s = 0; s < sc; ++s) {
                const int tot = ws[(size_t)s] * hs[(size_t)s];
                printf("屏%d: 尺寸=%dx%d 非黑=%.2f%% 哈希=%016llX\n",
                       s, ws[(size_t)s], hs[(size_t)s],
                       tot ? 100.0 * nonBlacks[(size_t)s] / tot : 0.0,
                       (unsigned long long)hashes[(size_t)s]);
            }
        }
    }

    if (!shot.empty()) {
        const bool okShot = SaveBmpScreens(shot.c_str(), fbs, ws, hs);
        if (!wantJson) {
            if (okShot) printf("已保存 %s\n", shot.c_str());
            else printf("保存失败 %s\n", shot.c_str());
        }
    }
    yeng::Unload();
    return 0;
}
