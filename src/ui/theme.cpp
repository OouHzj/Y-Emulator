#include "theme.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>

static const Theme g_def{};
const Theme& Theme::Def() { return g_def; }

float EaseApply(int e, float t)
{
    if (t < 0) t = 0; if (t > 1) t = 1;
    switch (e) {
        case 0: return t;                                   // 线性
        case 1: return 1.f - (1.f - t) * (1.f - t);         // 缓出
        case 2: {                                           // 弹性（回弹，iOS 观感）
            const float c = 1.70158f;
            float u = t - 1.f;
            return 1.f + (c + 1.f) * u * u * u + c * u * u;
        }
        default: {                                          // iOS 默认 ≈ ease-out-cubic
            float u = 1.f - t;
            return 1.f - u * u * u;
        }
    }
}

// 极简 JSON 风格解析：只认 `"key" : value` 与 `"key" : "字符串"`，其余忽略（足够做主题配置）
bool Theme::LoadFromFile(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    std::string s; char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    fclose(f);
    auto getU = [&](const char* key, uint32_t& dst) {
        std::string pat = std::string("\"") + key + "\"";
        size_t p = s.find(pat);
        if (p == std::string::npos) return;
        p = s.find(':', p + pat.size());
        if (p == std::string::npos) return;
        const char* q = s.c_str() + p + 1;
        while (*q == ' ' || *q == '\t') q++;
        if (*q == '"') { // "0xRRGGBB" 或 "#RRGGBB"
            q++;
            dst = (uint32_t)strtoul((*q == '#') ? q + 1 : q, nullptr, 16);
        } else if (*q == '#') dst = (uint32_t)strtoul(q + 1, nullptr, 16);
        else dst = (uint32_t)strtoul(q, nullptr, 0);
    };
    auto getI = [&](const char* key, int& dst) { uint32_t v = (uint32_t)dst; getU(key, v); dst = (int)v; };
    // 布尔：同时支持 1/0 与 true/false（旧版把 true 当 0 ⇒ 开关永远关着，已修）
    auto getB = [&](const char* key, bool& dst) {
        std::string pat = std::string("\"") + key + "\"";
        size_t p = s.find(pat);
        if (p == std::string::npos) return;
        p = s.find(':', p + pat.size());
        if (p == std::string::npos) return;
        const char* q = s.c_str() + p + 1;
        while (*q == ' ' || *q == '\t') q++;
        if (!strncmp(q, "true", 4))  { dst = true;  return; }
        if (!strncmp(q, "false", 5)) { dst = false; return; }
        uint32_t v = dst ? 1u : 0u; getU(key, v); dst = (v != 0);
    };
    getU("bg", bg); getU("card", card); getU("cardHi", cardHi); getU("text", text);
    getU("textDim", textDim); getU("accent", accent); getU("good", good); getU("warn", warn);
    getU("bad", bad); getU("mono", mono);
    getI("radius", radius); getI("radiusSm", radiusSm); getI("pad", pad); getI("barH", barH);
    getI("fontSize", fontSize); getI("animMs", animMs); getI("easing", easing);
    getB("showBar", showBar); getB("showFps", showFps); getB("showCheatPage", showCheatPage);
    getB("allowThemeEdit", allowThemeEdit);
    {   // title 字符串
        std::string pat = "\"title\"";
        size_t p = s.find(pat);
        if (p != std::string::npos) {
            p = s.find('"', s.find(':', p + pat.size()) + 1);
            if (p != std::string::npos) {
                size_t e = s.find('"', p + 1);
                if (e != std::string::npos) title = s.substr(p + 1, e - p - 1);
            }
        }
    }
    return true;
}

// ---- ★ 第 293 轮：主题预设 ----

const char* ThemePresetName(int preset)
{
    switch (preset) {
        case 1: return "深色（默认）";
        case 2: return "浅色";
        case 3: return "高对比";
        case 4: return "护眼";
        default: return "自定义";
    }
}

bool ThemeApplyPreset(Theme* th, int preset)
{
    if (!th) return false;
    switch (preset) {
        case 1:   // 深色（默认）：还原出厂配色，不动尺寸/动画/开关
            th->bg = 0x0E1116; th->card = 0x1B2028; th->cardHi = 0x232935;
            th->text = 0xF2F4F8; th->textDim = 0x9AA4B2; th->accent = 0x0A84FF;
            th->good = 0x30D158; th->warn = 0xFF9F0A; th->bad = 0xFF453A; th->mono = 0x7CFC9A;
            return true;
        case 2:   // 浅色：白底深字（白天/投影场景）
            th->bg = 0xF7F8FA; th->card = 0xFFFFFF; th->cardHi = 0xEDEFF3;
            th->text = 0x15181D; th->textDim = 0x5A636F; th->accent = 0x0066CC;
            th->good = 0x1E8E3E; th->warn = 0xB35C00; th->bad = 0xC5221F; th->mono = 0x116B33;
            return true;
        case 3:   // 高对比：纯黑底 + 纯白字 + 高饱和强调色（弱视/强光下）
            th->bg = 0x000000; th->card = 0x141414; th->cardHi = 0x1F1F1F;
            th->text = 0xFFFFFF; th->textDim = 0xD0D0D0; th->accent = 0xFFD400;
            th->good = 0x00FF66; th->warn = 0xFFA500; th->bad = 0xFF3030; th->mono = 0x00FF99;
            return true;
        case 4:   // 护眼：低蓝光暖灰底、低对比文字（长时间看）
            th->bg = 0x1A1712; th->card = 0x241F19; th->cardHi = 0x2E2820;
            th->text = 0xE8DCC8; th->textDim = 0xA79C88; th->accent = 0xC8A165;
            th->good = 0x8FBF6A; th->warn = 0xD8A75A; th->bad = 0xD96A5A; th->mono = 0xB8C98A;
            return true;
        default:
            return false;   // 0 / 越界：不动作
    }
}

double ThemeContrastRatio(uint32_t fg, uint32_t bg)
{
    auto lin = [](double c) { return (c <= 0.03928) ? (c / 12.92) : pow((c + 0.055) / 1.055, 2.4); };
    auto lum = [&](uint32_t c) {
        const double r = lin(((c >> 16) & 0xFF) / 255.0);
        const double g = lin(((c >> 8) & 0xFF) / 255.0);
        const double b = lin((c & 0xFF) / 255.0);
        return 0.2126 * r + 0.7152 * g + 0.0722 * b;
    };
    const double l1 = lum(fg), l2 = lum(bg);
    const double hi = (l1 > l2) ? l1 : l2, lo = (l1 > l2) ? l2 : l1;
    return (hi + 0.05) / (lo + 0.05);
}

bool ThemePresetReadable(const Theme& th, double minRatio)
{
    return ThemeContrastRatio(th.text, th.bg) >= minRatio;
}
