// ============================================================================
// theme.h —— 外壳主题系统（第 65 轮起）
//   ★ 用户要求：**UI/动画风格参考 iOS**（干净、圆角、大留白、弹性/缓动动画）；**高自由度**：
//     颜色、功能均可**启用/禁用/调整** ⇒ 主题以**数据描述（JSON 风格文本）** 驱动。
//   ★ 技术栈已拍板 Qt6 QML；**当前环境未安装 Qt6** ⇒ 本轮先用"**主题数据层 + 自绘外壳**"落地等价观感，
//     绘制代码与主题数据完全解耦（`ShellDraw()` 只读 Theme），**迁移到 QML 时只需替换绘制层**。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>

struct Theme {
    // 颜色（0xRRGGBB）
    uint32_t bg        = 0x0E1116;   // 面板底色（深色，iOS 深色模式）
    uint32_t card      = 0x1B2028;   // 卡片
    uint32_t cardHi    = 0x232935;   // 卡片高亮/悬停
    uint32_t text      = 0xF2F4F8;   // 主文字
    uint32_t textDim   = 0x9AA4B2;   // 次要文字
    uint32_t accent    = 0x0A84FF;   // 强调色（iOS 蓝）
    uint32_t good      = 0x30D158;   // 绿（开关开）
    uint32_t warn      = 0xFF9F0A;   // 橙
    uint32_t bad       = 0xFF453A;   // 红
    uint32_t mono      = 0x7CFC9A;   // hack/终端美学：等宽绿（金手指面板用）
    // 尺寸/圆角/间距
    int radius   = 16;               // 卡片圆角
    int radiusSm = 10;
    int pad      = 18;               // 大留白
    int barH     = 44;               // 顶部栏高度
    int fontSize = 15;
    // 动画
    int animMs   = 220;              // 面板滑出/淡入时长
    int easing   = 3;                // 0=线性 1=缓出 2=弹性(回弹) 3=iOS 默认(ease-out-cubic)
    // 功能开关（"高自由度"：每个功能可启用/禁用）
    bool showBar       = true;
    bool showFps       = true;
    bool showCheatPage = true;
    bool allowThemeEdit = true;
    // 文字
    std::string title = "牧场物语 · 精灵驿站";

    // 从 JSON 风格文本载入（简化解析：`"key": value` / `"key": "text"`，容忍注释与空格）
    bool LoadFromFile(const char* path);
    static const Theme& Def();
};

// ★ 第 293 轮：主题预设（0 = 自定义；1 深色(默认)、2 浅色、3 高对比、4 护眼）
constexpr int kThemePresetCount = 4;
const char* ThemePresetName(int preset);
// 应用预设到 th（0 不动）。返回 false 表示 preset 越界
bool ThemeApplyPreset(Theme* th, int preset);
// 对比度自检：主文字 vs 背景的 WCAG 相对亮度比（1.0~21.0）
double ThemeContrastRatio(uint32_t fg, uint32_t bg);
// 预设是否满足最小对比度（正文 ≥ 4.5，标题 ≥ 3.0）
bool ThemePresetReadable(const Theme& th, double minRatio);

// 缓动函数（t ∈ [0,1]）
float EaseApply(int easing, float t);
