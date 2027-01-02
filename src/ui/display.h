// ============================================================================
// display.h —— 显示设置与缩放（★ 第 126 轮）
//
//   用户要求："界面/动画参考 iOS 但别类似、尽可能简洁；有足够的自由度，
//              颜色、功能等可调整、启用或禁用"。
//   本模块负责**画面呈现**这一层的自由度，全部可关闭：
//     · mode     ：拉伸铺满 / 整数倍（居中留黑）—— 整数倍是复古像素的默认取向
//     · filter   ：最近邻 / 双线性
//     · scanline ：0–90% 扫描线（隔**源行**压暗，与缩放倍率无关，换倍率不会跑相位）
//
//   ★ 为什么做成纯函数：显示设置最容易出"看着差不多"的模糊问题（半点采样、边界错一行、
//     扫描线相位随窗口大小跳动）。这里全部用定点的整数运算，并把拟合矩形/采样/压暗
//     拆成可以直接逐像素断言的函数，配 `--display-exam` 考卷（见 src/main.cpp）。
//
//   ★ 两级缩放的分工（重要，别搞混）：
//     1) 核画面 → 逻辑画布 512×768：**像素精确**摆放（按布局矩形取整数倍并居中；
//        单屏核铺满画布，NDS 双屏按上下/仅上/仅下分区），这一级不做任何平滑，
//        保证画布里的游戏像素就是原像素或整数倍。
//     2) 逻辑画布 → 窗口客户区：本模块的 DisplayBlit。整数倍模式在这里生效，
//        所以窗口放大 k 倍时，游戏像素恰好是 k 倍（NDS 再叠上第 1 级的 2×）。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>

struct DisplayConfig {
    int  mode     = 1;      // 0 = 拉伸铺满(contain) 1 = 整数倍 2 = 自适应铺满(cover，裁边)
    int  filter   = 0;      // 0 = 最近邻, 1 = 双线性
    int  scanline = 0;      // 0..90（%）：隔源行压暗强度，0 = 关
    // ★ 第 222 轮：NDS 双屏布局 0=上下 1=仅上 2=仅下（单屏核忽略）
    int  screenLayout = 0;
    // NDS 双屏输出倍率（1=原生，2–6=边缘自适应放大，3D 光栅最高 3×）
    int  ndsHdScale = 1;
    // ★ 第 232 轮：旋转 0/1/2/3 = 0°/90°/180°/270°（顺时针）；mirror = 水平镜像
    int  rotate = 0;
    int  mirror = 0;
    // ★ 第 234 轮：扫描线样式 0=横线（隔源行）1=栅格（隔行+隔列）
    int  scanStyle = 0;
    // ★ 第 238b 轮：鼠标当触摸（下屏点击/拖拽/长按；可关）
    int  mouseTouch = 1;
    // ★ 第 239 轮：连拍（每 N 帧存一张 PNG；0 = 关）
    int  burstEvery = 0;
    // ★ 第 243 轮：音视频偏移（ms，-200..200，步长 10；正 = 音频延后）
    int  avOffsetMs = 0;
    // ★ 第 244 轮：画面统计 HUD（非黑%/颜色数/哈希），调试用，可关
    int  frameStats = 0;
    // ★ 第 236 轮：帧率限制（0=不限 60/120/144）与 vsync（0/1）
    int  fpsLimit = 0;
    int  vsync = 0;
    // ★ 第 235 轮：色彩调整（-100..100，全 0 = 关，逐像素定点运算）
    int  brightness = 0;
    int  contrast   = 0;
    int  saturation = 0;

    // JSON 风格的极简配置（与 theme.json 同风格，便于人手改）
    bool Load(const char* path);
    bool Save(const char* path) const;
    static const char* DefaultPath();          // 与 exe 同目录的 display.json
    std::string Describe() const;              // 日志用一行摘要
};

// 把 sw×sh 的画面摆进 dw×dh 的居中矩形。
// mode=1 时倍率为不小于 1 的整数；mode=0 时取能放下的最大倍率（可为小数）；
// mode=2（★ 第 229 轮）为 cover：保比例取能盖住目标的倍率，溢出部分由 DisplayBlit 裁掉。
void DisplayFitRect(int sw, int sh, int dw, int dh, const DisplayConfig& c,
                    int* ox, int* oy, int* ow, int* oh);

// 最近邻/双线性采样一个像素（fx,fy 为源坐标，可为小数；越界按边缘钳制）。
// 导出它是因为考卷要对"半点采样"做逐值断言，而不是只看整图。
uint32_t DisplaySample(const uint32_t* src, int sw, int sh, int filter,
                       int fx16, int fy16);

// ★ 第 233 轮：锐化（filter=2）—— 5×中心减 4 邻点（[0,-1,0;-1,5,-1;0,-1,0]），按边缘钳制。
//   只在整数源坐标上取点，保证同输入同输出；用于"双线性太糊、最近邻太硬"的中间档。
uint32_t DisplaySharpPixel(const uint32_t* src, int sw, int sh, int x, int y);

// ★ 第 245 轮：显示预设（0=自定义 1=掌机 2=电视 3=像素风 4=竖屏）
// ★ 第 289 轮：扩到 6 套（5=护眼 6=高对比）；kDisplayPresetCount 是"最后一个预设编号"
constexpr int kDisplayPresetCount = 8;
int  DisplayNextPreset(int cur);
void DisplayApplyPreset(DisplayConfig* c, int preset);
const char* DisplayPresetName(int preset);

// ★ 第 423 轮：每套预设一句话说明（面板/日志用；自定义返回空串）
const char* DisplayPresetHint(int preset);

// ★ 第 244 轮：画面统计（纯函数，考卷可断言）
struct FrameStatsInfo {
    int nonBlackPct = 0;      // 非黑像素占比（0..100）
    int colors = 0;           // 不同颜色数（上限 4096，超过按 4096 计）
    uint32_t hash = 0;        // FNV-1a
};
void DisplayFrameStats(const uint32_t* px, int w, int h, FrameStatsInfo* out);

// ★ 第 376 轮：画面统计的**分项成本**（只在 --perf-bench 里用，别在游戏循环里调）。
//   为什么需要：融合循环一次跑完三件事，看不出"贵在哪"——想优化只能靠猜。
//   这里用三条独立循环**分别**只做一件事，得到比例；合计仍以融合循环的实测为准
//  （三条循环各自都要完整读一遍像素，缓存行为与融合循环不同，所以不能直接相加当总成本）。
struct FrameStatsCost {
    double hashMs = 0.0;      // 只算 FNV-1a 哈希
    double nonBlackMs = 0.0;  // 只数非黑像素
    double colorMs = 0.0;     // 只做颜色去重（含 16384 槽表清零）
};
void DisplayFrameStatsParts(const uint32_t* px, int w, int h, FrameStatsCost* out, int iters);

// ★ 第 243 轮：音视频偏移步进（-200..200，步长 10，端点回绕）
int DisplayNextAvOffset(int cur, int dir);

// ★ 第 239 轮：连拍间隔循环 0 → 30 → 60 → 120 → 300 → 0
int DisplayNextBurst(int cur);

// ★ 第 237 轮：DPI 百分比（96dpi = 100%），用于窗口默认尺寸与日志；纯函数便于断言
int DisplayDpiPercent(int dpi);

// ★ 第 236 轮：帧率限制循环与周期（纯函数，统计考卷可断言）
int DisplayNextFpsLimit(int cur);       // 0 → 60 → 120 → 144 → 0
int DisplayFrameIntervalMs(int fpsLimit);  // 0 = 不限（返回 0），否则 1000/fps

// ★ 第 235 轮：色彩调整（-100..100，全 0 = 恒等）
//   顺序固定：饱和度 → 对比度 → 亮度；全部整数运算，逐像素可断言。
uint32_t DisplayAdjustColor(uint32_t px, int brightness, int contrast, int saturation);
//   三个滑杆的循环步进（设置面板 ←→）：-100..100，步长 10，到端回绕
int DisplayNextColorStep(int cur, int dir);

// ★ 第 233 轮：滤波循环 0（最近邻）→ 1（双线性）→ 2（锐化）→ 0
int DisplayNextFilter(int cur);

// ★ 第 234 轮：扫描线样式与强度曲线
//   style：0 = 横线（隔源行压暗），1 = 栅格（隔行 + 隔列）
int  DisplayNextScanStyle(int cur);
//   强度曲线：0..90 的滑杆值 → 实际压暗百分比。低段更柔和（二次缓入），端点保持不变，
//   这样"滑一点点就有变化"但不会一上来就压成黑条。
int  DisplayScanlineStrength(int slider);

// 把 src(sw×sh) 缩放画到 dst(dw×dh) 的居中矩形内；矩形外一律填黑。
// src/dst 均为 0x00RRGGBB、行主序、自上而下。
void DisplayBlit(const uint32_t* src, int sw, int sh,
                 uint32_t* dst, int dw, int dh, const DisplayConfig& c);

// 直通 RGB565 → XRGB8888 呈现（使用融合 64K 查表 + 仅清黑边 + 最近邻/双线性/锐化 + 可选扫描线/栅格）。
// lcdMode: 0=原始, 1=AGB-001 GBA LCD, 2=CGB-001 GBC LCD。
void DisplayBlitRgb565Direct(uint32_t* dst, int dstW, int dstH,
                             const uint16_t* src, int srcW, int srcH,
                             const DisplayConfig& c, int lcdMode = 0);

// ★ 第 223 轮：按 NDS 双屏布局算出"每个屏在画布里的摆放矩形"（纯函数，便于考卷断言）。
//   layout：0=上下 1=仅上 2=仅下；out[i] = {x,y,w,h}，不可见时 w=h=0。
//   单屏核（screenCount==1）一律铺满画布，不受 layout 影响。
void DisplayLayoutRects(int screenCount, int layout, int cw, int ch, int out[2][4]);

// ★ 第 226 轮：布局循环（F3 用）0→1→2→0；非法输入回到 0。
int DisplayNextLayout(int cur);

// ★ 第 227 轮：布局的短名（日志与 Describe 共用，避免两处各写一套字面量）
const char* DisplayLayoutName(int layout);

// ★ 第 232 轮：旋转/镜像
//   rotate 0/1/2/3 = 0°/90°/180°/270°（顺时针）；90/270 时宽高互换。
int  DisplayNextRotate(int cur);
void DisplayRotateSize(int rotate, int w, int h, int* rw, int* rh);
//   把"旋转+镜像后的画面坐标"反推回逻辑画布坐标（触摸/鼠标用）
void DisplayRotatePointToCanvas(int rotate, int mirror, int cw, int ch,
                                int x, int y, int* cx, int* cy);

// ★ 第 229 轮：缩放模式循环 0（拉伸铺满）→ 1（整数倍）→ 2（自适应裁边）→ 0；非法输入归 0
int DisplayNextMode(int cur);

// ★ 第 227 轮：把一屏画面按**整数倍**摆进布局矩形并居中（纯函数，考卷可逐值断言）。
//   rect = {x,y,w,h} 来自 DisplayLayoutRects；out = 实际落点；scale = 整数倍
//   （0 表示源比矩形还大，走等比兜底）。空矩形 ⇒ out 全 0、scale=0。
void DisplayPlaceScreen(int sw, int sh, const int rect[4], int out[4], int* scale);

// 单屏核在**上半个逻辑画布**（512×384）里的 1× 居中位置（不缩放、不变形）。
// 这是"游戏像素在画布里就是原像素"的唯一保证点：只要这条成立，窗口再按整数倍放大，
// 用户看到的就一定是 k 倍的原像素（★ 第 126 轮修掉了原来"压进 256×192 再放大"的变形路径）。
void DisplayCanvasRect(int sw, int sh, int* ox, int* oy, int* ow, int* oh);

// ★ 第 228 轮：客户区坐标 → 逻辑画布坐标（DisplayBlit 的逆变换）。
//   false = 落在黑边上（或窗口尺寸非法），调用方应当把触摸当作"抬起"。
bool DisplayClientToCanvas(int cw, int ch, int wx, int wy, const DisplayConfig& c,
                           int* cx, int* cy);

// ★ 第 228 轮：画布坐标 → 某块屏的源像素坐标（按当前布局矩形 + 整数倍居中反推）。
//   false = 不在任何可见屏上（例如「仅上」时点到下屏位置）。screen 返回屏号（0/1）。
bool DisplayCanvasToScreen(int screenCount, int layout, int sw, int sh,
                           int cx, int cy, int* screen, int* sx, int* sy);
// ★ 第 290 轮：输入映射可视化 —— 一次给出"客户端 → 画布 → (屏号, 屏内像素)"
struct InputMapInfo {
    bool inCanvas = false;   // 落在画布区域内
    int  cx = 0, cy = 0;     // 画布坐标
    int  screen = -1;        // -1 = 不在任何屏幕内
    int  sx = 0, sy = 0;     // 屏内像素（超出屏范围时不做钳制）
};
InputMapInfo DisplayMapInput(int cw, int ch, int wx, int wy, const DisplayConfig& c,
                             int screenCount, int layout, int sw, int sh);

// 按强度把颜色压暗（scanline 用）：每通道 v*(100-pct)/100。
uint32_t DisplayDarken(uint32_t px, int pct);

// ============================================================================
// ★ 第 230 轮：窗口几何记忆（window.json）
//   目的：关掉再开，窗口还在原来的位置/大小（用户明确要"有自由度"，窗口位置也是自由度）。
//   口径：
//     · 存的是**窗口外框**（不是客户区），最大化只存"还原后的矩形" + 一个标志；
//     · 读回时夹到 320×240 .. 8192×8192；位置离谱（比如显示器拔掉了留下的坐标）判为无效，
//       交给系统用默认位置，避免窗口开在屏幕外面找不回来。
// ============================================================================
struct WindowConfig {
    int  x = 0, y = 0, w = 512, h = 768;
    int  maximized = 0;
    int  librarySort = 1;           // 0 title / 1 recent / 2 play count
    int  libraryArt = 0;            // opt-in artwork for launches from the library
    int  borderless = 0;             // ★ 第 231 轮：无边框窗口（与全屏独立）
    int  dpi = 96;                   // ★ 第 237b 轮：保存时的系统 dpi（用于升级后按比例换算窗口尺寸）
    bool valid = false;              // 文件存在且至少读到了可用的 w/h
    bool posUsable = false;          // x/y 是否可信（显示器拔掉/坐标离谱时为 false）

    void ClampToUsable();            // 夹尺寸；位置不合理时把 posUsable 置 false
    bool Load(const char* path);
    bool Save(const char* path) const;
    static const char* DefaultPath(); // "window.json"
};
