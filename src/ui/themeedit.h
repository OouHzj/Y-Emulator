// ============================================================================
// themeedit.h —— ★ 第 142 轮：主题编辑器（可视化改色）
//
//   原来颜色只能手改 theme.json。这一轮做成"面板内改色 + 实时预览 + 可恢复默认"，
//   并把改色算法做成**纯函数**（HSV 旋转/明度缩放），这样：
//     · 考卷能逐条断言"转一圈色相会不会变色/会不会把纯黑纯白弄坏"
//     · "改坏了怎么救"有确定答案（每个字段都能回到 Theme::Def() 的值，且能整体重置）
//
//   字段表（只有这 8 个最影响观感的颜色进编辑器；cardHi/textDim 这类微差色仍走 theme.json 手改）。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>

struct Theme;   // 定义在 ui/theme.h

enum ThemeField {
    TF_BG = 0, TF_CARD, TF_TEXT, TF_ACCENT, TF_GOOD, TF_WARN, TF_BAD, TF_MONO,
    TF_COUNT
};

// 字段访问（不暴露 offset，避免到处写魔数）
const char* ThemeFieldId(ThemeField f);        // "bg"/"card"/…（theme.json 里的键名）
const char* ThemeFieldName(ThemeField f);      // 中文名（面板显示）
uint32_t    ThemeFieldGet(const Theme& t, ThemeField f);
void        ThemeFieldSet(Theme& t, ThemeField f, uint32_t rgb);
uint32_t    ThemeFieldDefault(ThemeField f);   // Theme::Def() 里的值

// ---- 纯函数改色（0xRRGGBB）----
// 色相旋转 dh 度（保持 S/V 不变）；明度按百分比缩放并夹到 1..255（纯黑纯白不被"转没"）
uint32_t    ThemeAdjustHue(uint32_t rgb, int dh);
uint32_t    ThemeAdjustLight(uint32_t rgb, int dPct);
// 0xRRGGBB → "RRGGBB"（面板显示用）
std::string ThemeHex(uint32_t rgb);

// ---- 持久化：写 theme.json（与 Theme::LoadFromFile 的格式对齐）----
bool ThemeSave(const Theme& t, const char* path);
const char* ThemeDefaultPath();                // "theme.json"
