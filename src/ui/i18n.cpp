// i18n.cpp —— 多语言实现（★ 第 141 轮）
#include "i18n.h"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>     // GetUserDefaultUILanguage（系统默认语言）
#endif

// 表：行 = 字符串，列 = {中文, English}
static const char* kTable[S_COUNT][LANG_COUNT] = {
    /* S_APP_TITLE      */ { "牧场物语 · 精灵驿站", "Harvest Moon DS Emulator" },
    /* S_LIBRARY        */ { "游戏库",             "Library" },
    /* S_RECENT         */ { "最近",               "Recent" },
    /* S_FAVORITES      */ { "收藏",               "Favorites" },
    /* S_ALL            */ { "全部",               "All" },
    /* S_GAMES_UNIT     */ { "个游戏",             "games" },
    /* S_SETTINGS       */ { "设置",               "Settings" },
    /* S_CHEATS         */ { "金手指",             "Cheats" },
    /* S_ABOUT          */ { "关于",               "About" },
    /* S_PAUSED         */ { "已暂停",             "Paused" },
    /* S_RESUME         */ { "继续游戏",           "Resume" },
    /* S_SAVE_STATE     */ { "即时存档",           "Save state" },
    /* S_LOAD_STATE     */ { "即时读档",           "Load state" },
    /* S_SLOT           */ { "切换存档槽",         "Change slot" },
    /* S_FAV_GAME       */ { "收藏本游戏",         "Favorite game" },
    /* S_BACK_HOME      */ { "返回主界面",         "Back to library" },
    /* S_QUIT           */ { "退出程序",           "Quit" },
    /* S_HOME_HINT      */ { "Enter 启动   F 收藏   R 重扫 rom/   / 检索   空格 切换页签   Esc 退出",
                            "Enter play  F fav  R rescan  / search  Space tabs  Esc quit" },
    /* S_OVERLAY_HINT   */ { "↑↓ 选择   Enter 执行   ←→ 改槽   Esc 继续游戏",
                            "Up/Down select  Enter run  Left/Right slot  Esc resume" },
    /* S_PANEL_HINT     */ { "Tab 面板   F1 设置   F2 金手指   F5 落盘   F6 即时存档   F7 即时读档   Esc 关/退",
                            "Tab panel  F1 settings  F2 cheats  F5 flush  F6 save  F7 load  Esc close" },
    /* S_CHEAT_HINT     */ { "空格 开关  F 收藏  V 切视图  / 检索  Enter 应用  Tab 返回",
                            "Space toggle  F fav  V view  / search  Enter apply  Tab back" },
    /* S_EMPTY_RECENT   */ { "还没有玩过任何游戏——按空格切到「全部」，或把卡带放进 rom/ 后按 R 重扫",
                            "No games played yet. Switch to All, or drop ROMs in rom/ and press R." },
    /* S_EMPTY_FAV      */ { "还没有收藏——在列表里按 F 收藏", "No favorites yet. Press F on a game to add it." },
    /* S_EMPTY_ALL      */ { "rom/ 里没有卡带——放进去后按 R 重扫", "No ROMs in rom/. Add some, then press R." },
    /* S_EMPTY_SEARCH   */ { "没有匹配的游戏（退格删除关键词）", "No match (Backspace to erase)" },
    /* S_STATUS_HOME    */ { "按 Enter 启动；R 重扫 rom/", "Enter to play; R to rescan rom/" },
    /* S_ROW_THEME      */ { "主题颜色（可调）",   "Theme color" },
    /* S_ROW_BAR        */ { "显示顶部栏",         "Show top bar" },
    /* S_ROW_HUD        */ { "帧率/掉帧 HUD",      "FPS / drop HUD" },
    /* S_ROW_CHEATPAGE  */ { "金手指面板",         "Cheat panel" },
    /* S_ROW_ANIM       */ { "动画时长（ms）",     "Animation (ms)" },
    /* S_ROW_ELASTIC    */ { "弹性动画（回弹）",   "Springy easing" },
    /* S_ROW_SCALE      */ { "缩放模式",           "Scale mode" },
    /* S_ROW_FILTER     */ { "画面滤波",           "Video filter" },
    /* S_ROW_SCANLINE   */ { "扫描线",             "Scanlines" },
    /* S_ROW_SLOT       */ { "即时存档槽",         "Save slot" },
    /* S_ROW_AUTOSAVE   */ { "退出时自动存档",     "Autosave on exit" },
    /* S_ROW_SAVE_DISP  */ { "保存显示设置",       "Save display cfg" },
    /* S_ROW_LOAD_DISP  */ { "重载显示设置",       "Reload display cfg" },
    /* S_ROW_LANG       */ { "语言 / Language",    "Language / 语言" },
    /* S_ON             */ { "开",                 "On" },
    /* S_OFF            */ { "关",                 "Off" },
    /* S_NOT_FAV        */ { "未收藏",             "Not favorite" },
    /* S_FAV            */ { "* 已收藏",           "* Favorite" },
    /* S_OPEN_THEME     */ { "打开 theme.json",    "Open theme.json" },
    /* S_SCALE_INT      */ { "整数倍（居中留黑）",  "Integer (letterbox)" },
    /* S_SCALE_FIT      */ { "拉伸铺满",           "Stretch to fill" },
    /* S_FILTER_NEAR    */ { "最近邻（像素锐利）",  "Nearest (sharp pixels)" },
    /* S_FILTER_LINEAR  */ { "双线性",             "Bilinear" },
    /* S_WRITE_DISP     */ { "写入 display.json",  "Write display.json" },
    /* S_READ_DISP      */ { "从 display.json 读回", "Read back display.json" },
    /* S_SLOT_FMT       */ { "槽 %d/%d（F6 存 F7 读）", "Slot %d/%d (F6/F7)" },
    /* S_ANIM_FMT       */ { "%d ms（←→ 调）",   "%d ms (←→)" },
    /* S_SCANLINE_OFF   */ { "关（←→ 开启）",     "Off (←→)" },
    /* S_ROW_LAYOUT     */ { "屏幕布局（双屏）",   "Screen layout" },
    /* S_LAYOUT_UP      */ { "上下",               "Top + bottom" },
    /* S_LAYOUT_TOP     */ { "仅上",               "Top only" },
    /* S_LAYOUT_BOTTOM  */ { "仅下",               "Bottom only" },
    /* S_SCALE_COVER    */ { "自适应铺满（裁边）",  "Adaptive fill (crop)" },
    /* S_ROW_FULLSCREEN */ { "全屏（Ctrl+F11）",    "Fullscreen (Ctrl+F11)" },
    /* S_ROW_BORDERLESS */ { "无边框窗口",          "Borderless window" },
    /* S_ROW_ROTATE     */ { "旋转",               "Rotation" },
    /* S_ROW_MIRROR     */ { "水平镜像",            "Horizontal mirror" },
    /* S_FILTER_SHARP   */ { "锐化（提亮边缘）",    "Sharpen (edges)" },
    /* S_ROW_SCANSTYLE  */ { "扫描线样式",          "Scanline style" },
    /* S_SCAN_LINE      */ { "横线",               "Lines" },
    /* S_SCAN_GRID      */ { "栅格",               "Grid" },
    /* S_ROW_BRIGHT     */ { "亮度",               "Brightness" },
    /* S_ROW_CONTRAST   */ { "对比度",             "Contrast" },
    /* S_ROW_SAT        */ { "饱和度",             "Saturation" },
    /* S_ROW_FPSLIMIT   */ { "帧率限制",           "Frame limit" },
    /* S_FPS_UNLIMITED  */ { "不限",               "Unlimited" },
    /* S_ROW_VSYNC      */ { "垂直同步（vsync）",  "VSync" },
    /* S_ROW_MOUSETOUCH */ { "鼠标当触摸",          "Mouse as touch" },
    /* S_ROW_BURST      */ { "连拍（每 N 帧）",      "Burst every N frames" },
    /* S_ROW_AVOFFSET   */ { "音视频偏移（ms）",    "AV offset (ms)" },
    /* S_ROW_FRAMESTATS  */ { "画面统计 HUD（调试）", "Frame stats HUD" },
    /* S_ROW_PRESET      */ { "显示预设",            "Display preset" },
    /* S_ROW_RESET       */ { "恢复默认显示设置",    "Reset display cfg" },
    /* S_RESET_HINT      */ { "Enter 确认",          "Press Enter" },
    /* S_BURST_OFF      */ { "关",                 "Off" },
    /* S_ROW_NDSHD      */ { "NDS 高清渲染",         "NDS HD render" },
};

static Lang g_lang = LANG_ZH;

// 逐条预算（英文 ASCII 在 512px 画布上的安全字节数）：
//   短标签 24 / 行名 28 / 开关值 20 / 提示条与空态 80 / 应用标题 40
static const int kBudget[S_COUNT] = {
    40,                // S_APP_TITLE
    24, 20, 24, 16, 20,// S_LIBRARY..S_GAMES_UNIT
    24, 24, 20, 24, 24,// S_SETTINGS..S_RESUME
    24, 24, 24, 28, 28, 24,   // S_SAVE_STATE..S_QUIT
    80, 80, 80, 80,    // 四条提示
    80, 80, 80, 48, 40,// 四条空态 + 主界面状态行
    28, 24, 24, 24, 24, 24,     // 设置行 6 条
    28, 24, 24, 24, 24,         // 设置行 5 条
    28, 28, 24,                 // 保存/重载/语言
    16, 16, 20, 20,             // 开/关/未收藏/已收藏
    32, 36, 24, 40, 20,         // 打开主题/整数倍/拉伸/最近邻/双线性
    36, 44, 40, 24, 24,          // 写 display/读 display/槽格式/动画格式/扫描线关
    28, 20, 12, 16,              // 屏幕布局行名 + 上下/仅上/仅下三个取值
    28,                          // 自适应铺满（裁边）
    28, 24,                      // 全屏 / 无边框
    24, 28,                      // 旋转 / 水平镜像
    28,                          // 锐化
    28, 20, 16,                  // 扫描线样式 / 横线 / 栅格
    24, 24, 24,                  // 亮度 / 对比度 / 饱和度
    28, 16, 28,                  // 帧率限制 / 不限 / vsync
    28,                          // 鼠标当触摸
    28, 16,                      // 连拍 / 关
    28,                          // 音视频偏移
    28,                          // 画面统计 HUD
    24,                          // 显示预设
    32, 20,                      // 恢复默认 / 提示
    28                           // NDS 高清渲染
};

// 系统默认：中文系统用中文，其余英文（Windows 上判定一次即可）
static Lang SystemDefault()
{
#ifdef _WIN32
    // 用 GetUserDefaultUILanguage 的低 10 位判主语言（0x04 = 中文）
    typedef unsigned short (__stdcall *PFN_GUDUIL)();
    static PFN_GUDUIL fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE h = GetModuleHandleA("kernel32.dll");
        if (h) fn = (PFN_GUDUIL)GetProcAddress(h, "GetUserDefaultUILanguage");
    }
    if (fn) {
        const unsigned short langId = fn();
        if ((langId & 0x3FF) == 0x04) return LANG_ZH;   // 中文（简/繁）
        return LANG_EN;
    }
#endif
    return LANG_ZH;
}

Lang I18nLang() { return g_lang; }
void I18nSetLang(Lang l)
{
    if (l != LANG_ZH && l != LANG_EN) l = LANG_ZH;
    g_lang = l;
}
const char* I18nName(Lang l) { return (l == LANG_EN) ? "English" : "中文"; }
int I18nBudget(StrId id) { return (id >= 0 && id < S_COUNT) ? kBudget[id] : 0; }

const char* TIn(StrId id, Lang l)
{
    if (id < 0 || id >= S_COUNT) return "";
    const int li = (l == LANG_EN) ? LANG_EN : LANG_ZH;
    const char* s = kTable[id][li];
    if (s && s[0]) return s;
    return kTable[id][LANG_ZH] ? kTable[id][LANG_ZH] : "";
}

const char* T(StrId id) { return TIn(id, g_lang); }

const char* I18nDefaultPath() { return "i18n.json"; }

bool I18nLoad(const char* path)
{
    g_lang = SystemDefault();                 // 先跟随系统
    FILE* f = fopen(path ? path : I18nDefaultPath(), "rb");
    if (!f) return false;
    char buf[256];
    bool got = false;
    while (fgets(buf, sizeof(buf), f)) {
        const char* p = strstr(buf, "\"lang\"");
        if (!p) continue;
        p = strchr(p, ':');
        if (!p) continue;
        p++;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '0') { g_lang = LANG_ZH; got = true; }
        else if (*p == '1') { g_lang = LANG_EN; got = true; }
    }
    fclose(f);
    return got;
}

bool I18nSave(const char* path)
{
    FILE* f = fopen(path ? path : I18nDefaultPath(), "wb");
    if (!f) return false;
    fprintf(f, "{\n  \"_comment\": \"语言（第 141 轮）。0 = 中文，1 = English\",\n  \"lang\": %d\n}\n",
            (int)g_lang);
    fclose(f);
    return true;
}

// ★ 第 299 轮：覆盖检查
int I18nMissingCount(std::vector<int>* ids)
{
    int n = 0;
    for (int i = 0; i < (int)S_COUNT; i++) {
        const char* zh = kTable[i][LANG_ZH];
        const char* en = kTable[i][LANG_EN];
        if (!zh || !*zh || !en || !*en) {
            n++;
            if (ids) ids->push_back(i);
        }
    }
    return n;
}

int I18nOverBudgetCount(std::vector<int>* ids)
{
    int n = 0;
    for (int i = 0; i < (int)S_COUNT; i++) {
        const char* en = kTable[i][LANG_EN];
        if (!en || !*en) continue;
        if ((int)strlen(en) > I18nBudget((StrId)i)) {
            n++;
            if (ids) ids->push_back(i);
        }
    }
    return n;
}

const char* I18nIdName(StrId id)
{
    // 名称表按枚举顺序维护成本太高（每加一条都要改两处），这里给稳定编号：
    // 清单里出现 "S#123" 时按 i18n.h 的枚举顺序数即可。
    static char buf[32];
    snprintf(buf, sizeof(buf), "S#%d", (int)id);
    return buf;
}
