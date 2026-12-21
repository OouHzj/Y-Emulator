// themeedit.cpp —— 主题编辑器实现（★ 第 142 轮）
//   改色走 HSV：色相旋转保持饱和度/明度，明度缩放夹在 1..255（纯黑纯白不被"转没"）。
#include "themeedit.h"
#include "theme.h"

#include <cmath>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------- 字段表
const char* ThemeFieldId(ThemeField f)
{
    switch (f) {
    case TF_BG: return "bg";
    case TF_CARD: return "card";
    case TF_TEXT: return "text";
    case TF_ACCENT: return "accent";
    case TF_GOOD: return "good";
    case TF_WARN: return "warn";
    case TF_BAD: return "bad";
    case TF_MONO: return "mono";
    default: break;
    }
    return "";
}

const char* ThemeFieldName(ThemeField f)
{
    switch (f) {
    case TF_BG: return "面板底色";
    case TF_CARD: return "卡片";
    case TF_TEXT: return "主文字";
    case TF_ACCENT: return "强调色";
    case TF_GOOD: return "绿（开）";
    case TF_WARN: return "橙（警）";
    case TF_BAD: return "红（危）";
    case TF_MONO: return "等宽绿";
    default: break;
    }
    return "";
}

uint32_t ThemeFieldGet(const Theme& t, ThemeField f)
{
    switch (f) {
    case TF_BG: return t.bg;
    case TF_CARD: return t.card;
    case TF_TEXT: return t.text;
    case TF_ACCENT: return t.accent;
    case TF_GOOD: return t.good;
    case TF_WARN: return t.warn;
    case TF_BAD: return t.bad;
    case TF_MONO: return t.mono;
    default: break;
    }
    return 0;
}

void ThemeFieldSet(Theme& t, ThemeField f, uint32_t rgb)
{
    rgb &= 0xFFFFFF;
    switch (f) {
    case TF_BG: t.bg = rgb; break;
    case TF_CARD: t.card = rgb; break;
    case TF_TEXT: t.text = rgb; break;
    case TF_ACCENT: t.accent = rgb; break;
    case TF_GOOD: t.good = rgb; break;
    case TF_WARN: t.warn = rgb; break;
    case TF_BAD: t.bad = rgb; break;
    case TF_MONO: t.mono = rgb; break;
    default: break;
    }
}

uint32_t ThemeFieldDefault(ThemeField f)
{
    const Theme& d = Theme::Def();
    return ThemeFieldGet(d, f);
}

// ---------------------------------------------------------------- HSV 改色
static void RgbToHsv(uint32_t rgb, double* h, double* s, double* v)
{
    const double r = ((rgb >> 16) & 0xFF) / 255.0;
    const double g = ((rgb >> 8) & 0xFF) / 255.0;
    const double b = (rgb & 0xFF) / 255.0;
    const double mx = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
    const double mn = (r < g) ? ((r < b) ? r : b) : ((g < b) ? g : b);
    const double d = mx - mn;
    *v = mx;
    *s = (mx <= 0.0) ? 0.0 : d / mx;
    double hh = 0.0;
    if (d > 1e-9) {
        if (mx == r) hh = 60.0 * ((g - b) / d);
        else if (mx == g) hh = 60.0 * (2.0 + (b - r) / d);
        else hh = 60.0 * (4.0 + (r - g) / d);
    }
    if (hh < 0) hh += 360.0;
    *h = hh;
}

static uint32_t HsvToRgb(double h, double s, double v)
{
    while (h < 0) h += 360.0;
    while (h >= 360.0) h -= 360.0;
    const double c = v * s;
    const double x = c * (1.0 - std::fabs(std::fmod(h / 60.0, 2.0) - 1.0));
    const double m = v - c;
    double r = 0, g = 0, b = 0;
    if (h < 60)       { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else              { r = c; b = x; }
    auto q = [&](double f) {
        int n = (int)((f + m) * 255.0 + 0.5);
        if (n < 0) n = 0;
        if (n > 255) n = 255;
        return (uint32_t)n;
    };
    return (q(r) << 16) | (q(g) << 8) | q(b);
}

uint32_t ThemeAdjustHue(uint32_t rgb, int dh)
{
    double h = 0, s = 0, v = 0;
    RgbToHsv(rgb & 0xFFFFFF, &h, &s, &v);
    if (s <= 1e-6) return rgb & 0xFFFFFF;      // 灰阶没有色相可转（原样返回）
    h += (double)dh;
    return HsvToRgb(h, s, v);
}

uint32_t ThemeAdjustLight(uint32_t rgb, int dPct)
{
    double h = 0, s = 0, v = 0;
    RgbToHsv(rgb & 0xFFFFFF, &h, &s, &v);
    v += (double)dPct / 100.0 * v;              // 按当前明度的百分比缩放
    if (v < 0.004) v = 0.004;                   // 别把颜色压成纯黑（旋钮一转到头就再也调不亮）
    if (v > 1.0) v = 1.0;
    return HsvToRgb(h, s, v);
}

std::string ThemeHex(uint32_t rgb)
{
    char b[16];
    snprintf(b, sizeof(b), "%06X", (unsigned)(rgb & 0xFFFFFF));
    return std::string(b);
}

// ---------------------------------------------------------------- 保存
const char* ThemeDefaultPath() { return "theme.json"; }

bool ThemeSave(const Theme& t, const char* path)
{
    FILE* f = fopen(path ? path : ThemeDefaultPath(), "wb");
    if (!f) return false;
    fprintf(f, "{\n");
    fprintf(f, "  \"_comment\": \"主题（第 142 轮起可在设置→主题里可视化改色）\",\n");
    fprintf(f, "  \"title\": \"%s\",\n", t.title.c_str());
    fprintf(f, "  \"bg\": \"%s\",\n", ThemeHex(t.bg).c_str());
    fprintf(f, "  \"card\": \"%s\",\n", ThemeHex(t.card).c_str());
    fprintf(f, "  \"cardHi\": \"%s\",\n", ThemeHex(t.cardHi).c_str());
    fprintf(f, "  \"text\": \"%s\",\n", ThemeHex(t.text).c_str());
    fprintf(f, "  \"textDim\": \"%s\",\n", ThemeHex(t.textDim).c_str());
    fprintf(f, "  \"accent\": \"%s\",\n", ThemeHex(t.accent).c_str());
    fprintf(f, "  \"good\": \"%s\",\n", ThemeHex(t.good).c_str());
    fprintf(f, "  \"warn\": \"%s\",\n", ThemeHex(t.warn).c_str());
    fprintf(f, "  \"bad\": \"%s\",\n", ThemeHex(t.bad).c_str());
    fprintf(f, "  \"mono\": \"%s\",\n", ThemeHex(t.mono).c_str());
    fprintf(f, "  \"radius\": %d, \"radiusSm\": %d, \"pad\": %d, \"barH\": %d, \"fontSize\": %d,\n",
            t.radius, t.radiusSm, t.pad, t.barH, t.fontSize);
    fprintf(f, "  \"animMs\": %d, \"easing\": %d,\n", t.animMs, t.easing);
    fprintf(f, "  \"showBar\": %d, \"showFps\": %d, \"showCheatPage\": %d, \"allowThemeEdit\": %d\n",
            t.showBar ? 1 : 0, t.showFps ? 1 : 0, t.showCheatPage ? 1 : 0, t.allowThemeEdit ? 1 : 0);
    fprintf(f, "}\n");
    fclose(f);
    return true;
}
