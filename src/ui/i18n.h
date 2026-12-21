// ============================================================================
// i18n.h —— ★ 第 141 轮：多语言（中文 / English）
//
//   口径（重要，免得做成"翻一半"）：
//     · 只翻**界面文字**（标题/页签/按钮/提示条/空态）。日志（LOGI/LOGE）**保持中文**——
//       它们是给我 grep 和排查用的，翻译反而会破坏既有 47 项回归闸门的文本匹配。
//     · 每个字符串都必须有两个非空译文（考卷强制），避免"英文用户看到中文"。
//     · 英文长度受**字节预算**约束（考卷断言）：512px 画布上 15px 字号，超过约 42 字节就会溢出。
//       这条把"不溢出"从"看着还行"变成机器可判。
// ============================================================================
#pragma once
#include <string>
#include <vector>

enum Lang { LANG_ZH = 0, LANG_EN = 1, LANG_COUNT = 2 };

// 界面字符串（新增时同时加中英两份；顺序即枚举顺序）
enum StrId {
    S_APP_TITLE = 0,
    S_LIBRARY, S_RECENT, S_FAVORITES, S_ALL, S_GAMES_UNIT,
    S_SETTINGS, S_CHEATS, S_ABOUT, S_PAUSED, S_RESUME,
    S_SAVE_STATE, S_LOAD_STATE, S_SLOT, S_FAV_GAME, S_BACK_HOME, S_QUIT,
    S_HOME_HINT, S_OVERLAY_HINT, S_PANEL_HINT, S_CHEAT_HINT,
    S_EMPTY_RECENT, S_EMPTY_FAV, S_EMPTY_ALL, S_EMPTY_SEARCH,
    S_STATUS_HOME,
    S_ROW_THEME, S_ROW_BAR, S_ROW_HUD, S_ROW_CHEATPAGE, S_ROW_ANIM, S_ROW_ELASTIC,
    S_ROW_SCALE, S_ROW_FILTER, S_ROW_SCANLINE, S_ROW_SLOT, S_ROW_AUTOSAVE,
    S_ROW_SAVE_DISP, S_ROW_LOAD_DISP, S_ROW_LANG,
    S_ON, S_OFF, S_NOT_FAV, S_FAV,
    S_OPEN_THEME, S_SCALE_INT, S_SCALE_FIT, S_FILTER_NEAR, S_FILTER_LINEAR,
    S_WRITE_DISP, S_READ_DISP, S_SLOT_FMT, S_ANIM_FMT, S_SCANLINE_OFF,
    S_ROW_LAYOUT, S_LAYOUT_UP, S_LAYOUT_TOP, S_LAYOUT_BOTTOM,   // ★ 第 227 轮：屏幕布局
    S_SCALE_COVER,                                              // ★ 第 229 轮：自适应铺满（裁边）
    S_ROW_FULLSCREEN, S_ROW_BORDERLESS,                         // ★ 第 231 轮：全屏 / 无边框
    S_ROW_ROTATE, S_ROW_MIRROR,                                 // ★ 第 232 轮：旋转 / 镜像
    S_FILTER_SHARP,                                             // ★ 第 233 轮：锐化
    S_ROW_SCANSTYLE, S_SCAN_LINE, S_SCAN_GRID,                  // ★ 第 234 轮：扫描线样式
    S_ROW_BRIGHT, S_ROW_CONTRAST, S_ROW_SAT,                    // ★ 第 235 轮：色彩
    S_ROW_FPSLIMIT, S_FPS_UNLIMITED, S_ROW_VSYNC,               // ★ 第 236 轮：帧率/vsync
    S_ROW_MOUSETOUCH,                                           // ★ 第 238b 轮：鼠标当触摸
    S_ROW_BURST, S_BURST_OFF,                                   // ★ 第 239 轮：连拍
    S_ROW_AVOFFSET,                                             // ★ 第 243 轮：音视频偏移
    S_ROW_FRAMESTATS,                                           // ★ 第 244 轮：画面统计
    S_ROW_PRESET,                                               // ★ 第 245 轮：显示预设
    S_ROW_RESET, S_RESET_HINT,                                  // ★ 第 250 轮：恢复默认
    S_ROW_NDSHD,                                                // R1895：NDS 全屏高清
    S_COUNT
};

// 当前语言（默认跟随系统：中文系统用中文，其余用英文）
Lang        I18nLang();
void        I18nSetLang(Lang l);
const char* I18nName(Lang l);                  // "中文" / "English"
const char* T(StrId id);                       // 取当前语言的文字
const char* TIn(StrId id, Lang l);             // 取指定语言的文字（考卷用）

// 持久化：i18n.json（{"lang": 0|1}，文件不存在 ⇒ 跟随系统默认）
bool I18nLoad(const char* path);
bool I18nSave(const char* path);
const char* I18nDefaultPath();                 // "i18n.json"

// 考卷用：**逐条**的英文字节预算（提示条是全宽小字号，行名只有 ~200px，不能用同一个上限）
int  I18nBudget(StrId id);
// ★ 第 299 轮：覆盖检查 —— 空译文的条目（任一语言为空即算缺）
int  I18nMissingCount(std::vector<int>* ids);          // ids 可为 nullptr
// 超字节预算的条目（英文过长会溢出 512px 面板）
int  I18nOverBudgetCount(std::vector<int>* ids);
const char* I18nIdName(StrId id);                      // 枚举名（给清单用）
