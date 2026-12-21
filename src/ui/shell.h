// ============================================================================
// shell.h —— iOS 风格外壳（自绘；主题驱动；GDI 实现）
//   · `ShellDraw(HDC, …)`：把外壳叠加到已绘制好的双屏画面之上（512×768 逻辑尺寸）。
//   · 面板动画：`panelT ∈ [0,1]`（0=收起、1=展开），调用方按主题 animMs/easing 推进。
//   · `--ui-shot`：用内存 DC 离屏渲染同一套绘制代码并导出 BMP ⇒ **无需真实窗口即可验收 UI**。
//   ★ 迁移说明：绘制层与主题数据完全解耦（只读 Theme），换 Qt6 QML 时替换本文件即可。
// ============================================================================
#pragma once
#include <cstdint>
#include <windows.h>
#include "theme.h"
#include "home_layout.h"

enum ShellPage { PAGE_NONE = 0, PAGE_SETTINGS = 1, PAGE_CHEATS = 2, PAGE_ABOUT = 3, PAGE_HOME = 4, PAGE_OVERLAY = 5, PAGE_THEME = 6, PAGE_LOGVIEW = 7, PAGE_SLOTS = 8 };

// ★ 第 142 轮：主题编辑器一行（颜色行带色块，动作行没有）
struct ThemeRow {
    const char* name = "";
    char value[32] = {};
    unsigned rgb = 0;        // 颜色行：色块颜色；0xFFFFFFFF = 不画色块（动作行）
};
struct ThemeEditState {
    const Theme* th = nullptr;
    int sel = 0;
    const ThemeRow* rows = nullptr;
    int rowCount = 0;
    const char* hint = "";
};

// ★ 第 135 轮：游戏内覆盖层（暂停菜单）。与主界面不同，它是**盖在游戏画面上**的一张居中卡片，
//   所以玩家还能看见当前画面；打开时主循环暂停推进（见 main.cpp 的 ShouldPauseGame）。
struct OverlayRow {
    const char* name = "";
    char value[32] = {};        // 右侧附注（如"槽 2"）
    bool danger = false;        // 危险操作（退出/返回主界面）画强调红
    bool enabled = true;
};

struct OverlayState {
    const Theme* th = nullptr;
    int  sel = 0;
    const OverlayRow* rows = nullptr;
    int  rowCount = 0;
    bool dim = true;            // 是否由绘制层压暗背景（调用方已自行折半时应传 false）
    const char* title = "已暂停";
    const char* sub = "";       // 例如 "nds · 牧场物语精灵驿站 · 第 1234 帧"
    const char* thumb = nullptr; // ★ 第 249 轮：当前槽的存档缩略图 BMP（不存在则不画）
};

// ★ 第 134 轮：主界面（全屏）一行 = 一个游戏。绘制层只负责画，数据由调用方按游戏库填。
struct HomeRow {
    const char* title = "";
    const char* core = "";
    const char* sub = "";        // Last played date, or empty
    const char* tags = "";
    int plays = 0;
    int scene = 0;
    int hdTiles = 0;
    int hdTileW = 0;
    bool running = false;
    const char* cover = nullptr; // ★ 第 248 轮：封面 BMP 路径（不存在则只画文字）
    bool favorite = false;
    bool missing = false;        // 文件不在了（画暗色，启动会失败）
};

// A borrowed view of the cached local BMP. Ownership remains in shell.cpp.
const uint32_t* HomeCoverPixels(const char* path, int& w, int& h);

struct SettingsRow;
struct HomeState {
    bool artEnabled = false;
    bool settings = false;
    int group = 0, option = 0;
    const SettingsRow* options[HomeLayout::settingRows] = {};
    const Theme* th = nullptr;
    int  tab = 0;                // 0=最近 1=收藏 2=全部
    const char* query = "";
    bool searching = false;
    int  sel = 0, top = 0;
    const HomeRow* rows = nullptr;
    int  rowCount = 0;           // rows holds only this page, starting at top
    int  matches = 0;
    int  totalGames = 0;
    int  hover = HomeNone;
    int  previousHover = -1;    // -1 requests a full redraw
    int  sort = 0;
    const char* platform = "";
    int  tabCounts[3] = {};
    const char* status = "";
    // ★ 第 281 轮：标签面板（G 键）
    bool tagOpen = false;
    const char* tagTitle = "";
    int  tagSel = 0;
    int  tagCount = 0;
    const char* tagNames[16] = {};
    bool tagOn[16] = {};
};

// ★ 第 127 轮：设置行改成**数据驱动**。
//   原来是"shell.cpp 里写死 6 个名字/取值 + main.cpp 里 switch(row) 一一对应"，
//   两边索引必须手工对齐——加一行要同时改两处，错位一行就等于改错一项设置。
//   现在调用方给出行表（名字/取值文本/是否开关/开关状态），shell 只负责画。
struct SettingsRow {
    const char* name = "";
    char value[32] = {};
    bool isSwitch = false;      // 是开关 ⇒ 右侧画拨动开关；否则画取值文本
    bool on = false;
    bool editable = true;       // 不可编辑的行画暗色
};

struct ShellState {
    const Theme* th = nullptr;
    ShellPage page = PAGE_NONE;
    float  panelT = 0.f;                 // 展开动画进度
    int    sel = 0;                      // 当前选中行
    // ★ 第 127 轮：设置行（由调用方构建，见 main.cpp 的 BuildSettingsRows）
    const SettingsRow* setRows = nullptr;
    int    setCount = 0;
    int    setTop = 0;               // ★ 第 241 轮：设置列表首行（滚动窗口）
    const char* setQuery = "";      // ★ 第 251 轮：设置检索关键词（显示在面板右上）
    // ★ 第 127 轮：帧率/掉帧/仿真耗时（HUD 显示 + 退出时进日志）
    float  emuMs = 0.f;                  // 本帧仿真耗时（ms）
    int    dropFrames = 0;               // 累计掉帧（没赶上帧间隔）
    int    cheatCount = 0;               // 金手指面板：条目数（= 当前视图下的条数）
    int    cheatConflicts = 0;           // ★ 第 252 轮：已启用条目写同一地址的冲突数
    const char* cheatNames[24] = {};     // 条目名（UTF-8；由调用方提供）
    bool   cheatOn[24] = {};             // 条目开关状态
    bool   cheatFav[24] = {};            // ★ 第 68 轮：条目是否"常用"（收藏）
    int    viewMode = 1;                 // ★ 第 68 轮：0 = 常用视图，1 = 全部
    int    favTotal = 0;                 // ★ 第 68 轮：收藏总数（表头显示用）
    int    allTotal = 0;                 // ★ 第 68 轮：全部条目数（表头显示用）
    const char* cheatSource = "cheats.db";   // ★ 第 74 轮：条目**来源**（表头不许说谎：dat / 记忆库 / 无库）
    const char* cheatGameCode = "????";      // ★ 第 74 轮：4 字游戏码（取自当前游戏，不再硬编码）
    const char* cheatQuery = "";             // ★ 第 131 轮：检索关键词（空 = 未检索）
    bool   cheatSearching = false;           // ★ 第 131 轮：是否处于检索输入态
    // ★ 第 283 轮：日志查看器（L 键）
    int  logLineCount = 0;
    int  logTop = 0;
    const char* logLines[24] = {};
    const char* logInfo = "";      // "共 N 行 · 第 a-b 行 · 过滤: 全部"
    // ★ 第 291 轮：即时存档槽位面板（F8）
    int  slotCount = 0;
    const char* slotLines[8] = {};
    const char* slotInfo = "";
    // ★ 第 277 轮：导入面板（I 键）
    bool   cheatImportOpen = false;
    int    cheatImportCount = 0;
    int    cheatImportSel = 0;
    int    cheatImportTop = 0;
    const char* cheatImportNames[16] = {};   // 文件名
    const char* cheatImportInfo[16] = {};    // "ar 2条/3行 +2 重复0"
    bool   cheatImportDup[16] = {};          // 整份文件都是重复（灰显）
    // ★ 第 278 轮：条目编辑（E 改名 / C 改码）与冲突提示行
    bool   cheatEditing = false;
    const char* cheatEditWhat = "";          // "改名" / "改码"
    const char* cheatEditBuf = "";
    const char* cheatConflictShort = "";     // 底栏冲突提示（空 = 无冲突）
    const char* cheatToast = "";             // 一次性操作反馈（导入/导出/删除）
    float  fps = 0.f;
    const char* status = "";
    bool   showHelp = false;             // 底部帮助条
};

// 逻辑画布 512×768（与窗口客户区一致）；frame256x384 = 256×384 的 RGB565 双屏缓冲
// ★ 第 241 轮：设置面板一屏能放几行（与 ShellDraw 的行高口径一致，供调用方做滚动）
int ShellSettingsVisibleRows(int n);

void ShellDraw(HDC dc, int w, int h, const uint16_t* frame256x384, const ShellState& st);

// ★ 第 134 轮：全屏主界面（最近/收藏/全部 + 检索）。与 ShellDraw 同风格，但是整屏而不是底部 sheet。
void HomeDraw(HDC dc, int w, int h, const HomeState& st);

// ★ 第 135 轮：游戏内覆盖层（暂停菜单）。半透明压暗 + 居中卡片，游戏画面仍可见。
void OverlayDraw(HDC dc, int w, int h, const OverlayState& st);

// R1910: 与桌面游戏库统一视觉语言的现代抗锯齿高清顶栏与暂停覆盖层（GDI+）
void DrawHdTopBar(HDC dc, int cw, int barH, int uiScale, const Theme& th,
                  const char* title, float fps, int dropFrames,
                  int ndsScale, int packTiles, int matchedPixels);
bool DrawModernOverlay(HDC dc, int w, int h, const OverlayState& st);

// ★ 第 142 轮：主题编辑器（全屏列表：8 个颜色 + 恢复默认/保存/返回）
void ThemeEditDraw(HDC dc, int w, int h, const ThemeEditState& st);
