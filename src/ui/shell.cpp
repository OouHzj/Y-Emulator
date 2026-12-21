// ============================================================================
// shell.cpp —— iOS 风格外壳自绘（GDI）
//   设计要点（对齐用户偏好）：圆角卡片 / 大留白 / 深色 iOS 配色 / 缓动动画；
//   金手指面板走 **hack/终端美学**（等宽绿、方括号、扫描线感），由主题的 `mono` 色驱动。
// ============================================================================
#include "shell.h"
#include "i18n.h"   // ★ 第 141 轮：界面文字走字符串表
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>   // ★ 第 248 轮：封面像素缓存

static inline COLORREF C(uint32_t rgb) { return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
static inline uint32_t Mix(uint32_t a, uint32_t b, float t)
{
    if (t < 0) t = 0; if (t > 1) t = 1;
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    return (uint32_t)(((int)(ar + (br - ar) * t) << 16) | ((int)(ag + (bg - ag) * t) << 8) | (int)(ab + (bb - ab) * t));
}

// 圆角矩形（GDI：RoundRect + 同色画笔/画刷）
static void RR(HDC dc, int x, int y, int w, int h, int r, uint32_t fill, uint32_t border = 0, bool hasBorder = false)
{
    HBRUSH br = CreateSolidBrush(C(fill));
    HPEN   pn = CreatePen(PS_SOLID, 1, hasBorder ? C(border) : C(fill));
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pn);
    ::RoundRect(dc, x, y, x + w, y + h, r * 2, r * 2);   // Win32 原生（已改名避开重载歧义）
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(br); DeleteObject(pn);
}

// align: 0=左 1=中 2=右（旧调用传 true/false ⇒ 仍等价于 1/0，语义不变）
// boxH：文字盒高度（GDI DrawText 在盒内垂直居中 ⇒ 必须显式给盒高才能与条带对齐）
static void TextUtf8(HDC dc, int x, int y, const char* s, uint32_t rgb, const wchar_t* font, int size,
                     int weight = FW_NORMAL, int align = 0, int maxW = 0, int boxH = 40)
{
    if (!s || !*s) return;
    int wn = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (wn <= 0) return;
    wchar_t* w = new wchar_t[wn + 1];
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, wn + 1);
    HFONT f = CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, font);
    HGDIOBJ of = SelectObject(dc, f);
    SetTextColor(dc, C(rgb));
    SetBkMode(dc, TRANSPARENT);
    UINT fmt = DT_SINGLELINE | DT_VCENTER;
    if (maxW > x && align == 0) fmt |= DT_END_ELLIPSIS;
    if (align == 1) fmt |= DT_CENTER; else if (align == 2) fmt |= DT_RIGHT;
    RECT rc = { x, y, (maxW > 0) ? maxW : (x + 600), y + boxH };
    DrawTextW(dc, w, -1, &rc, fmt);
    SelectObject(dc, of); DeleteObject(f); delete[] w;
}

// ★ 第 248 轮：读我们自己写的 32bpp BMP（封面用）；只支持 BI_RGB/32bpp，读不到返回 false
struct CoverBmp { int w = 0, h = 0; std::vector<uint32_t> px; };
static bool LoadCoverBmp(const char* path, CoverBmp* out)
{
    if (!path || !*path || !out) return false;
    // ★ 第 248 轮：中文路径必须走宽字符打开（ANSI fopen 在这里必失败）
    wchar_t wpath[1024];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024) <= 0) return false;
    FILE* f = _wfopen(wpath, L"rb");
    if (!f) return false;
    unsigned char hdr[54];
    if (fread(hdr, 1, 54, f) != 54 || hdr[0] != 'B' || hdr[1] != 'M') { fclose(f); return false; }
    const int w = *(int*)(hdr + 18), hh = *(int*)(hdr + 22);
    const int bpp = *(unsigned short*)(hdr + 28);
    const uint32_t off = *(uint32_t*)(hdr + 10);
    if (w <= 0 || hh == 0 || bpp != 32 || w > 1024 || abs(hh) > 1024) { fclose(f); return false; }
    const int h = abs(hh);
    out->w = w; out->h = h; out->px.assign((size_t)w * h, 0);
    if (fseek(f, (long)off, SEEK_SET) != 0) { fclose(f); return false; }
    std::vector<uint8_t> row((size_t)w * 4);
    for (int y = 0; y < h; y++) {
        if (fread(row.data(), 1, row.size(), f) != row.size()) { fclose(f); return false; }
        const int dy = (hh > 0) ? (h - 1 - y) : y;      // 正高度 = 自下而上
        for (int x = 0; x < w; x++) {
            const uint8_t b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2];
            out->px[(size_t)dy * w + x] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
        }
    }
    fclose(f);
    return true;
}

// 封面缓存（按路径缓存，避免每帧读盘）；最多 32 条
struct CoverCacheEntry { std::string path; CoverBmp bmp; bool loaded = false; };
static CoverCacheEntry g_coverCache[32];
static int g_coverCacheN = 0;

static const CoverBmp* GetCover(const char* path)
{
    if (!path || !*path) return nullptr;
    for (int i = 0; i < g_coverCacheN; i++)
        if (g_coverCache[i].path == path) return g_coverCache[i].loaded ? &g_coverCache[i].bmp : nullptr;
    if (g_coverCacheN >= 32) g_coverCacheN = 0;          // 简单清空（封面数量远小于 32 也可能被误清，可接受）
    CoverCacheEntry& e = g_coverCache[g_coverCacheN++];
    e.path = path;
    e.bmp = CoverBmp();
    e.loaded = LoadCoverBmp(path, &e.bmp);
    return e.loaded ? &e.bmp : nullptr;
}

// iOS 风格开关
static void Switch(HDC dc, int x, int y, int w, int h, bool on, const Theme& th)
{
    uint32_t track = on ? th.good : 0x3A3F47;
    RR(dc, x, y, w, h, h / 2, track);
    int k = h - 6;
    int kx = on ? (x + w - k - 3) : (x + 3);
    RR(dc, kx, y + 3, k, k, k / 2, 0xFFFFFF);
}

// ★ 第 241 轮：设置面板一屏能放几行（与下面 ShellDraw 的口径保持一致）
int ShellSettingsVisibleRows(int n)
{
    const int panelH = (int)(768 * 0.62f);
    const int avail = panelH - 74;
    if (n <= 0) return 0;
    int rh = avail / n;
    if (rh > 46) rh = 46;
    if (rh < 30) rh = 30;
    int v = avail / rh;
    if (v < 1) v = 1;
    if (v > n) v = n;
    return v;
}

void ShellDraw(HDC dc, int w, int h, const uint16_t* frame, const ShellState& st)
{
    const Theme& th = st.th ? *st.th : Theme::Def();

    // ---- 1) 双屏画面：256×384 → 2× 放大居中 ----
    if (frame) {
        int dw = 512, dh = 768;
        for (int y = 0; y < dh; y++) {
            const uint16_t* row = frame + (y / 2) * 256;
            for (int x = 0; x < dw; x++) {
                uint16_t px = row[x / 2];
                int r = ((px >> 11) & 31) * 255 / 31, g = ((px >> 5) & 63) * 255 / 63, b = (px & 31) * 255 / 31;
                SetPixelV(dc, x, y, RGB(r, g, b));
            }
        }
    }

    int W = 512, H = 768;   // 逻辑尺寸（与客户区一致）
    (void)w; (void)h;

    // ---- 2) 顶部栏（iOS 大标题 + 右侧状态；半透明深色） ----
    if (th.showBar) {
        RR(dc, 8, 8, W - 16, th.barH, th.radiusSm, Mix(th.card, 0x000000, 0.35f));
        // ★ 第 238 轮修正：原来 HUD 与 status 都从 W-300 起右对齐 ⇒ 两条字**叠在一起**
        //   （截图里 "62.ABCJ 掉 1" 就是这么来的）。现在：右侧固定 250px 只给 HUD，
        //   标题在剩下的区域里裁切，status 不再画在这一行。
        const int hudW = 250;
        const int titleMax = W - 16 - hudW - 10;
        TextUtf8(dc, th.pad + 6, 8, th.title.c_str(), th.text, L"Microsoft YaHei UI",
                 th.fontSize + 2, FW_SEMIBOLD, 0, titleMax, th.barH);
        if (th.showFps && st.fps > 0) {
            // ★ 第 127 轮：HUD 除了 fps，还给出"掉帧数 + 本帧仿真耗时"——
            //   只有 fps 时看不出"卡在哪"：是模拟太慢，还是渲染/上屏拖的。
            char b[64];
            if (st.dropFrames > 0 || st.emuMs > 0.f)
                snprintf(b, sizeof(b), "%.1f fps · 掉 %d · %.1f ms", st.fps, st.dropFrames, st.emuMs);
            else
                snprintf(b, sizeof(b), "%.1f fps", st.fps);
            TextUtf8(dc, W - hudW, 8, b, th.textDim, L"Consolas", th.fontSize - 2, FW_NORMAL, 2, W - 16, th.barH);
        }
    }

    // ---- 3) 底部帮助条 ----
    if (st.showHelp) {
        RR(dc, 8, H - 34, W - 16, 26, th.radiusSm, Mix(th.card, 0x000000, 0.35f));
        TextUtf8(dc, th.pad, H - 34, T(S_PANEL_HINT),
                 th.textDim, L"Microsoft YaHei UI", th.fontSize - 3, FW_NORMAL, 0, 0, 26);
    }

    // ---- 4) 面板（滑出式 sheet；动画由 panelT 驱动） ----
    if (st.page == PAGE_NONE || st.panelT <= 0.001f) return;
    float t = EaseApply(th.easing, st.panelT);
    int panelH = (int)(H * 0.62f);
    int py = H - (int)(panelH * t);              // 从底部滑入
    uint32_t sheet = Mix(th.bg, 0x000000, 0.15f);

    RR(dc, 10, py, W - 20, panelH + 40, th.radius, sheet);
    // 抓手
    RR(dc, W / 2 - 22, py + 8, 44, 5, 2, 0x4A505A);

    const char* title = (st.page == PAGE_SETTINGS) ? T(S_SETTINGS) : (st.page == PAGE_CHEATS ? T(S_CHEATS) : T(S_ABOUT));
    bool hack = (st.page == PAGE_CHEATS);
    TextUtf8(dc, th.pad + 8, py + 20, title, hack ? th.mono : th.text,
             hack ? L"Consolas" : L"Microsoft YaHei UI", th.fontSize + 4, FW_SEMIBOLD);

    int rowY = py + 66, rowH = 46;
    if (st.page == PAGE_SETTINGS) {
        // ★ 第 127 轮：行表由调用方给（名字/取值/开关），行高按行数自适应，
        //   这样加设置项**不需要再改这个文件**，也不会出现"两处索引对不上"的错位。
        const int n = (st.setRows && st.setCount > 0) ? st.setCount : 0;
        int rh = rowH;
        if (n > 0) {
            const int avail = panelH - 74;
            rh = avail / n;
            if (rh > rowH) rh = rowH;
            if (rh < 30)  rh = 30;
        }
        // ★ 第 241 轮：设置项已经多到一屏放不下（26+ 行），改为**滚动窗口**：
        //   只画 setTop 起的 visible 行，行高固定 30；底部显示 "当前行/总数"。
        const int visible = ShellSettingsVisibleRows(n);
        int top = st.setTop;
        if (top < 0) top = 0;
        if (top > n - visible) top = (n > visible) ? (n - visible) : 0;
        for (int vi = 0; vi < visible && top + vi < n; vi++) {
            const int i = top + vi;
            const SettingsRow& r = st.setRows[i];
            bool sel = (i == st.sel);
            uint32_t c = sel ? Mix(th.card, th.accent, 0.30f) : th.card;
            if (!r.editable) c = Mix(th.card, 0x000000, 0.35f);
            RR(dc, th.pad, rowY + vi * rh, W - th.pad * 2, rh - 6, th.radiusSm, c);
            if (sel) RR(dc, th.pad, rowY + vi * rh + 5, 4, rh - 16, 2, th.accent);   // 选中：强调色左条
            int rby = rowY + vi * rh, rbh = rh - 6;
            TextUtf8(dc, th.pad + 14, rby, r.name, r.editable ? th.text : th.textDim,
                     L"Microsoft YaHei UI", th.fontSize, FW_NORMAL, 0, 0, rbh);
            if (r.isSwitch) {
                Switch(dc, W - th.pad - 62, rowY + vi * rh + 6, 48, 22, r.on, th);
            } else if (r.value[0]) {
                TextUtf8(dc, W - th.pad - 380, rby, r.value, th.textDim, L"Consolas",
                         th.fontSize - 1, FW_NORMAL, 2, W - th.pad - 16, rbh);
            }
        }
        if (st.setQuery && st.setQuery[0]) {   // ★ 第 251 轮：检索关键词显示在面板右上
            char q[64];
            snprintf(q, sizeof(q), "/%s", st.setQuery);
            TextUtf8(dc, W - th.pad - 200, py + 20, q, th.warn, L"Consolas",
                     th.fontSize - 3, FW_NORMAL, 2, W - th.pad - 8, 20);
        }
        if (n > visible) {
            char ind[32];
            snprintf(ind, sizeof(ind), "%d/%d", st.sel + 1, n);
            TextUtf8(dc, W - th.pad - 120, rowY + visible * rh - 4, ind, th.textDim,
                     L"Consolas", th.fontSize - 3, FW_NORMAL, 2, W - th.pad, 20);
        }
    } else if (st.page == PAGE_SLOTS) {
        // ★ 第 291 轮：即时存档槽位（5 槽：有没有、多大、什么时候）
        RR(dc, th.pad, rowY, W - th.pad * 2, panelH - 100, th.radiusSm, th.card);
        TextUtf8(dc, th.pad + 12, rowY + 6, st.slotInfo && st.slotInfo[0] ? st.slotInfo : "即时存档槽",
                 th.text, L"Microsoft YaHei UI", th.fontSize - 1, FW_NORMAL, 0, W - th.pad - 12, 24);
        for (int i = 0; i < st.slotCount && i < 8; i++) {
            TextUtf8(dc, th.pad + 14, rowY + 36 + i * 28, st.slotLines[i] ? st.slotLines[i] : "",
                     th.text, L"Consolas", th.fontSize - 1, FW_NORMAL, 0, W - th.pad - 14, 24);
        }
        TextUtf8(dc, th.pad + 12, rowY + panelH - 126, "^v 选择 · Enter 载入 · S 存到该槽 · Esc 关闭",
                 th.textDim, L"Microsoft YaHei UI", th.fontSize - 3, FW_NORMAL, 0, 0, 22);
    } else if (st.page == PAGE_LOGVIEW) {
        // ★ 第 283 轮：日志查看器（等宽、暗底，逐行）
        RR(dc, th.pad, rowY, W - th.pad * 2, panelH - 100, th.radiusSm, 0x0A0F0C);
        char hd[256];
        snprintf(hd, sizeof(hd), "> 日志  %s", (st.logInfo && st.logInfo[0]) ? st.logInfo : "");
        TextUtf8(dc, th.pad + 10, rowY + 4, hd, th.mono, L"Consolas", th.fontSize - 2, FW_NORMAL, 0, W - th.pad - 10, 22);
        for (int i = 0; i < st.logLineCount && i < 24; i++) {
            const char* ln = st.logLines[i] ? st.logLines[i] : "";
            TextUtf8(dc, th.pad + 10, rowY + 28 + i * 20, ln, th.mono,
                     L"Consolas", th.fontSize - 4, FW_NORMAL, 0, W - th.pad - 10, 18);
        }
        TextUtf8(dc, th.pad + 10, rowY + panelH - 126, "^v 滚动 · C 复制当前行 · Del 清空 · Esc 关闭", th.textDim,
                 L"Consolas", th.fontSize - 3, FW_NORMAL, 0, 0, 22);
    } else if (st.page == PAGE_CHEATS) {
        // hack/终端美学：等宽绿 + 扫描线背景
        RR(dc, th.pad, rowY, W - th.pad * 2, panelH - 100, th.radiusSm, 0x0A0F0C);
        for (int y = rowY + 2; y < rowY + panelH - 100 - 2; y += 4) {   // 扫描线
            HPEN pn = CreatePen(PS_SOLID, 1, RGB(0x10, 0x1A, 0x14));
            HGDIOBJ op = SelectObject(dc, pn);
            MoveToEx(dc, th.pad + 2, y, nullptr); LineTo(dc, W - th.pad - 2, y);
            SelectObject(dc, op); DeleteObject(pn);
        }
        // ★ 第 68 轮：视图切换表头（常用 / 全部）——"功能完整但 UI 只展示常用项"
        {
            char hd[160];
            // ★ 第 131 轮：检索态优先显示关键词与匹配数（表头只有一个位置，检索时说明"我在过滤"更重要）
            if (st.cheatSearching || (st.cheatQuery && st.cheatQuery[0]))
                snprintf(hd, sizeof(hd), "> 检索: %s%s   匹配 %d 条", st.cheatQuery ? st.cheatQuery : "",
                         st.cheatSearching ? "_" : "", st.cheatCount);
            else
            {
                if (st.cheatConflicts > 0)   // ★ 第 252 轮：冲突提醒（只提示，不阻拦）
                    snprintf(hd, sizeof(hd), "> %s [%s]  冲突 %d", st.cheatSource, st.cheatGameCode, st.cheatConflicts);
                else
                    snprintf(hd, sizeof(hd), "> %s [%s]", st.cheatSource, st.cheatGameCode);
            }
            TextUtf8(dc, th.pad + 10, rowY + 4, hd, th.mono, L"Consolas", th.fontSize - 1, FW_NORMAL, 0, 0, 24);
            const char* tabs[2] = { "常用", "全部" };
            bool act[2] = { st.viewMode == 0, st.viewMode == 1 };
            char tb[2][32];
            snprintf(tb[0], sizeof(tb[0]), "常用 %d", st.favTotal);
            snprintf(tb[1], sizeof(tb[1]), "全部 %d", st.allTotal ? st.allTotal : st.cheatCount);
            int tw[2] = { 96, 96 };
            int tx = W - th.pad - 10 - (tw[0] + tw[1] + 6);
            for (int t = 0; t < 2; t++) {
                uint32_t bg = act[t] ? Mix(th.card, th.mono, 0.22f) : Mix(th.card, 0x000000, 0.30f);
                RR(dc, tx, rowY + 4, tw[t], 24, 6, bg, act[t] ? th.mono : th.card, act[t]);
                TextUtf8(dc, tx, rowY + 4, tb[t], act[t] ? th.mono : th.textDim, L"Microsoft YaHei UI",
                         th.fontSize - 2, FW_NORMAL, 1, tx + tw[t], 24);
                tx += tw[t] + 6;
            }
            (void)tabs;
        }
        int n = st.cheatCount > 12 ? 12 : st.cheatCount;
        for (int i = 0; i < n; i++) {
            int yy = rowY + 30 + i * 26;
            char line[160];
            snprintf(line, sizeof(line), "%s [%s] %s %-26s", (i == st.sel) ? ">" : " ", st.cheatOn[i] ? "x" : " ",
                     st.cheatFav[i] ? "*" : " ",                       // ★ 第 68 轮：* = 常用
                     (st.cheatNames[i] && *st.cheatNames[i]) ? st.cheatNames[i] : "(未命名)");
            TextUtf8(dc, th.pad + 12, yy, line, st.cheatOn[i] ? 0x8CFFB0 : th.mono, L"Consolas", th.fontSize - 1, FW_NORMAL, 0, 0, 22);
        }
        // ★ 第 277 轮：导入面板（覆盖条目列表区）
        if (st.cheatImportOpen) {
            int ph = panelH - 140;
            RR(dc, th.pad + 8, rowY + 26, W - th.pad * 2 - 16, ph, th.radiusSm, 0x06090B, th.mono, true);
            TextUtf8(dc, th.pad + 18, rowY + 32, "导入金手指（^v 选择 · Enter 导入 · Esc 取消）",
                     th.mono, L"Consolas", th.fontSize - 2, FW_NORMAL, 0, 0, 22);
            if (st.cheatImportCount <= 0) {
                TextUtf8(dc, th.pad + 18, rowY + 62, "cheats/ 下没有可导入的 .txt（放 !名称 或 AR 文本）",
                         th.textDim, L"Consolas", th.fontSize - 2, FW_NORMAL, 0, 0, 22);
            }
            const int vis = (ph - 60) / 24;
            const int top = st.cheatImportTop;
            for (int i = top; i < st.cheatImportCount && i < top + vis; i++) {
                char line[192];
                snprintf(line, sizeof(line), "%s %-22s %s", (i == st.cheatImportSel) ? ">" : " ",
                         (st.cheatImportNames[i] && *st.cheatImportNames[i]) ? st.cheatImportNames[i] : "(无名)",
                         (st.cheatImportInfo[i] && *st.cheatImportInfo[i]) ? st.cheatImportInfo[i] : "");
                uint32_t col = st.cheatImportDup[i] ? th.textDim : th.mono;
                TextUtf8(dc, th.pad + 18, rowY + 58 + (i - top) * 24, line, col,
                         L"Consolas", th.fontSize - 2, FW_NORMAL, 0, 0, 22);
            }
        } else {
        char foot[128];
        snprintf(foot, sizeof(foot), "  %d // %s", st.cheatCount, T(S_CHEAT_HINT));
        TextUtf8(dc, th.pad + 10, rowY + panelH - 126, foot, th.textDim, L"Consolas", th.fontSize - 3, FW_NORMAL, 0, 0, 24);
        if (st.cheatConflicts > 0 && st.cheatConflictShort && st.cheatConflictShort[0])
            TextUtf8(dc, th.pad + 10, rowY + panelH - 104, st.cheatConflictShort, 0xFFB060,
                     L"Consolas", th.fontSize - 3, FW_NORMAL, 0, 0, 20);
        if (st.cheatEditing)
            TextUtf8(dc, th.pad + 10, rowY + panelH - 82, st.cheatEditBuf, 0x8CFFB0,
                     L"Consolas", th.fontSize - 2, FW_NORMAL, 0, 0, 20);
        if (st.cheatToast && st.cheatToast[0])
            TextUtf8(dc, th.pad + 10, rowY + panelH - 60, st.cheatToast, th.mono,
                     L"Consolas", th.fontSize - 3, FW_NORMAL, 0, 0, 20);
        }   // ★ 第 277 轮：导入面板 / 条目列表二选一
    } else {
        RR(dc, th.pad, rowY, W - th.pad * 2, 120, th.radiusSm, th.card);
        TextUtf8(dc, th.pad + 14, rowY + 10, "自研 NDS 模拟器 · 第 65 轮外壳", th.text, L"Microsoft YaHei UI", th.fontSize);
        TextUtf8(dc, th.pad + 14, rowY + 40, "UI 主题数据驱动（theme.json）· 迁移 Qt6 QML 时替换绘制层", th.textDim, L"Microsoft YaHei UI", th.fontSize - 2, FW_NORMAL, 0, 0, 28);
    }
}

// ============================================================================
const uint32_t* HomeCoverPixels(const char* path, int& w, int& h)
{
    const CoverBmp* image = GetCover(path);
    if (!image) return nullptr;
    w = image->w;
    h = image->h;
    return image->px.data();
}

// ============================================================================
// OverlayDraw —— ★ 第 135 轮：游戏内覆盖层（暂停菜单）
//   与主界面/面板的区别：它**盖在游戏画面上**（整块压暗但不清黑），玩家能看见暂停的那一帧。
//   卡片居中、行高固定、危险操作（返回主界面/退出）用 warn 色，避免误触。
// ============================================================================
void OverlayDraw(HDC dc, int w, int h, const OverlayState& st)
{
    if (DrawModernOverlay(dc, w, h, st)) return;
    const Theme& th = st.th ? *st.th : Theme::Def();
    const int W = 512, H = 768;
    (void)w; (void)h;

    // 1) 背景压暗：**由调用方对画布像素折半**（比隔行填充干净得多，不会看着像扫描线）。
    //    st.dim 只在调用方拿不到像素时才用——那时用隔行填充近似。
    if (st.dim) {
        HBRUSH dm = CreateSolidBrush(RGB(0x0A, 0x0D, 0x12));
        for (int y = 0; y < H; y += 2) { RECT r = { 0, y, W, y + 1 }; FillRect(dc, &r, dm); }
        DeleteObject(dm);
    }

    // 2) 居中卡片
    const int cardW = 360, rowH = 44;
    const int n = st.rowCount > 0 ? st.rowCount : 0;
    const int cardH = 96 + n * rowH + 16;
    const int cx = (W - cardW) / 2, cy = (H - cardH) / 2;
    RR(dc, cx, cy, cardW, cardH, th.radius, Mix(th.card, 0x000000, 0.10f), th.accent, true);

    // ★ 第 249 轮：存档缩略图（当前槽，128×96；画在卡片上方，读档前能看见"这是哪一帧"）
    if (const CoverBmp* cv = GetCover(st.thumb)) {
        const int tw = 128, thh = 96;
        const int tx = (W - tw) / 2, ty = cy - thh - 12;
        if (ty > 8) {
            RR(dc, tx - 3, ty - 3, tw + 6, thh + 6, 6, Mix(th.card, 0x000000, 0.35f));
            for (int y2 = 0; y2 < thh; y2++) {
                for (int x2 = 0; x2 < tw; x2++) {
                    const int sx2 = x2 * cv->w / tw, sy2 = y2 * cv->h / thh;
                    const uint32_t c = cv->px[(size_t)sy2 * cv->w + sx2];
                    SetPixelV(dc, tx + x2, ty + y2, RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
                }
            }
        }
    }

    // 3) 标题与副标题
    TextUtf8(dc, cx + 24, cy + 16, st.title ? st.title : T(S_PAUSED), th.text,
             L"Microsoft YaHei UI", th.fontSize + 6, FW_SEMIBOLD, 0, 0, 34);
    if (st.sub && st.sub[0])
        TextUtf8(dc, cx + 24, cy + 50, st.sub, th.textDim, L"Consolas", th.fontSize - 3, FW_NORMAL, 0, 0, 24);

    // 4) 行
    for (int i = 0; i < n; i++) {
        const OverlayRow& r = st.rows[i];
        const bool sel = (i == st.sel);
        const int y = cy + 84 + i * rowH;
        RR(dc, cx + 16, y, cardW - 32, rowH - 8, th.radiusSm,
           sel ? Mix(th.card, th.accent, 0.32f) : Mix(th.card, 0x000000, 0.18f));
        if (sel) RR(dc, cx + 16, y + 5, 4, rowH - 18, 2, th.accent);
        uint32_t col = !r.enabled ? th.textDim : (r.danger ? th.bad : th.text);
        TextUtf8(dc, cx + 34, y, r.name, col, L"Microsoft YaHei UI", th.fontSize, FW_NORMAL, 0, 0, rowH - 8);
        if (r.value[0])
            TextUtf8(dc, cx + 34, y, r.value, th.textDim, L"Consolas", th.fontSize - 2, FW_NORMAL,
                     2, cx + cardW - 40, rowH - 8);
    }

    // 5) 底部提示
    TextUtf8(dc, cx + 24, cy + cardH - 34, T(S_OVERLAY_HINT),
             th.textDim, L"Microsoft YaHei UI", th.fontSize - 4, FW_NORMAL, 0, 0, 26);
}
// ============================================================================
// ThemeEditDraw —— ★ 第 142 轮：主题编辑器
//   每行左边一个色块（让人"看得见颜色"而不是只看到 #RRGGBB），右边是十六进制值。
//   动作行（恢复默认/保存/返回）rgb = 0xFFFFFFFF ⇒ 不画色块。
// ============================================================================
void ThemeEditDraw(HDC dc, int w, int h, const ThemeEditState& st)
{
    const Theme& th = st.th ? *st.th : Theme::Def();
    const int W = 512, H = 768;
    (void)w; (void)h;

    HBRUSH bg = CreateSolidBrush(RGB((th.bg >> 16) & 0xFF, (th.bg >> 8) & 0xFF, th.bg & 0xFF));
    RECT rc = { 0, 0, W, H };
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    TextUtf8(dc, th.pad, 28, "主题颜色", th.text, L"Microsoft YaHei UI", 30, FW_SEMIBOLD, 0, 0, 44);
    TextUtf8(dc, th.pad, 76, st.hint ? st.hint : "", th.textDim, L"Microsoft YaHei UI",
             th.fontSize - 3, FW_NORMAL, 0, W - th.pad, 24);

    const int listTop = 112, rowH = 56;
    for (int i = 0; i < st.rowCount; i++) {
        const ThemeRow& r = st.rows[i];
        const bool sel = (i == st.sel);
        const int y = listTop + i * rowH;
        RR(dc, th.pad, y, W - th.pad * 2, rowH - 8, th.radiusSm, sel ? Mix(th.card, th.accent, 0.30f) : th.card);
        if (sel) RR(dc, th.pad, y + 6, 4, rowH - 20, 2, th.accent);
        int tx = th.pad + 16;
        if (r.rgb != 0xFFFFFFFFu) {
            // 色块（带一圈细边框，深色系也能看清边界）
            RR(dc, tx, y + 8, 28, rowH - 24, 6, r.rgb, Mix(th.text, th.card, 0.35f), true);
            tx += 40;
        }
        TextUtf8(dc, tx, y + 2, r.name, th.text, L"Microsoft YaHei UI", th.fontSize, FW_NORMAL, 0, 0, rowH - 10);
        if (r.value[0])
            TextUtf8(dc, tx, y + 2, r.value, th.textDim, L"Consolas", th.fontSize - 2, FW_NORMAL,
                     2, W - th.pad - 20, rowH - 10);
    }

    RR(dc, 8, H - 40, W - 16, 32, th.radiusSm, Mix(th.card, 0x000000, 0.35f));
    TextUtf8(dc, th.pad, H - 40, "↑↓ 选字段   ←→ 调色相   Enter 提亮   Backspace 还原此字段   S 保存   Esc 返回",
             th.textDim, L"Microsoft YaHei UI", th.fontSize - 3, FW_NORMAL, 0, 0, 32);
}