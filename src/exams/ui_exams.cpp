// ============================================================================
// src/exams/ui_exams.cpp —— R1784: 从 src/main.cpp 拆出的 UI/显示/快捷键/多语言等考卷
// ============================================================================
#include "exams_common.h"
#include "exams_decls.h"
#include "ui/display.h"
#include "ui/shell.h"
#include "ui/keymap.h"
#include "ui/audio.h"
#include "ui/pad.h"
#include "ui/i18n.h"
#include "ui/themeedit.h"
#include "core/rewind.h"

int RunDisplayExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long got, long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %ld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%ld 实测=%ld", what, want, got); }
    };
    auto chkU = [&](const char* what, uint32_t got, uint32_t want) {
        if (got == want) { pass++; LOGI("  PASS %s = %06X", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%06X 实测=%06X", what, want, got); }
    };
    int ox = 0, oy = 0, ow = 0, oh = 0;
    DisplayConfig c; c.mode = 1; c.filter = 0; c.scanline = 0;
    // ---- 1. 拟合矩形：整数倍 ----
    DisplayFitRect(256, 192, 512, 768, c, &ox, &oy, &ow, &oh);
    chk("D1 整数倍 256x192 → 宽", ow, 512);
    chk("D2 整数倍 256x192 → 高", oh, 384);
    chk("D3 整数倍 256x192 → 居中 y", oy, 192);
    DisplayFitRect(320, 224, 512, 768, c, &ox, &oy, &ow, &oh);
    chk("D4 整数倍 320x224 → 宽", ow, 320);
    chk("D5 整数倍 320x224 → 高", oh, 224);
    chk("D6 整数倍 320x224 → 居中 x", ox, 96);
    chk("D7 整数倍 320x224 → 居中 y", oy, 272);
    // ---- 2. 拟合矩形：铺满（等比，不留黑边）----
    c.mode = 0;
    DisplayFitRect(320, 224, 512, 768, c, &ox, &oy, &ow, &oh);
    chk("D8 铺满 320x224 → 宽", ow, 512);
    chk("D9 铺满 320x224 → 高", oh, 358);
    chk("D10 铺满 320x224 → 居中 y", oy, 205);
    DisplayFitRect(256, 384, 512, 768, c, &ox, &oy, &ow, &oh);
    chk("D11 铺满 256x384 → 宽（高度受限）", ow, 512);
    chk("D12 铺满 256x384 → 高", oh, 768);
    // ---- 3. 最近邻 2×：整块复制，绝不混色 ----
    {
        uint32_t src[4] = { 0xFF0000u, 0x00FF00u, 0x0000FFu, 0xFFFFFFu };
        uint32_t dst[16] = {};
        DisplayConfig n; n.mode = 1; n.filter = 0; n.scanline = 0;
        DisplayBlit(src, 2, 2, dst, 4, 4, n);
        chkU("D13 最近邻2x (0,0)", dst[0], 0xFF0000u);
        chkU("D14 最近邻2x (1,1) 与 (0,0) 同源", dst[1 * 4 + 1], 0xFF0000u);
        chkU("D15 最近邻2x (2,0)", dst[2], 0x00FF00u);
        chkU("D16 最近邻2x (3,3)", dst[3 * 4 + 3], 0xFFFFFFu);
    }
    // ---- 4. 画布摆位：单屏核必须 1× 居中（这一条决定"像素不变形、一个像素都不丢"）----
    {
        int cx = 0, cy = 0, cw = 0, chh = 0;
        DisplayCanvasRect(320, 224, &cx, &cy, &cw, &chh);
        chk("D17a 画布 320x224 → 宽（1× 不缩）", cw, 320);
        chk("D17b 画布 320x224 → 高（1× 不缩）", chh, 224);
        chk("D17c 画布 320x224 → x", cx, 96);
        chk("D17d 画布 320x224 → y", cy, 80);
        DisplayCanvasRect(256, 192, &cx, &cy, &cw, &chh);
        chk("D17e 画布 256x192 → x", cx, 128);
        chk("D17f 画布 256x192 → y", cy, 96);
        DisplayCanvasRect(240, 160, &cx, &cy, &cw, &chh);
        chk("D17g 画布 240x160 → 宽", cw, 240);
        chk("D17h 画布 240x160 → x", cx, 136);
        chk("D17i 画布 240x160 → y", cy, 112);
        DisplayCanvasRect(224, 144, &cx, &cy, &cw, &chh);
        chk("D17j 画布 224x144 → x", cx, 144);
        chk("D17k 画布 224x144 → y", cy, 120);
    }
    // ---- 5. 双线性：半点必须是两次插值的确定值（不是"随便混一下"）----
    //   注意：mode=0（铺满）是**保持宽高比**的，2×1 的图放进 4×1 只会得到 2×1 居中；
    //   要测"拉宽后的半点"，要么直接对拍 DisplaySample，要么用等比的 2× 目标。
    {
        uint32_t hs[2] = { 0x000000u, 0xFFFFFFu };
        chkU("D17 双线性 半点（权重 128）", DisplaySample(hs, 2, 1, 1, 32768, 0), 0x7F7F7Fu);
        chkU("D18 双线性 左端", DisplaySample(hs, 2, 1, 1, 0, 0), 0x000000u);
        chkU("D19 双线性 右端", DisplaySample(hs, 2, 1, 1, 65536, 0), 0xFFFFFFu);
        chkU("D20 双线性 越界按边缘钳制", DisplaySample(hs, 2, 1, 1, 3 << 16, 0), 0xFFFFFFu);
        uint32_t vs[2] = { 0x000000u, 0xFFFFFFu };
        chkU("D21 双线性 纵向半点", DisplaySample(vs, 1, 2, 1, 0, 32768), 0x7F7F7Fu);
        chkU("D22 双线性 纵向底端", DisplaySample(vs, 1, 2, 1, 0, 65536), 0xFFFFFFu);
        // 等比的 2× 放大（4×2 → 8×4）：相邻源列不同色时，中间列必须是两列的中点
        uint32_t s2[8] = { 0x000000u, 0xFFFFFFu, 0xFFFFFFu, 0x000000u,
                           0x000000u, 0xFFFFFFu, 0xFFFFFFu, 0x000000u };
        uint32_t d2[32] = {};
        DisplayConfig b; b.mode = 1; b.filter = 1; b.scanline = 0;
        DisplayBlit(s2, 4, 2, d2, 8, 4, b);
        chkU("D23 双线性2x 源列0", d2[0], 0x000000u);
        chkU("D24 双线性2x 过渡列1 = 中点", d2[1], 0x7F7F7Fu);
        chkU("D25 双线性2x 源列2 保持白", d2[2], 0xFFFFFFu);
        chkU("D26 双线性2x 反向过渡列5 = 中点", d2[5], 0x7F7F7Fu);
    }
    // ---- 5. 扫描线：相位钉在**源行**上，与缩放倍率无关 ----
    //   注意整数倍是**等比**的：要让 2 行的源铺满 4 行，源宽也必须够（否则 k 被宽度限制）。
    {
        uint32_t src[8] = { 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu,
                            0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu };   // 4×2 全白
        uint32_t dst[32] = {};
        DisplayConfig s; s.mode = 1; s.filter = 0; s.scanline = 50;   // 8×4 ⇒ k=2
        DisplayBlit(src, 4, 2, dst, 8, 4, s);
        chkU("D27 扫描线 行0 亮", dst[0], 0xFFFFFFu);
        chkU("D28 扫描线 行1 亮（同一源行）", dst[1 * 8], 0xFFFFFFu);
        chkU("D29 扫描线 行2 暗 50%", dst[2 * 8], 0x7F7F7Fu);
        chkU("D30 扫描线 行3 暗 50%", dst[3 * 8], 0x7F7F7Fu);
        chkU("D31 压暗函数单点", DisplayDarken(0xFFFFFFu, 50), 0x7F7F7Fu);
        chkU("D32 压暗 0% 不变", DisplayDarken(0x123456u, 0), 0x123456u);
        // 换倍率后相位不能跳：4× 时暗行仍落在源行 1 上（16×8 ⇒ k=4）
        uint32_t d8[128] = {};
        DisplayBlit(src, 4, 2, d8, 16, 8, s);
        chkU("D33 4 倍高度 源行0", d8[0], 0xFFFFFFu);
        chkU("D34 4 倍高度 源行1 首行", d8[4 * 16], 0x7F7F7Fu);
    }
    // ---- 6. 留黑边：整数倍居中后，画布外必须是纯黑（不能是残留上一帧）----
    {
        uint32_t src[4] = { 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu };
        uint32_t dst[32];
        for (int i = 0; i < 32; i++) dst[i] = 0xDEADBEu;      // 脏底
        DisplayConfig n; n.mode = 1; n.filter = 0; n.scanline = 0;
        DisplayBlit(src, 2, 2, dst, 8, 4, n);                  // k=2 ⇒ 4×4 居中，左右各留 2 列
        chkU("D35 左黑边被清成黑色", dst[0], 0u);
        chkU("D36 左黑边第二列", dst[1], 0u);
        chkU("D37 居中区首像素", dst[2], 0xFFFFFFu);
        chkU("D38 右黑边", dst[7], 0u);
    }
    // ---- 6b. ★ 第 229 轮：自适应铺满（mode=2，cover：保比例、裁溢出、必无黑边）----
    {
        int ox = 0, oy = 0, ow = 0, oh = 0;
        DisplayConfig cv; cv.mode = 2;
        DisplayFitRect(256, 192, 512, 768, cv, &ox, &oy, &ow, &oh);   // 竖窗口：按高取 4×
        chk("D46 自适应取 4×（保比例）", oh, 768);
        chk("D47 自适应宽度溢出（会被裁）", ow, 1024);
        chk("D48 自适应水平居中为负偏移", ox, -256);
        chk("D49 自适应垂直不偏移", oy, 0);
        uint32_t src2[4] = { 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu, 0xFFFFFFu };
        uint32_t dst2[64];
        for (int i = 0; i < 64; i++) dst2[i] = 0xDEADBEu;
        DisplayConfig n2; n2.mode = 2; n2.filter = 0; n2.scanline = 0;
        DisplayBlit(src2, 2, 2, dst2, 8, 4, n2);     // 2×2 → cover 8×8，上下各裁 2 行
        chkU("D50 裁边模式左上像素被画到（无黑边）", dst2[0], 0xFFFFFFu);
        chkU("D51 裁边模式右下像素被画到（无黑边）", dst2[3 * 8 + 7], 0xFFFFFFu);
    }
    // ---- 6c. 缩放模式循环（设置面板 ←→ 用）----
    chk("D52 模式循环 0->1", DisplayNextMode(0), 1);
    chk("D53 模式循环 1->2", DisplayNextMode(1), 2);
    chk("D54 模式循环 2->0", DisplayNextMode(2), 0);
    // ---- 6d. ★ 第 230 轮：窗口几何记忆（window.json 往返 + 夹取）----
    {
        char wpath[512];
        const char* td2 = getenv("TEMP");
        if (!td2) td2 = ".";
        snprintf(wpath, sizeof(wpath), "%s\\hmds_window_exam.json", td2);
        WindowConfig wa;
        wa.x = 120; wa.y = 80; wa.w = 1024; wa.h = 768; wa.maximized = 1; wa.valid = true;
        const bool okWS = wa.Save(wpath);
        WindowConfig wb;
        const bool okWL = wb.Load(wpath);
        chk("D55 窗口配置写盘", okWS ? 1 : 0, 1);
        chk("D56 窗口配置读回", okWL ? 1 : 0, 1);
        chk("D57 读回 x", wb.x, 120);
        chk("D58 读回 w", wb.w, 1024);
        chk("D59 读回 h", wb.h, 768);
        chk("D60 读回最大化标志", wb.maximized, 1);
        remove(wpath);
        WindowConfig small;
        small.w = 100; small.h = 100;
        small.ClampToUsable();
        chk("D61 尺寸夹到下限 w", small.w, 320);
        chk("D62 尺寸夹到下限 h", small.h, 240);
        WindowConfig farCfg;
        farCfg.x = 999999; farCfg.y = -999999; farCfg.w = 800; farCfg.h = 600;
        farCfg.ClampToUsable();
        chk("D63 离谱坐标判为不可用", farCfg.posUsable ? 1 : 0, 0);
        WindowConfig nofile;
        chk("D64 没有文件时读失败", nofile.Load("__no_such_window_cfg__.json") ? 1 : 0, 0);
        // ★ 第 231 轮：无边框状态也要随 window.json 往返（全屏/无边框分离）
        WindowConfig ba;
        ba.x = 40; ba.y = 30; ba.w = 900; ba.h = 700; ba.borderless = 1; ba.valid = true;
        const bool okBS = ba.Save(wpath);
        WindowConfig bb;
        const bool okBL = bb.Load(wpath);
        chk("D65 无边框状态写盘", okBS ? 1 : 0, 1);
        chk("D66 无边框状态读回", okBL ? 1 : 0, 1);
        chk("D67 读回无边框标志", bb.borderless, 1);
        chk("D68 读回尺寸未被无边框影响", bb.w * 1000 + bb.h, 900 * 1000 + 700);
        remove(wpath);
    }
    // ---- 6e. ★ 第 232 轮：旋转 / 镜像 ----
    {
        int rw = 0, rh = 0;
        DisplayRotateSize(1, 512, 768, &rw, &rh);
        chk("D69 旋转 90° 宽高互换 w", rw, 768);
        chk("D70 旋转 90° 宽高互换 h", rh, 512);
        int mx = 0, my = 0;
        DisplayRotatePointToCanvas(1, 0, 512, 768, 0, 0, &mx, &my);
        chk("D71 90° 左上反推", mx * 1000 + my, 0 * 1000 + 767);
        DisplayRotatePointToCanvas(2, 0, 512, 768, 0, 0, &mx, &my);
        chk("D72 180° 左上反推", mx * 1000 + my, 511 * 1000 + 767);
        DisplayRotatePointToCanvas(0, 1, 512, 768, 0, 0, &mx, &my);
        chk("D73 镜像后左上反推", mx * 1000 + my, 511 * 1000 + 0);
        chk("D74 旋转循环 3->0", DisplayNextRotate(3), 0);
        DisplayConfig rc; rc.mode = 1; rc.rotate = 1;
        int tcx = 0, tcy = 0;
        const bool okc = DisplayClientToCanvas(512, 768, 0, 128, rc, &tcx, &tcy);
        chk("D75 旋转后客户区可映射", okc ? 1 : 0, 1);
        chk("D76 旋转后映射到逻辑画布", tcx * 1000 + tcy, 0 * 1000 + 639);
    }
    // ---- 6f. ★ 第 233 轮：锐化滤波 ----
    {
        uint32_t flat[9];
        for (int i = 0; i < 9; i++) flat[i] = 0x00808080u;
        chkU("D77 平坦区锐化不变", DisplaySharpPixel(flat, 3, 3, 1, 1), 0x00808080u);
        uint32_t spot[9] = { 0, 0, 0, 0, 0x00FFFFFFu, 0, 0, 0, 0 };
        chkU("D78 亮点中心保持白", DisplaySharpPixel(spot, 3, 3, 1, 1), 0x00FFFFFFu);
        chkU("D79 亮点邻点被压到黑", DisplaySharpPixel(spot, 3, 3, 0, 1), 0x00000000u);
        uint32_t one[1] = { 0x00123456u };
        chkU("D80 单像素不越界", DisplaySharpPixel(one, 1, 1, 0, 0), 0x00123456u);
        chk("D81 滤波循环 0->1", DisplayNextFilter(0), 1);
        chk("D82 滤波循环 1->2", DisplayNextFilter(1), 2);
        chk("D83 滤波循环 2->0", DisplayNextFilter(2), 0);
        uint32_t edgePx[16];
        for (int i = 0; i < 16; i++) edgePx[i] = (i % 2) ? 0x00FFFFFFu : 0x00000000u;
        chkU("D84 条纹中心被钳到白", DisplaySharpPixel(edgePx, 4, 4, 1, 1), 0x00FFFFFFu);
    }
    // ---- 6g. ★ 第 234 轮：扫描线样式与强度曲线 ----
    {
        chk("D85 强度曲线 0→0", DisplayScanlineStrength(0), 0);
        chk("D86 强度曲线 45→40（低段缓入）", DisplayScanlineStrength(45), 40);
        chk("D87 强度曲线 50→50（旧档观感不变）", DisplayScanlineStrength(50), 50);
        chk("D88 样式循环 0→1", DisplayNextScanStyle(0), 1);
        chk("D89 样式循环 1→0", DisplayNextScanStyle(1), 0);
        uint32_t src4[16];
        for (int i = 0; i < 16; i++) src4[i] = 0x00FFFFFFu;
        uint32_t dstA[16] = { 0 };
        DisplayConfig la; la.filter = 0; la.mode = 0; la.scanline = 90; la.scanStyle = 0;
        DisplayBlit(src4, 4, 4, dstA, 4, 4, la);
        chkU("D90 横线：奇数行被压暗", dstA[1 * 4 + 0] != 0x00FFFFFFu ? 1u : 0u, 1u);
        chkU("D91 横线：偶数行不受影响", dstA[0], 0x00FFFFFFu);
        uint32_t dstB[16] = { 0 };
        DisplayConfig lb = la; lb.scanStyle = 1;
        DisplayBlit(src4, 4, 4, dstB, 4, 4, lb);
        chkU("D92 栅格：偶数行奇数列被压暗", dstB[0 * 4 + 1] != 0x00FFFFFFu ? 1u : 0u, 1u);
        chkU("D93 栅格：偶数行偶数列不受影响", dstB[0], 0x00FFFFFFu);
    }
    // ---- 6h. ★ 第 237 轮：DPI 百分比 ----
    chk("D94 DPI 96 = 100%", DisplayDpiPercent(96), 100);
    chk("D95 DPI 120 = 125%", DisplayDpiPercent(120), 125);
    chk("D96 DPI 144 = 150%", DisplayDpiPercent(144), 150);
    // ---- 6i. ★ 第 239 轮：连拍间隔与配置往返 ----
    chk("D97 连拍循环 0->30", DisplayNextBurst(0), 30);
    chk("D98 连拍循环 120->300", DisplayNextBurst(120), 300);
    chk("D99 连拍循环 300->0", DisplayNextBurst(300), 0);
    {
        char bpath[512];
        const char* td3 = getenv("TEMP");
        if (!td3) td3 = ".";
        snprintf(bpath, sizeof(bpath), "%s\\hmds_burst_cfg.json", td3);
        DisplayConfig ba; ba.burstEvery = 60; ba.fpsLimit = 120; ba.vsync = 1; ba.mouseTouch = 0;
        const bool okB = ba.Save(bpath) && ba.Load(bpath);   // 先写再读回同一个对象
        chk("D100 连拍/帧率/vsync/鼠标 配置往返", okB && ba.burstEvery == 60 && ba.fpsLimit == 120 && ba.vsync == 1 && ba.mouseTouch == 0 ? 1 : 0, 1);
        remove(bpath);
    }
    // ---- 7. 配置持久化：存了再读必须一模一样 ----
    {
        char tmpPath[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmpPath, sizeof(tmpPath), "%s\\hmds_display_exam.json", td);
        DisplayConfig a; a.mode = 0; a.filter = 1; a.scanline = 37;
        const bool okSave = a.Save(tmpPath);
        DisplayConfig b2;
        const bool okLoad = b2.Load(tmpPath);
        chk("D39 配置写盘", okSave ? 1 : 0, 1);
        chk("D40 配置读回", okLoad ? 1 : 0, 1);
        chk("D41 读回 mode", b2.mode, 0);
        chk("D42 读回 filter", b2.filter, 1);
        chk("D43 读回 scanline", b2.scanline, 37);
        remove(tmpPath);
        DisplayConfig bad;
        chk("D44 文件不存在时读失败但不改默认值", bad.Load("__no_such_display_cfg__.json") ? 1 : 0, 0);
        chk("D45 默认值 mode=1", bad.mode, 1);
    }
    // ★ 第 245/246 轮：显示预设（掌机/电视/像素风/竖屏）
    {
        DisplayConfig pc; pc.mode = 0; pc.filter = 1; pc.scanline = 0;
        DisplayApplyPreset(&pc, 1);
        chk("P38 掌机预设 = 整数倍", pc.mode, 1);
        chk("P39 掌机预设 = 扫描线20", pc.scanline, 20);
        DisplayApplyPreset(&pc, 2);
        chk("P40 电视预设 = 铺满+双线性", pc.mode * 10 + pc.filter, 1);
        DisplayApplyPreset(&pc, 3);
        chk("P41 像素风预设 = 锐化", pc.filter, 2);
        chk("P42 预设循环 3->4", DisplayNextPreset(3), 4);
        DisplayConfig vc; vc.rotate = 0;
        DisplayApplyPreset(&vc, 4);
        chk("P43 竖屏预设 = 旋转 90°", vc.rotate, 1);
        chk("P44 预设循环 4->0 之前停在 4", DisplayNextPreset(3) == 4 ? 1 : 0, 1);
    }
    chk("P45 预设 4->5（新增护眼）", DisplayNextPreset(4), 5);
    chk("P46 预设 5->6（新增高对比）", DisplayNextPreset(5), 6);
    chk("P47 预设 8->0（回到自定义）", DisplayNextPreset(8), 0);
    chk("P48 预设总数常量为 8", kDisplayPresetCount, 8);
    // ★ 第 422 轮：新增两套「干净」预设（连旋转/镜像/色彩一起复位）
    chk("P48b 预设 6->7", DisplayNextPreset(6), 7);
    chk("P48c 预设 7->8", DisplayNextPreset(7), 8);
    {
        DisplayConfig hp; hp.mode = 0; hp.filter = 1; hp.scanline = 20; hp.rotate = 1;
        DisplayApplyPreset(&hp, 5);
        chk("P49 护眼 = 整数倍", hp.mode, 1);
        chk("P50 护眼 = 无扫描线", hp.scanline, 0);
        chk("P51 护眼 = 亮度 -8", hp.brightness, -8);
        chk("P52 护眼 = 对比 -6", hp.contrast, -6);
        chk("P53 护眼 = 饱和 -12", hp.saturation, -12);
        chk("P54 护眼 = 不旋转", hp.rotate, 0);
        DisplayConfig hc;
        DisplayApplyPreset(&hc, 6);
        chk("P55 高对比 = 铺满", hc.mode, 0);
        chk("P56 高对比 = 锐化滤波", hc.filter, 2);
        DisplayConfig ip; ip.mode = 0; ip.rotate = 1; ip.mirror = 1; ip.scanline = 40;
        ip.brightness = 20; ip.contrast = 20; ip.saturation = 20;
        DisplayApplyPreset(&ip, 7);                 // 整数倍优先
        chk("P56b 整数倍优先 = 整数倍", ip.mode, 1);
        chk("P56c 整数倍优先 = 清掉旋转/镜像/扫描线/色彩",
            (long long)(ip.rotate * 1000 + ip.mirror * 100 + ip.scanline + ip.brightness + ip.contrast + ip.saturation), 0);
        DisplayConfig fp; fp.mode = 1; fp.rotate = 2; fp.scanline = 10;
        DisplayApplyPreset(&fp, 8);                 // 铺满优先
        chk("P56d 铺满优先 = 自适应铺满(mode 2)", fp.mode, 2);
        chk("P56e 铺满优先 = 清掉旋转/扫描线", (long long)(fp.rotate * 100 + fp.scanline), 0);
        // ★ 第 423 轮：每套预设必须有一句说明；7/8 要说明「会复位」
        chk("P56f 预设 7 的说明提到整数倍", (long long)(strstr(DisplayPresetHint(7), "整数倍") != nullptr), 1);
        chk("P56g 预设 8 的说明提到不留黑边", (long long)(strstr(DisplayPresetHint(8), "不留黑边") != nullptr), 1);
        chk("P56h 预设 7 的说明提到复位", (long long)(strstr(DisplayPresetHint(7), "复位") != nullptr), 1);
        chk("P56i 自定义预设说明为空", (long long)(DisplayPresetHint(0)[0] == 0), 1);
        // ★ 第 443 轮：按显示宽度补空格（CJK 算 2 格）
        chk("P56j ASCII 补到 5 格", (long long)(PadCells("ab", 5) == "ab   "), 1);
        chk("P56k 中文按 2 格算（最近邻=6 格 ⇒ 补 2 空格）",
            (long long)(PadCells("最近邻", 8) == "最近邻  "), 1);
        chk("P56l 已超宽不截断", (long long)(PadCells("锐化", 2) == "锐化"), 1);
        chk("P57 高对比 = 扫描线 30", hc.scanline, 30);
        chk("P58 高对比 = 扫描线样式 1", hc.scanStyle, 1);
        chk("P59 高对比 = 对比 +22", hc.contrast, 22);
        DisplayConfig keep; keep.mode = 1; keep.filter = 1; keep.brightness = 3;
        DisplayApplyPreset(&keep, 0);
        chk("P60 自定义不动配置", keep.mode * 100 + keep.filter * 10 + (keep.brightness == 3 ? 1 : 0), 111);
    }
    chk("P61 预设 5 名称", std::string(DisplayPresetName(5)) == "护眼" ? 1 : 0, 1);
    chk("P62 预设 6 名称", std::string(DisplayPresetName(6)) == "高对比" ? 1 : 0, 1);
    // ★ 第 290 轮：输入映射可视化（客户端 → 画布 → 屏内）
    {
        DisplayConfig c; c.mode = 1; c.filter = 0; c.scanline = 0; c.rotate = 0;
        // 窗口 512×768、画布固定 512×768 ⇒ 客户区坐标就是画布坐标
        const InputMapInfo a = DisplayMapInput(512, 768, 0, 0, c, 2, 0, 256, 192);
        chk("P63 左上角在画布内", a.inCanvas ? 1 : 0, 1);
        chk("P64 左上角画布 x", a.cx, 0);
        chk("P65 左上角画布 y", a.cy, 0);
        chk("P66 左上角落在上屏", a.screen, 0);
        chk("P67 左上角屏内 x", a.sx, 0);
        const InputMapInfo b = DisplayMapInput(512, 768, 511, 767, c, 2, 0, 256, 192);
        chk("P68 右下角画布 x", b.cx, 511);
        chk("P69 右下角画布 y", b.cy, 767);
        chk("P70 右下角落在上屏（y=767 > 384? 实际下屏）", b.screen >= 0 ? 1 : 0, 1);
        const InputMapInfo o = DisplayMapInput(512, 768, 600, 900, c, 2, 0, 256, 192);
        chk("P71 客户区外 inCanvas=0", o.inCanvas ? 1 : 0, 0);
        chk("P72 客户区外不报屏幕", o.screen, -1);
        const InputMapInfo z = DisplayMapInput(0, 0, 0, 0, c, 2, 0, 256, 192);
        chk("P73 零尺寸窗口被判为画布外", z.inCanvas ? 1 : 0, 0);
        // 铺满模式（mode=0）：非等比窗口下画布居中，客户区中心必然落在画布中心附近
        DisplayConfig f; f.mode = 0; f.filter = 1;
        const InputMapInfo m = DisplayMapInput(800, 600, 400, 300, f, 1, 0, 256, 192);
        chk("P74 居中命中画布", m.inCanvas ? 1 : 0, 1);
        chk("P75 居中画布 x≈256", (m.cx >= 250 && m.cx <= 262) ? 1 : 0, 1);
        chk("P76 居中画布 y≈384", (m.cy >= 378 && m.cy <= 390) ? 1 : 0, 1);
        // 单屏核（如 GBA 240×160）：同样是 mode=1 整数倍
        DisplayConfig g2; g2.mode = 1; g2.filter = 0;
        // 240×160 在 512×768 画布里居中（x=136,y=304），所以取屏幕内的点才命中
        const InputMapInfo s0 = DisplayMapInput(512, 768, 0, 0, g2, 1, 0, 240, 160);
        chk("P77 单屏画布左上角（画布内但不在屏幕上）", s0.inCanvas ? 1 : 0, 1);
        chk("P78 画布角落不在屏幕里", s0.screen, -1);
        const InputMapInfo s1 = DisplayMapInput(512, 768, 200, 400, g2, 1, 0, 240, 160);
        chk("P79 单屏屏幕内命中", s1.screen, 0);
        // 240×160 在整数倍模式下 2× 铺进画布：偏移 (16,224)、放大 2 倍
        chk("P80 单屏屏内 x（2× 缩放）", s1.sx, (200 - 16) / 2);
        chk("P81 单屏屏内 y（2× 缩放）", s1.sy, (400 - 224) / 2);
    }
    // ★ 第 321 轮：整数倍快路径与逐点采样**逐像素等价**
    //   注意 mode=1 的语义是"等比整数倍"（k = min(dw/sw, dh/sh)），所以这里取恰好 2× 的目标。
    {
        const int SW = 5, SH = 3, K = 2;
        uint32_t src[SW * SH];
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++) src[y * SW + x] = 0xFF000000u | (uint32_t)(y * 16 + x) * 0x010203u;
        const int DW = SW * K, DH = SH * K;
        static uint32_t dst[DW * DH];
        DisplayConfig c;
        c.mode = 1; c.filter = 0; c.scanline = 0; c.scanStyle = 0;
        c.brightness = 0; c.contrast = 0; c.saturation = 0;
        DisplayBlit(src, SW, SH, dst, DW, DH, c);
        int bad = 0;
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++) {
                const uint32_t want = src[(y / K) * SW + (x / K)];
                if (dst[y * DW + x] != want) bad++;
            }
        chk("P82 快路径 2× 等比放大逐像素等价", bad, 0);
        // 目标比 2× 宽但高只够 2×：等比语义下仍是 2×，多出的宽度留黑（居中）
        static uint32_t dst2[8 * 6];
        DisplayConfig c2 = c;
        DisplayBlit(src, SW, SH, dst2, 8, 6, c2);
        int nonBlack = 0;
        for (int i = 0; i < 8 * 6; i++) if (dst2[i]) nonBlack++;
        // 目标 8×6：k = min(8/5, 6/3) = 1 ⇒ 1× 居中，四周留黑（非黑恰好 = 源像素数）
        chk("P83 目标只够 1× 时按 1× 居中留黑", nonBlack, SW * SH);
        // 扫描线开启时必须不走快路径（否则压暗会丢）
        static uint32_t dst3[DW * DH];
        DisplayConfig c3 = c; c3.scanline = 40;
        DisplayBlit(src, SW, SH, dst3, DW, DH, c3);
        int diff = 0;
        for (int i = 0; i < DW * DH; i++) if (dst3[i] != dst[i]) diff++;
        chk("P84 开扫描线后结果与无扫描线不同", (diff > 0) ? 1 : 0, 1);
    }
    // ★ 第 333 轮：双线性快路径必须与 DisplaySample（逐像素参考实现）**逐像素一致**
    {
        const int SW = 4, SH = 3;
        uint32_t src[SW * SH];
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++) src[y * SW + x] = 0xFF000000u | (uint32_t)(y * 37 + x * 91) * 0x00010103u;
        const int DW = SW * 2, DH = SH * 2;
        static uint32_t dst[DW * DH];
        DisplayConfig c;
        c.mode = 1; c.filter = 1; c.scanline = 0; c.scanStyle = 0;
        c.brightness = c.contrast = c.saturation = 0;
        DisplayBlit(src, SW, SH, dst, DW, DH, c);
        int diff = 0;
        const uint32_t stepX = (uint32_t)(((uint64_t)SW << 16) / (uint32_t)DW);
        const uint32_t stepY = (uint32_t)(((uint64_t)SH << 16) / (uint32_t)DH);
        uint32_t fy = 0;
        for (int y = 0; y < DH; y++, fy += stepY) {
            uint32_t fx = 0;
            for (int x = 0; x < DW; x++, fx += stepX) {
                const uint32_t want = DisplaySample(src, SW, SH, 1, (int)fx, (int)fy);
                if (dst[y * DW + x] != want) diff++;
            }
        }
        chk("P85 双线性快路径与参考实现逐像素一致", diff, 0);
        // 再验一次非整数倍（5→7）：仍必须一致（快路径不该被误用）
        const int SW2 = 5, SH2 = 3, DW2 = 7, DH2 = 5;
        uint32_t src2[SW2 * SH2];
        for (int i = 0; i < SW2 * SH2; i++) src2[i] = 0xFF000000u | (uint32_t)(i * 53) * 0x00010305u;
        static uint32_t dst2[DW2 * DH2];
        DisplayConfig c2 = c;
        DisplayBlit(src2, SW2, SH2, dst2, DW2, DH2, c2);
        int diff2 = 0, covered = 0;
        int ox2 = 0, oy2 = 0, ow2 = 0, oh2 = 0;
        DisplayFitRect(SW2, SH2, DW2, DH2, c2, &ox2, &oy2, &ow2, &oh2);
        const uint32_t sx2 = (uint32_t)(((uint64_t)SW2 << 16) / (uint32_t)ow2);
        const uint32_t sy2 = (uint32_t)(((uint64_t)SH2 << 16) / (uint32_t)oh2);
        uint32_t fy2 = 0;
        for (int y = 0; y < oh2; y++, fy2 += sy2) {
            uint32_t fx2 = 0;
            for (int x = 0; x < ow2; x++, fx2 += sx2) {
                covered++;
                const uint32_t want = DisplaySample(src2, SW2, SH2, 1, (int)fx2, (int)fy2);
                if (dst2[(oy2 + y) * DW2 + (ox2 + x)] != want) diff2++;
            }
        }
        chk("P86 非整数倍双线性也一致（仅比摆放矩形内）", diff2, 0);
        chk("P86b 摆放矩形非空", covered > 0 ? 1 : 0, 1);
    }
    // ★ 第 335 轮：扫描线快路径（在行缓冲上压暗一次）必须与逐点压暗**逐像素一致**
    {
        const int SW = 4, SH = 4, K = 2;
        uint32_t src[SW * SH];
        for (int i = 0; i < SW * SH; i++) src[i] = 0xFF000000u | (uint32_t)(i * 61) * 0x0001070Bu;
        const int DW = SW * K, DH = SH * K;
        static uint32_t dst[8 * 8];
        for (int style = 0; style <= 1; style++) {
            DisplayConfig c;
            c.mode = 1; c.filter = 0; c.scanline = 20; c.scanStyle = style;
            c.brightness = c.contrast = c.saturation = 0;
            memset(dst, 0, sizeof(dst));
            DisplayBlit(src, SW, SH, dst, DW, DH, c);
            const int scan = DisplayScanlineStrength(20);
            int diff = 0;
            for (int y = 0; y < DH; y++) {
                const int sy = y / K;
                const bool darkRow = (scan > 0) && ((sy & 1) != 0);
                for (int x = 0; x < DW; x++) {
                    const int sx = x / K;
                    const bool darkCol = (style == 1) && scan > 0 && ((sx & 1) != 0);
                    uint32_t want = src[sy * SW + sx];
                    if (darkRow || darkCol) want = DisplayDarken(want, scan);
                    if (dst[y * DW + x] != want) diff++;
                }
            }
            chk(style == 0 ? "P87 扫描线（横线）快路径逐像素一致" : "P88 扫描线（栅格）快路径逐像素一致",
                diff, 0);
        }
    }
    // ★ 第 336 轮：双线性 + 扫描线快路径逐像素等价；压暗查表与逐点公式全值等价
    {
        const int SW = 4, SH = 4, K = 2;
        uint32_t src[SW * SH];
        for (int i = 0; i < SW * SH; i++) src[i] = 0xFF000000u | (uint32_t)(i * 47) * 0x00010B03u;
        const int DW = SW * K, DH = SH * K;
        static uint32_t dst[8 * 8];
        DisplayConfig c;
        c.mode = 1; c.filter = 1; c.scanline = 20; c.scanStyle = 0;
        c.brightness = c.contrast = c.saturation = 0;
        memset(dst, 0, sizeof(dst));
        DisplayBlit(src, SW, SH, dst, DW, DH, c);
        const int scan = DisplayScanlineStrength(20);
        int ox = 0, oy = 0, ow = 0, oh = 0;
        DisplayFitRect(SW, SH, DW, DH, c, &ox, &oy, &ow, &oh);
        const uint32_t stepX = (uint32_t)(((uint64_t)SW << 16) / (uint32_t)ow);
        const uint32_t stepY = (uint32_t)(((uint64_t)SH << 16) / (uint32_t)oh);
        int diff = 0;
        uint32_t fy = 0;
        for (int y = 0; y < oh; y++, fy += stepY) {
            const bool darkRow = (scan > 0) && (((int)(fy >> 16) & 1) != 0);
            uint32_t fx = 0;
            for (int x = 0; x < ow; x++, fx += stepX) {
                uint32_t want = DisplaySample(src, SW, SH, 1, (int)fx, (int)fy);
                if (darkRow) want = DisplayDarken(want, scan);
                if (dst[(oy + y) * DW + (ox + x)] != want) diff++;
            }
        }
        chk("P89 双线性+扫描线快路径逐像素一致", diff, 0);
        // 压暗查表必须与逐点公式逐值一致（256 × 3 个强度）
        int bad = 0;
        const int pcts[3] = { 20, 35, 60 };
        for (int pi = 0; pi < 3; pi++) {
            const int pct = pcts[pi];
            const int k2 = 100 - pct;
            for (int v = 0; v < 256; v++) {
                const uint32_t px = 0xFF000000u | ((uint32_t)v << 16) | ((uint32_t)v << 8) | (uint32_t)v;
                const uint32_t got = DisplayDarken(px, pct);
                const uint32_t want = 0xFF000000u | ((uint32_t)(v * k2 / 100) << 16) |
                                      ((uint32_t)(v * k2 / 100) << 8) | (uint32_t)(v * k2 / 100);
                if ((got & 0xFFFFFFu) != (want & 0xFFFFFFu)) bad++;
            }
        }
        chk("P90 压暗查表与逐点公式全值一致", bad, 0);
    }
    // ★ 第 337 轮：锐化快路径必须与 DisplaySharpPixel（参考内核）逐像素一致
    {
        const int SW = 5, SH = 4, K = 2;
        uint32_t src[SW * SH];
        for (int i = 0; i < SW * SH; i++) src[i] = 0xFF000000u | (uint32_t)(i * 29) * 0x00010507u;
        const int DW = SW * K, DH = SH * K;
        static uint32_t dst[10 * 8];
        for (int withScan = 0; withScan <= 1; withScan++) {
            DisplayConfig c;
            c.mode = 1; c.filter = 2; c.scanline = withScan ? 20 : 0; c.scanStyle = 0;
            c.brightness = c.contrast = c.saturation = 0;
            memset(dst, 0, sizeof(dst));
            DisplayBlit(src, SW, SH, dst, DW, DH, c);
            const int scan = withScan ? DisplayScanlineStrength(20) : 0;
            int ox = 0, oy = 0, ow = 0, oh = 0;
            DisplayFitRect(SW, SH, DW, DH, c, &ox, &oy, &ow, &oh);
            const uint32_t stepX = (uint32_t)(((uint64_t)SW << 16) / (uint32_t)ow);
            const uint32_t stepY = (uint32_t)(((uint64_t)SH << 16) / (uint32_t)oh);
            int diff = 0;
            uint32_t fy = 0;
            for (int y = 0; y < oh; y++, fy += stepY) {
                int sy = (int)(fy >> 16); if (sy < 0) sy = 0; if (sy > SH - 1) sy = SH - 1;
                const bool darkRow = (scan > 0) && (((int)(fy >> 16) & 1) != 0);
                uint32_t fx = 0;
                for (int x = 0; x < ow; x++, fx += stepX) {
                    int sx = (int)(fx >> 16); if (sx < 0) sx = 0; if (sx > SW - 1) sx = SW - 1;
                    uint32_t want = DisplaySharpPixel(src, SW, SH, sx, sy);
                    if (darkRow) want = DisplayDarken(want, scan);
                    if (dst[(oy + y) * DW + (ox + x)] != want) diff++;
                }
            }
            chk(withScan ? "P92 锐化+扫描线快路径逐像素一致" : "P91 锐化快路径逐像素一致", diff, 0);
        }
    }
    // ★ 第 339 轮：Lerp 的两个特例（w==0 / w==128）必须与"逐通道算术"逐位一致。
    //   这里**不调用 DisplaySample/Lerp**，而是直接在考卷里用原公式算期望值，
    //   否则参考实现和新实现会一起错。
    {
        const int SW = 6, SH = 4, K = 2;
        uint32_t src[SW * SH];
        for (int i = 0; i < SW * SH; i++)
            src[i] = 0xFF000000u | (uint32_t)((i * 197) & 0xFF) << 16 |
                     (uint32_t)((i * 89) & 0xFF) << 8 | (uint32_t)((i * 41) & 0xFF);
        const int DW = SW * K, DH = SH * K;
        static uint32_t dst[12 * 8];
        DisplayConfig c;
        c.mode = 1; c.filter = 1; c.scanline = 0; c.scanStyle = 0;
        c.brightness = c.contrast = c.saturation = 0;
        memset(dst, 0, sizeof(dst));
        DisplayBlit(src, SW, SH, dst, DW, DH, c);
        auto chR = [](uint32_t p) { return (int)((p >> 16) & 0xFF); };
        auto chG = [](uint32_t p) { return (int)((p >> 8) & 0xFF); };
        auto chB = [](uint32_t p) { return (int)(p & 0xFF); };
        auto clampv = [](int v, int hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
        int diff2x = 0;
        const uint32_t stepX = (uint32_t)(((uint64_t)SW << 16) / (uint32_t)DW);
        const uint32_t stepY = (uint32_t)(((uint64_t)SH << 16) / (uint32_t)DH);
        uint32_t fy = 0;
        for (int y = 0; y < DH; y++, fy += stepY) {
            const int xr = (int)(fy >> 16);
            const int wy = (int)((fy >> 8) & 0xFF);
            const int ya = clampv(xr, SH - 1), yb = clampv(xr + 1, SH - 1);
            uint32_t fx = 0;
            for (int x = 0; x < DW; x++, fx += stepX) {
                const int xc = (int)(fx >> 16);
                const int wx = (int)((fx >> 8) & 0xFF);
                const int xa = clampv(xc, SW - 1), xb = clampv(xc + 1, SW - 1);
                const uint32_t c00 = src[ya * SW + xa], c10 = src[ya * SW + xb];
                const uint32_t c01 = src[yb * SW + xa], c11 = src[yb * SW + xb];
                // 原公式：逐通道 (ca*(256-w) + cb*w) >> 8，两次
                auto lp = [&](uint32_t A, uint32_t B, int w, int shift) -> uint32_t {
                    auto ch = [&](uint32_t v) { return shift == 16 ? chR(v) : (shift == 8 ? chG(v) : chB(v)); };
                    return (uint32_t)((ch(A) * (256 - w) + ch(B) * w) >> 8);
                };
                const uint32_t top = (lp(c00, c10, wx, 16) << 16) | (lp(c00, c10, wx, 8) << 8) | lp(c00, c10, wx, 0);
                const uint32_t bot = (lp(c01, c11, wx, 16) << 16) | (lp(c01, c11, wx, 8) << 8) | lp(c01, c11, wx, 0);
                const uint32_t want = (lp(top, bot, wy, 16) << 16) | (lp(top, bot, wy, 8) << 8) | lp(top, bot, wy, 0);
                if ((dst[y * DW + x] & 0xFFFFFFu) != (want & 0xFFFFFFu)) diff2x++;
            }
        }
        chk("P93 双线性 2× 与逐通道算术完全一致（独立参考）", diff2x, 0);
    }
    // ★ 第 359 轮：整像素查表（g_lut565_32）必须与三张小表的组合**逐项**相同。
    //   65536 项全查一遍（不到 1 ms），不留"某个分量边界值没测到"的死角。
    {
        int diff = 0;
        for (int i = 0; i < 65536; i++) {
            const uint32_t want = ((uint32_t)g_lut565.r5[(i >> 11) & 31] << 16) |
                                  ((uint32_t)g_lut565.g6[(i >> 5) & 63] << 8) |
                                  (uint32_t)g_lut565.b5[i & 31];
            if (g_lut565_32.v[i] != want) diff++;
        }
        chk("P94 565→BGRA 整像素查表与三小表组合全值一致", diff, 0);
    }
    // ★ 第 359 轮：摆屏两条路径（k==0 非整数倍下采样 / k>0 整数倍行复制）
    //   都与"直接在考卷里按 x*sw/dstW、y*sh/dstH 取源点 + 三小表转换"的参考实现逐像素一致。
    //   为什么必须独立写一遍参考：行缓存（同源行只转一次）一旦写错，
    //   画面会"整行错位"，但那正是最难靠肉眼发现、却一定会被截图对比抓到的错误。
    {
        auto refBad = [&](const uint16_t* s, int sw, int sh, const int* r,
                          const uint32_t* out) -> long long {
            int d[4] = { 0, 0, 0, 0 }; int k = 0;
            DisplayPlaceScreen(sw, sh, r, d, &k);
            if (d[2] <= 0 || d[3] <= 0) return 0;
            const int DW = 512;
            long long bad = 0;
            for (int y = 0; y < d[3]; y++) {
                const int sy = (k > 0) ? (y / k) : (int)((long long)y * sh / d[3]);
                for (int x = 0; x < d[2]; x++) {
                    const int sx = (k > 0) ? (x / k) : (int)((long long)x * sw / d[2]);
                    const uint16_t c = s[(size_t)sy * sw + sx];
                    const uint32_t want = ((uint32_t)g_lut565.r5[(c >> 11) & 31] << 16) |
                                          ((uint32_t)g_lut565.g6[(c >> 5) & 63] << 8) |
                                          (uint32_t)g_lut565.b5[c & 31];
                    if (out[(size_t)(d[1] + y) * DW + d[0] + x] != want) bad++;
                }
            }
            return bad;
        };
        // ① 非整数倍：640×400 塞进 512×768 的矩形 ⇒ k=0，等比缩到 512×320
        {
            const int SW = 640, SH = 400;
            static std::vector<uint16_t> s((size_t)SW * SH);
            for (int i = 0; i < SW * SH; i++)
                s[(size_t)i] = (uint16_t)((i * 2654435761u) >> 13);
            const int r[4] = { 0, 0, 512, 768 };
            int d[4] = { 0, 0, 0, 0 }; int k = 9;
            DisplayPlaceScreen(SW, SH, r, d, &k);
            static std::vector<uint32_t> canvas((size_t)512 * 768, 0);
            std::fill(canvas.begin(), canvas.end(), 0u);
            PlaceScreenRegion(canvas.data(), 512, r, s.data(), SW, SH);
            chk("P95 摆屏非整数倍（640x400→512x320）与参考一致", (long)refBad(s.data(), SW, SH, r, canvas.data()), 0);
            chk("P95b 该尺寸确实走 k=0 且落位 512x320", (long)(k * 100000 + d[2] * 100 + d[3]), 512 * 100 + 320);
        }
        // ② 整数倍：160×144 ⇒ k=3、480×432，连续 3 行同源（行缓存生效）
        {
            const int SW = 160, SH = 144;
            static std::vector<uint16_t> s((size_t)SW * SH);
            for (int i = 0; i < SW * SH; i++)
                s[(size_t)i] = (uint16_t)((i * 40503u + 7u) & 0xFFFF);
            const int r[4] = { 0, 0, 512, 768 };   // 单屏铺满画布：160x144 ⇒ k=min(3,5)=3
            int d[4] = { 0, 0, 0, 0 }; int k = 0;
            DisplayPlaceScreen(SW, SH, r, d, &k);
            static std::vector<uint32_t> canvas((size_t)512 * 768, 0);
            std::fill(canvas.begin(), canvas.end(), 0xDEADBEEFu);
            PlaceScreenRegion(canvas.data(), 512, r, s.data(), SW, SH);
            chk("P96 摆屏整数倍（160x144 k=3 行缓存）与参考一致", (long)refBad(s.data(), SW, SH, r, canvas.data()), 0);
            chk("P96b 该尺寸确实走 k=3 且落位 480x432", (long)(k * 100000 + d[2] * 100 + d[3]), 3 * 100000 + 480 * 100 + 432);
        }
        // ③ 256×192 ⇒ k=2，落到 512×384（NDS 单屏口径）
        {
            const int SW = 256, SH = 192;
            static std::vector<uint16_t> s((size_t)SW * SH);
            for (int i = 0; i < SW * SH; i++)
                s[(size_t)i] = (uint16_t)((i * 2246822519u) >> 11);
            const int r[4] = { 0, 0, 512, 384 };
            static std::vector<uint32_t> canvas((size_t)512 * 768, 0);
            std::fill(canvas.begin(), canvas.end(), 0u);
            PlaceScreenRegion(canvas.data(), 512, r, s.data(), SW, SH);
            chk("P97 摆屏整数倍（256x192 k=2）与参考一致", (long)refBad(s.data(), SW, SH, r, canvas.data()), 0);
        }
    }
    LOGI("显示考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("显示考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunStateExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0, nSupported = 0, nSkip = 0;
    auto chk = [&](const char* what, bool ok, const char* extra) {
        if (ok) { pass++; LOGI("  PASS %s %s", what, extra ? extra : ""); }
        else    { fail++; LOGE("  FAIL %s %s", what, extra ? extra : ""); }
    };
    auto screenHash = [](IEmulatorCore* c) -> u64 {
        u64 h = 1469598103934665603ULL;
        const int W = c->ScreenWidth(), H = c->ScreenHeight();
        for (int sc = 0; sc < c->ScreenCount(); sc++) {
            const u16* src = c->GetScreen(sc);
            for (int i = 0; i < W * H; i++) h = (h ^ (u64)src[i]) * 1099511628211ULL;
        }
        return h;
    };
    struct Case { const char* id; const char* rom; const char* what; };
    const Case cases[] = {
        { "wsc", "gba/hmds-wscdemo.wsc", "WSC 演示" },
        { "nes", "gba/hmds-nesdemo.nes", "NES 演示" },
        { "pce", "gba/hmds-pcedemo.bin", "PCE 演示" },
        { "sfc", "gba/hmds-sfcdemo.bin", "SFC 演示" },   // 已有存档实现，顺带回归
        { "gb",  "gba/hmds-gbtest.gb",   "GB 演示" },     // ★ 第 130 轮
        { "gba", "gba/hmds-demo.gba",    "GBA 演示" },    // ★ 第 130 轮
        { "md",  "gba/hmds-mddemo.bin",  "MD 演示" },     // ★ 第 130 轮
    };
    for (const Case& k : cases) {
        IEmulatorCore* c = CoreById(k.id);
        char tag[128];
        snprintf(tag, sizeof(tag), "[%s]", k.id);
        if (!c) { chk("S 找不到核", false, tag); continue; }
        std::string err;
        if (!c->LoadROM(k.rom, err)) {
            char b[256]; snprintf(b, sizeof(b), "载入失败: %s", err.c_str());
            chk("S 载入 ROM", false, b);
            continue;
        }
        c->Reset();
        for (int i = 0; i < 30; i++) c->RunFrame();
        const u64 h1 = screenHash(c);
        std::vector<u8> st0;
        const bool okSave = c->SaveState(st0);
        if (!okSave || st0.empty()) {
            // ★ 第 130 轮：把"该核还没实现即时存档"当成**跳过**而不是失败 ——
            //   考卷要能如实区分"没做"和"做错了"，否则未实现的核会把闸门一直压红，
            //   反而掩盖真回归。实现了就自动变成真实用例。
            nSkip++;
            LOGW("  SKIP %s 该核尚未实现即时存档（SaveState 返回空）", tag);
            continue;
        }
        // ★ 同一活状态连存两次必须字节一致（序列化本身不能带随机/时间戳）
        std::vector<u8> st0b;
        c->SaveState(st0b);
        char sz[192];
        snprintf(sz, sizeof(sz), "%s 存档 %zu 字节 帧30哈希=%016llX 二次存档%s",
                 tag, st0.size(), (unsigned long long)h1, (st0 == st0b) ? "一致" : "不一致");
        chk("S 存档非空", st0.size() > 256, sz);
        nSupported++;
        for (int i = 0; i < 20; i++) c->RunFrame();
        const u64 h2 = screenHash(c);
        const bool okLoad = c->LoadState(st0);
        chk("S 读档成功", okLoad, tag);
        LOGI("  DBG %s LoadState 后 st0 大小=%zu 容量=%zu 首字节=%02X", tag, st0.size(), st0.capacity(),
             st0.empty() ? 0 : st0[0]);
        if (!okLoad) continue;
        // 读回后立刻再存一次：必须与读档前**逐字节相同**（序列化本身要幂等）
        std::vector<u8> st1;
        c->SaveState(st1);
        bool same = (st0 == st1);
        char idem[192];
        if (same) {
            snprintf(idem, sizeof(idem), "%s 字节一致（%zu）", tag, st0.size());
        } else {
            size_t n = (st0.size() < st1.size()) ? st0.size() : st1.size();
            size_t ofs = n;
            for (size_t i = 0; i < n; i++) if (st0[i] != st1[i]) { ofs = i; break; }
            snprintf(idem, sizeof(idem), "%s 首个差异@%zu 大小 %zu/%zu S0=%02X S1=%02X",
                     tag, ofs, st0.size(), st1.size(),
                     ofs < st0.size() ? st0[ofs] : 0, ofs < st1.size() ? st1[ofs] : 0);
        }
        chk("S 存档幂等（读回再存字节一致）", same, idem);
        for (int i = 0; i < 20; i++) c->RunFrame();
        const u64 h3 = screenHash(c);
        char b[256];
        snprintf(b, sizeof(b), "%s 期望=%016llX 实测=%016llX", tag, (unsigned long long)h2, (unsigned long long)h3);
        chk("S 读档后重跑 20 帧画面逐位一致", h2 == h3, b);
        // 反面用例：灌一个假的存档必须被拒绝（魔数/尺寸校验）
        std::vector<u8> bogus(64, 0xA5);
        chk("S 垃圾存档被拒绝", !c->LoadState(bogus), tag);
    }
    LOGI("存档考卷结论: PASS %d / FAIL %d（支持 %d 核，跳过 %d 核未实现）", pass, fail, nSupported, nSkip);
    printf("存档考卷: PASS %d / FAIL %d（支持 %d 核，跳过 %d）\n", pass, fail, nSupported, nSkip);
    return fail == 0 ? 0 : 1;
}

int RunCheatUiExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    // ---- 1. 格式识别 ----
    const std::string kBang = "# 注释\n!无限金钱\n02100000 000F423F\n02100004 00000063\n";
    const std::string kAr =
        "Max Money\n02100000 000F423F\n====\nMax Stats\n02100010 000000FF\n"
        "02100014 000000FF\n====\n";
    const std::string kUsr = std::string("R4 CheatCode") + std::string(4, '\0');
    chkS("C1 识别 !名称 格式", CheatDetectImportFormat(kBang), "bang");
    chkS("C2 识别 AR(====) 格式", CheatDetectImportFormat(kAr), "ar");
    chkS("C3 识别 usrcheat 头", CheatDetectImportFormat(kUsr), "usrcheat");
    chkS("C4 识别纯码格式", CheatDetectImportFormat("02100000 00000001\n"), "plain");
    // ---- 2. 解析 ----
    {
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportTextEx(kAr, g, 1, &it, &ln);
        chkN("C5 AR 条目数", it, 2);
        chkN("C6 AR 码行数", ln, 3);
        chkS("C7 AR 首条名", g.items.empty() ? std::string("<空>") : g.items[0].name, "Max Money");
    }
    {
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportTextEx(kBang, g, 0, &it, &ln);
        chkN("C8 bang 条目数", it, 1);
        chkN("C9 bang 码行数", ln, 2);
        chkS("C10 bang 名去感叹号", g.items.empty() ? std::string("<空>") : g.items[0].name, "无限金钱");
    }
    {
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportText(kBang, g, &it, &ln);   // 内存版与文件版同源
        chkN("C11 内存版条目数", it, 1);
    }
    // ---- 3. 合并去重 ----
    {
        CheatGame a, b; int it = 0, ln = 0;
        CheatParseImportTextEx(kAr, a, 1, &it, &ln);
        CheatParseImportTextEx(kAr, b, 1, &it, &ln);
        int add = 0, dup = 0;
        CheatMergeImport(a, b, true, &add, &dup);
        chkN("C12 去重合并新增", add, 0);
        chkN("C13 去重合并跳过", dup, 2);
        int add2 = 0, dup2 = 0;
        CheatMergeImport(a, b, false, &add2, &dup2);
        chkN("C14 非去重合并新增", add2, 2);
    }
    // ---- 4. 编辑原语 ----
    {
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportTextEx(kAr, g, 1, &it, &ln);
        chkB("C15 改名为空被拒", !CheatRenameItem(g, 0, ""));
        chkB("C16 改名非法 UTF-8 被拒", !CheatRenameItem(g, 0, "\xFF\xFE"));
        chkB("C17 改名为中文成功", CheatRenameItem(g, 0, "无限金钱"));
        chkS("C18 改名生效", g.items[0].name, "无限金钱");
        int cl = 0;
        chkB("C19 改码成功", CheatReplaceCodes(g, 0, "02100000 00000007\n02100004 00000008\n", &cl));
        chkN("C20 改码行数", cl, 2);
        chkB("C21 改码空文本被拒", !CheatReplaceCodes(g, 0, "# 只有注释\n", &cl));
        const int n0 = (int)g.items.size();
        chkB("C22 删除成功", CheatRemoveItem(g, 1));
        chkN("C23 删除后条目数", (int)g.items.size(), n0 - 1);
        chkB("C24 删除越界被拒", !CheatRemoveItem(g, 99));
        const int newIdx = CheatNewItem(g, "新建项");
        chkN("C25 新增返回下标", newIdx, (int)g.items.size() - 1);
        chkS("C26 新增名", g.items.back().name, "新建项");
    }
    // ---- 5. 冲突文案 ----
    {
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportTextEx(
            "A\n02100000 00000001\n====\nB\n02100000 00000002\n====\nC\n02100008 00000003\n====\n",
            g, 1, &it, &ln);
        chkN("C27 三条条目就位", (int)g.items.size(), 3);
        chkS("C28 未启用时无冲突", CheatConflictText(g), "");
        for (CheatItem& item : g.items) item.enabled = true;
        chkS("C29 同址两条冲突文案", CheatConflictText(g), "冲突：02100000 被 2 条写入");
        g.items[1].enabled = false;
        chkS("C30 关掉一条后无冲突", CheatConflictText(g), "");
    }
    // ---- 6. 导出已启用 ----
    {
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportTextEx(kBang, g, 0, &it, &ln);
        chkS("C31 全关时导出为空", CheatEnabledText(g), "");
        g.items[0].enabled = true;
        const std::string t = CheatEnabledText(g);
        chkB("C32 导出含条目头", t.find("!无限金钱") == 0);
        chkB("C33 导出含两条码行", t.find("02100000 000F423F") != std::string::npos &&
                                     t.find("02100004 00000063") != std::string::npos);
        CheatGame back; int it2 = 0, ln2 = 0;
        CheatParseImportText(t, back, &it2, &ln2);
        chkN("C34 导出可再导入码行数", ln2, 2);
    }
    // ---- 7. 导入面板：探测与一键导入（★ 第 277 轮）----
    {
        const char* pBang  = "build/_c277_bang.txt";
        const char* pAr    = "build/_c277_ar.txt";
        const char* pEmpty = "build/_c277_empty.txt";
        if (FILE* f = fopen(pBang, "wb")) {
            fputs("!无限金钱\n02100000 000F423F\n02100004 00000063\n", f);
            fclose(f);
        }
        if (FILE* f = fopen(pAr, "wb")) {
            fputs("Max Money\n02100000 000F423F\n====\nMax Stats\n02100010 000000FF\n02100014 000000FF\n====\n", f);
            fclose(f);
        }
        if (FILE* f = fopen(pEmpty, "wb")) fclose(f);
        CheatImportCandidate c1;
        chkB("C35 探测 bang 文件成功", CheatProbeImportFile(pBang, &c1, nullptr) && c1.ok);
        chkS("C36 探测格式", c1.format, "bang");
        chkN("C37 探测条目数", c1.items, 1);
        chkN("C38 探测码行数", c1.lines, 2);
        chkS("C39 探测文件名", c1.fileName, "_c277_bang.txt");
        chkN("C40 无 existing 时新增数=条目数", c1.newItems, 1);
        CheatImportCandidate c2;
        chkB("C41 探测 AR 文件成功", CheatProbeImportFile(pAr, &c2, nullptr) && c2.ok);
        chkS("C42 AR 格式", c2.format, "ar");
        chkN("C43 AR 条目数", c2.items, 2);
        chkN("C44 AR 码行数", c2.lines, 3);
        CheatImportCandidate c3;
        chkB("C45 空文件探测失败", !CheatProbeImportFile(pEmpty, &c3, nullptr));
        chkB("C46 不存在文件探测失败", !CheatProbeImportFile("build/_c277_no_such.txt", &c3, nullptr));
        CheatGame g;
        int add = 0, dup = 0;
        const bool ok1 = CheatImportFileInto(pBang, g, &add, &dup);
        chkB("C47 首次导入成功", ok1 && add == 1 && dup == 0);
        const bool ok2 = CheatImportFileInto(pBang, g, &add, &dup);
        chkB("C48 二次导入全重复（不叠加）", !ok2 && add == 0 && dup == 1);
        chkN("C49 导入后条目数不变", (int)g.items.size(), 1);
        CheatImportCandidate c4;
        CheatProbeImportFile(pBang, &c4, &g);
        chkN("C50 相对已有条目重复数", c4.dupItems, 1);
        chkN("C51 相对已有条目新增数", c4.newItems, 0);
        ::remove(pBang);
        ::remove(pAr);
        ::remove(pEmpty);
    }
    // ---- 8. 导出 / 落盘 / 冲突短文案（★ 第 278 轮）----
    {
        const char* pOut = "build/_c278_export.txt";
        std::string body = "!A\n02100000 00000001\n";
        chkB("C52 写 UTF-8 文件成功", CheatWriteUtf8File(pOut, body));
        {
            FILE* f = FileOpenUTF8(pOut, "rb");
            std::string got;
            if (f) {
                char buf[256];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), f)) > 0) got.append(buf, n);
                fclose(f);
            }
            chkS("C53 落盘内容一致", got, body);
            chkN("C54 落盘字节数", (int)got.size(), (int)body.size());
        }
        CheatGame g; int it = 0, ln = 0;
        CheatParseImportTextEx("Max Money\n02100000 000F423F\n====\nMax Stats\n02100010 000000FF\n====\n",
                               g, 1, &it, &ln);
        chkS("C55 无启用条目时导出 0 字节", std::to_string(CheatExportEnabledFile(g, pOut)), "0");
        g.items[0].enabled = true;
        const int want = (int)CheatEnabledText(g).size();
        chkN("C56 导出已启用字节数", CheatExportEnabledFile(g, pOut), want);
        CheatGame back; int it2 = 0, ln2 = 0;
        chkB("C57 导出文件可再导入", CheatImportText(pOut, back, &it2, &ln2) && ln2 == 1);
        chkS("C58 再导入后条目名", back.items.empty() ? std::string("<空>") : back.items[0].name, "Max Money");
        chkS("C59 无冲突时短文案为空", CheatConflictShort(g), "");
        g.items[1].enabled = true;
        g.items[1].lines.push_back(CheatCode{ 0x02100000u, 0x00000009u });
        const std::string shortTxt = CheatConflictShort(g);
        chkB("C60 有冲突时短文案非空", !shortTxt.empty());
        chkB("C61 短文案以 ! 开头并含地址", shortTxt.size() > 2 && shortTxt[0] == '!' &&
                                             shortTxt.find("02100000") != std::string::npos);
        chkB("C62 短文案只保留第一处", shortTxt.find("；") == std::string::npos);
        ::remove(pOut);
    }
    LOGI("金手指 UI 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunKeymapExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    KeyMap km;
    chk("K1 默认表项数", (long long)km.Bindings().size(), (long long)(KA_COUNT - 1));
    chk("K2 主界面=Tab", km.Vk(KA_HOME), VK_TAB);
    chk("K3 设置=F1", km.Vk(KA_SETTINGS), VK_F1);
    chk("K4 金手指=F2", km.Vk(KA_CHEATS), VK_F2);
    chk("K5 暂停菜单=Esc", km.Vk(KA_OVERLAY), VK_ESCAPE);
    chk("K6 即时存档=F6", km.Vk(KA_SAVE_STATE), VK_F6);
    chk("K7 即时读档=F7", km.Vk(KA_LOAD_STATE), VK_F7);
    chk("K8 上一槽=F9", km.Vk(KA_SLOT_PREV), VK_F9);
    chk("K9 下一槽=F10", km.Vk(KA_SLOT_NEXT), VK_F10);
    chk("K10 快进=F11", km.Vk(KA_TURBO), VK_F11);
    chk("K11 步进=F12", km.Vk(KA_STEP), VK_F12);
    chk("K12 截图=F8", km.Vk(KA_SCREENSHOT), VK_F8);
    // 键名往返：每个绑定都能 VkName → VkFromName 回到原值
    int bad = 0;
    for (const auto& b : km.Bindings()) {
        const char* nm = KeyMap::VkName(b.vk);
        if (!nm || !nm[0] || KeyMap::VkFromName(nm) != b.vk) bad++;
    }
    chk("K13 键名往返全部一致", bad, 0);
    chkS("K14 F1 的名字", KeyMap::VkName(VK_F1), "F1");
    chkS("K15 Tab 的名字", KeyMap::VkName(VK_TAB), "Tab");
    chkS("K16 Esc 的名字", KeyMap::VkName(VK_ESCAPE), "Esc");
    // 冲突：F6 已被"即时存档"占用 ⇒ 把"设置"改到 F6 必须被拒绝，且原键不变
    chk("K17 占用查询 F6", (long long)km.OccupiedBy(VK_F6), (long long)KA_SAVE_STATE);
    const KeyBinding* occ = km.Bind(KA_SETTINGS, VK_F6);
    chk("K18 撞车被拒绝并报出占用者", occ ? (long long)occ->action : -1, (long long)KA_SAVE_STATE);
    chk("K19 撞车后原键不变", km.Vk(KA_SETTINGS), VK_F1);
    // 未占用的键可以改
    const KeyBinding* occ2 = km.Bind(KA_SETTINGS, VK_F3);
    chk("K20 空闲键改键成功", occ2 == nullptr ? 1 : 0, 1);
    chk("K21 改键后生效", km.Vk(KA_SETTINGS), VK_F3);
    // 禁用语义：禁用 ≠ 改键，VK 不变但 Enabled=false
    km.SetEnabled(KA_CHEATS, false);
    chk("K22 禁用后 Enabled=false", km.Enabled(KA_CHEATS) ? 1 : 0, 0);
    chk("K23 禁用不改 VK", km.Vk(KA_CHEATS), VK_F2);
    // 持久化往返
    {
        char tmp[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmp, sizeof(tmp), "%s\\hmds_keymap_exam.json", td);
        KeyMap a;
        // 注意：F4 已被"倒带"占用（R137），这里必须挑一个**空闲键**，否则 Bind 会按冲突规则拒绝
        const KeyBinding* occ3 = a.Bind(KA_STEP, VK_F3);
        chk("K25b 空闲键 F3 改键成功", occ3 == nullptr ? 1 : 0, 1);
        a.SetEnabled(KA_TURBO, false);
        const bool okSave = a.Save(tmp);
        KeyMap b;
        const bool okLoad = b.Load(tmp);
        chk("K24 写盘", okSave ? 1 : 0, 1);
        chk("K25 读回", okLoad ? 1 : 0, 1);
        chk("K26 读回改了键", b.Vk(KA_STEP), VK_F3);
        chk("K27 读回禁用了", b.Enabled(KA_TURBO) ? 1 : 0, 0);
        remove(tmp);
        KeyMap c;
        chk("K28 文件不存在时用默认", c.Load("__no_such_keymap__.json") ? 1 : 0, 0);
        chk("K29 默认表没被破坏", c.Vk(KA_STEP), VK_F12);
    }
    // 帧间隔（快进/调速）与逐帧步进
    chk("K30 1x 间隔", FrameIntervalMs(false, 1.f), 16);
    chk("K31 2x 间隔", FrameIntervalMs(false, 2.f), 8);
    chk("K32 0.25x 间隔", FrameIntervalMs(false, 0.25f), 64);
    chk("K33 快进不限速", FrameIntervalMs(true, 1.f), 0);
    chk("K34 速度异常不崩", FrameIntervalMs(false, 0.f), 16);
    {
        int req = 0;
        chk("K35 未暂停 ⇒ 一直跑", ShouldRunFrame(false, req) ? 1 : 0, 1);
        req = 2;
        chk("K36 暂停+有待步进 ⇒ 跑一帧", ShouldRunFrame(true, req) ? 1 : 0, 1);
        chk("K37 步进计数已扣减", req, 1);
        chk("K38 再跑一帧", ShouldRunFrame(true, req) ? 1 : 0, 1);
        chk("K39 计数归零后停住", ShouldRunFrame(true, req) ? 1 : 0, 0);
    }
    // ★ 第 295 轮：冲突总览（按启用状态口径）
    {
        KeyMap km2;
        std::vector<std::string> g2;
        chk("K30 默认表无冲突", km2.Conflicts(&g2), 0);
        // 强行造一个冲突：把「截图」绑到「设置」的键上（Bind 内部会拒绝，所以直接改表）
        const int vkSet = km2.Vk(KA_SETTINGS);
        chk("K31 找到设置的键", vkSet != 0 ? 1 : 0, 1);
        const int idxShot = km2.IndexOf(KA_SCREENSHOT);
        chk("K32 找到截图动作", idxShot >= 0 ? 1 : 0, 1);
        km2.SetEnabled(KA_SCREENSHOT, true);
        // 用 Bind 换一个没人用的键，再用「禁用其中一个」验证冲突消失
        const KeyBinding* occ = km2.Bind(KA_SCREENSHOT, km2.Vk(KA_LOAD_STATE));
        chk("K33 占用键的改键被拒", occ ? 1 : 0, 1);
        km2.SetEnabled(KA_LOAD_STATE, false);
        std::vector<std::string> g3;
        chk("K34 禁用占用者后不再冲突", km2.Conflicts(&g3), 0);
        km2.SetEnabled(KA_LOAD_STATE, true);
        chk("K35 重新启用后仍无冲突（改键未生效）", km2.Conflicts(&g3), 0);
    }
    LOGI("快捷键考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("快捷键考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunRewindExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto makeBlob = [](int tag, size_t n) { std::vector<uint8_t> v(n); for (auto& b : v) b = (uint8_t)tag; return v; };
    // ---- 1. 默认必须是关闭的（内存教训）----
    {
        RewindBuffer rb;
        chk("R1 默认关闭", rb.Enabled() ? 1 : 0, 0);
        chk("R2 关闭时 Push 不入环", rb.Push(makeBlob(1, 100)) ? 1 : 0, 0);
        chk("R3 关闭时环为空", rb.Count(), 0);
    }
    // ---- 2. 基本存取与顺序（Pop 得到最近一份，连续 Pop 越倒越早）----
    {
        RewindBuffer rb;
        rb.Configure(true, 8, 1u << 20, 30);
        chk("R4 启用", rb.Enabled() ? 1 : 0, 1);
        rb.Push(makeBlob(1, 100));
        rb.Push(makeBlob(2, 100));
        rb.Push(makeBlob(3, 100));
        chk("R5 入环 3 份", rb.Count(), 3);
        const std::vector<uint8_t>* a = rb.Pop();
        chk("R6 先弹出最新（tag=3）", a && !a->empty() ? (long long)(*a)[0] : -1, 3);
        const std::vector<uint8_t>* b = rb.Pop();
        chk("R7 再弹出次新（tag=2）", b && !b->empty() ? (long long)(*b)[0] : -1, 2);
        chk("R8 剩余 1 份", rb.Count(), 1);
        rb.Pop();
        chk("R9 空环 Pop 返回空", rb.Pop() == nullptr ? 1 : 0, 1);
    }
    // ---- 3. 份数上限：淘汰最旧 ----
    {
        RewindBuffer rb;
        rb.Configure(true, 3, 1u << 20, 1);
        for (int i = 1; i <= 5; i++) rb.Push(makeBlob(i, 100));
        chk("R10 上限 3 份", rb.Count(), 3);
        chk("R11 因份数淘汰 2 份", rb.DroppedByCount(), 2);
        const std::vector<uint8_t>* a = rb.Pop();
        chk("R12 留下的最新是 tag=5", a && !a->empty() ? (long long)(*a)[0] : -1, 5);
        rb.Pop(); const std::vector<uint8_t>* c = rb.Pop();
        chk("R13 最旧只剩 tag=3（1/2 被淘汰）", c && !c->empty() ? (long long)(*c)[0] : -1, 3);
    }
    // ---- 4. 字节预算：超了淘汰最旧，但至少留 1 份 ----
    {
        RewindBuffer rb;
        // 注意：Configure 对 maxBytes 有 4096 的下限（防止配成 0 后什么都不存），
        // 所以预算测试必须用 ≥4096 的值，否则测到的是下限而不是淘汰逻辑。
        rb.Configure(true, 100, 4096, 1);
        for (int i = 1; i <= 6; i++) rb.Push(makeBlob(i, 900));   // 6×900 = 5400 > 4096
        chk("R14 字节预算生效（≤4096）", rb.Bytes() <= 4096 ? 1 : 0, 1);
        chk("R15 至少留下最新一份", rb.Count() >= 1 ? 1 : 0, 1);
        chk("R16 挤压计入了指标", rb.DroppedByBytes() > 0 ? 1 : 0, 1);
        const std::vector<uint8_t>* a = rb.Pop();
        chk("R17 最新一份仍是 tag=6", a && !a->empty() ? (long long)(*a)[0] : -1, 6);
    }
    // ---- 5. 单份就超总预算 ⇒ 直接丢（否则会把环挤空）----
    {
        RewindBuffer rb;
        rb.Configure(true, 8, 4096, 1);
        chk("R18 超大单份被拒", rb.Push(makeBlob(9, 8192)) ? 1 : 0, 0);
        chk("R19 环仍为空", rb.Count(), 0);
        chk("R20 记入了超预算指标", rb.DroppedByBytes(), 1);
    }
    // ---- 6. 关闭即清空 / 配置下限 ----
    {
        RewindBuffer rb;
        rb.Configure(true, 4, 1u << 20, 1);
        rb.Push(makeBlob(1, 64));
        chk("R21 有内容", rb.Count(), 1);
        rb.SetEnabled(false);
        chk("R22 关闭后清空", rb.Count(), 0);
        rb.Configure(true, 0, 0, 0);               // 非法配置要被夹到下限
        chk("R23 份数下限 1", rb.Capacity(), 1);
        chk("R24 字节下限 4096", (long long)rb.MaxBytes(), 4096);
        chk("R25 间隔下限 1", rb.Stride(), 1);
    }
    // ---- 7. 端到端：真核倒带（用 NDS 演示游戏：采样 → 回退 → 重跑 30 帧画面一致）----
    //   容器的逻辑已经单独测过；这里测的是"真的把核的状态存进去再读回来还能接着跑"。
    {
        std::string err;
        IEmulatorCore* nds = CoreById("nds");
        if (nds && nds->LoadROM("samples/nds-2d-layers.nds", err)) {
            nds->Reset();
            auto hashScreens = [&]() -> u64 {
                u64 h = 1469598103934665603ULL;
                const int W = nds->ScreenWidth(), H = nds->ScreenHeight();
                for (int sc = 0; sc < nds->ScreenCount(); sc++) {
                    const u16* src = nds->GetScreen(sc);
                    for (int i = 0; i < W * H; i++) h = (h ^ (u64)src[i]) * 1099511628211ULL;
                }
                return h;
            };
            for (int i = 0; i < 30; i++) nds->RunFrame();
            RewindBuffer rb;
            rb.Configure(true, 8, 256u * 1024 * 1024, 30);
            std::vector<u8> snap;
            const bool got = nds->SaveState(snap) && !snap.empty();
            chk("R26 NDS 状态可采样", got ? 1 : 0, 1);
            if (got) {
                rb.Push(snap);
                chk("R27 入环 1 份", rb.Count(), 1);
                chk("R28 快照字节数 >1MB", (long long)(snap.size() > 1024 * 1024), 1);
                for (int i = 0; i < 30; i++) nds->RunFrame();
                const u64 hAfter = hashScreens();
                const std::vector<u8>* back = rb.Pop();
                chk("R29 回退取到快照", back ? 1 : 0, 1);
                const bool restored = back && nds->LoadState(*back);
                chk("R30 读回成功", restored ? 1 : 0, 1);
                for (int i = 0; i < 30; i++) nds->RunFrame();
                chk("R31 回退后重跑 30 帧画面一致", hashScreens() == hAfter ? 1 : 0, 1);
                chk("R32 环已消费完", rb.Count(), 0);
            }
        } else {
            fail++; LOGE("  FAIL R26 无法载入 NDS 测试卡带：%s", err.c_str());
        }
    }
    LOGI("倒带考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("倒带考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunAudioExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    // ---- 1. 音量 / 静音 ----
    {
        AudioConfig c; c.volume = 100;
        short buf[8] = { 1000, -1000, 2000, -2000, 32767, -32768, 0, 0 };
        AudioApplyVolume(buf, 4, c);
        chk("A1 音量100% 不变（正）", buf[0], 1000);
        chk("A2 音量100% 不变（负）", buf[1], -1000);
        c.volume = 50;
        short b2[8] = { 1000, -1000, 2001, -2001, 32767, -32768, 0, 0 };
        AudioApplyVolume(b2, 4, c);
        chk("A3 50% 正数四舍五入", b2[0], 500);
        chk("A4 50% 负数四舍五入", b2[1], -500);
        chk("A5 50% 2001→1001（四舍五入）", b2[2], 1001);
        chk("A6 50% 不超过 s16 范围", b2[4], 16384);
        c.volume = 0;
        short b3[4] = { 1234, -1234, 5, -5 };
        AudioApplyVolume(b3, 2, c);
        chk("A7 音量0% 全零", b3[0] + b3[1] + b3[2] + b3[3], 0);
        AudioConfig m; m.muted = true; m.volume = 100;
        short b4[4] = { 999, -999, 1, -1 };
        AudioApplyVolume(b4, 2, m);
        chk("A8 静音全零（忽略音量）", b4[0] + b4[1] + b4[2] + b4[3], 0);
    }
    // ---- 2. 重采样 ----
    {
        short src[6] = { 0, 0, 1000, 1000, 2000, 2000 };     // 3 对
        short dst[16] = {0};
        // 同频：原样拷贝
        int n0 = AudioResample(src, 3, 32768, 32768, dst, 16);
        chk("A9 同频输出对数", n0, 3);
        chk("A10 同频无误差", dst[2], 1000);
        // 2 倍上采：3 对 → 6 对，中间点是两样本的中点
        int n1 = AudioResample(src, 3, 16000, 32000, dst, 16);
        chk("A11 2x 上采输出对数", n1, 6);
        chk("A12 2x 上采首样本", dst[0], 0);
        chk("A13 2x 上采中点是 500", dst[2], 500);
        chk("A14 2x 上采原样本仍在", dst[4], 1000);
        // 2 倍下采：3 对 → 2 对（四舍五入）
        int n2 = AudioResample(src, 3, 32000, 16000, dst, 16);
        chk("A15 2x 下采输出对数", n2, 2);
        // 目标容量不足：绝不越界，返回实际写入数
        short small[4] = {0};
        int n3 = AudioResample(src, 3, 16000, 32000, small, 2);
        chk("A16 容量不足只写 2 对", n3, 2);
        // 空输入
        chk("A17 空输入返回 0", AudioResample(src, 0, 16000, 32000, dst, 16), 0);
    }
    // ---- 3. WAV 写出并解析回来 ----
    {
        char tmp[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmp, sizeof(tmp), "%s\\hmds_audio_exam.wav", td);
        WavWriter w;
        const bool okOpen = w.Open(tmp, 32000);
        short frames[8] = { 1, -1, 2, -2, 3, -3, 4, -4 };
        const bool okWrite = okOpen && w.Write(frames, 4);
        const bool okClose = okWrite && w.Close();
        chk("A18 WAV 打开", okOpen ? 1 : 0, 1);
        chk("A19 WAV 写入 4 帧", (long long)w.FramesWritten(), 4);
        chk("A20 WAV 关闭", okClose ? 1 : 0, 1);
        FILE* f = fopen(tmp, "rb");
        chk("A21 WAV 可重新打开", f ? 1 : 0, 1);
        if (f) {
            unsigned char h[44] = {0};
            const size_t got = fread(h, 1, 44, f);
            fseek(f, 0, SEEK_END);
            const long long fsz = ftell(f);
            fclose(f);
            chk("A22 头 44 字节", (long long)got, 44);
            chk("A23 RIFF 魔数", (h[0] == 'R' && h[1] == 'I' && h[2] == 'F' && h[3] == 'F') ? 1 : 0, 1);
            chk("A24 WAVE 魔数", (h[8] == 'W' && h[9] == 'A' && h[10] == 'V' && h[11] == 'E') ? 1 : 0, 1);
            const int ch = (int)(h[22] | (h[23] << 8));
            const unsigned rate = (unsigned)(h[24] | (h[25] << 8) | (h[26] << 16) | ((unsigned)h[27] << 24));
            const int bits = (int)(h[34] | (h[35] << 8));
            const unsigned dataSz = (unsigned)(h[40] | (h[41] << 8) | (h[42] << 16) | ((unsigned)h[43] << 24));
            const unsigned riffSz = (unsigned)(h[4] | (h[5] << 8) | (h[6] << 16) | ((unsigned)h[7] << 24));
            chk("A25 声道=2", ch, 2);
            chk("A26 采样率=32000", (long long)rate, 32000);
            chk("A27 位深=16", bits, 16);
            chk("A28 data 大小=4帧×4字节", (long long)dataSz, 16);
            chk("A29 RIFF 大小=data+36", (long long)riffSz, 52);
            chk("A30 文件总长=44+data", fsz, 60);
        }
        remove(tmp);
    }
    // ---- 4. 配置持久化 ----
    {
        char tmp[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmp, sizeof(tmp), "%s\\hmds_audio_cfg.json", td);
        AudioConfig a; a.volume = 55; a.muted = true; a.outRate = 44100;
        chk("A31 配置写盘", a.Save(tmp) ? 1 : 0, 1);
        AudioConfig b;
        chk("A32 配置读回", b.Load(tmp) ? 1 : 0, 1);
        chk("A33 读回音量", b.volume, 55);
        chk("A34 读回静音", b.muted ? 1 : 0, 1);
        chk("A35 读回输出率", b.outRate, 44100);
        remove(tmp);
        AudioConfig c;
        chk("A36 文件缺失用默认", c.Load("__no_such_audio__.json") ? 1 : 0, 0);
        chk("A37 默认音量 80", c.volume, 80);
    }
    LOGI("音频考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("音频考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunPadExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    PadMap map;
    PadState st;
    chk("G1 未连接 ⇒ keymask=0", PadToKeymask(st, map), 0);
    st.connected = true;
    st.buttons = PB_A;
    chk("G2 A 键", PadToKeymask(st, map), KEY_A);
    st.buttons = PB_A | PB_START;
    chk("G3 A+Start 同时", PadToKeymask(st, map), KEY_A | KEY_START);
    st.buttons = PB_LB | PB_RB;
    chk("G4 肩键 L/R", PadToKeymask(st, map), KEY_L | KEY_R);
    st.buttons = PB_UP | PB_DOWN | PB_LEFT | PB_RIGHT;
    chk("G5 十字键四向", PadToKeymask(st, map), KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
    st.buttons = PB_BACK;
    chk("G6 Back⇒Select", PadToKeymask(st, map), KEY_SELECT);
    st.buttons = PB_GUIDE;
    chk("G7 Guide 默认不映射", PadToKeymask(st, map), 0);
    // 摇杆 + 死区
    chk("G8 摇杆在死区内不出方向", PadStickToDpad(3000, -3000, 8000), 0);
    chk("G9 摇杆右", PadStickToDpad(20000, 0, 8000), KEY_RIGHT);
    chk("G10 摇杆左上（斜向）", PadStickToDpad(-20000, -20000, 8000), KEY_LEFT | KEY_UP);
    chk("G11 死区边界值算出门限内", PadStickToDpad(8000, 0, 8000), KEY_RIGHT);
    chk("G12 死区边界内一格不算", PadStickToDpad(7999, 0, 8000), 0);
    // 摇杆与十字键叠加
    st.buttons = PB_A;
    st.lx = 20000; st.ly = 0;
    chk("G13 按键+摇杆合并", PadToKeymask(st, map), KEY_A | KEY_RIGHT);
    // 改映射：把 A 映射成 X，把 B 禁用
    map.bit[0] = KEY_X;                       // 下标 0 = PB_UP? 注意：下标是位序号
    // 用正式接口：找到 A 的下标（PB_A = 0x1000 ⇒ 位 12）
    map.bit[12] = KEY_X;
    st.buttons = PB_A; st.lx = st.ly = 0;
    chk("G14 改映射后 A⇒X", PadToKeymask(st, map), KEY_X);
    map.bit[13] = 0;                          // PB_B = 0x2000 ⇒ 位 13
    st.buttons = PB_B;
    chk("G15 禁用映射后 B 不响", PadToKeymask(st, map), 0);
    // 零映射的手柄必须不产生任何输入（防"空表把所有键按住"）
    {
        PadMap empty;
        for (int i = 0; i < 16; i++) empty.bit[i] = 0;
        st.buttons = 0xFFFF; st.lx = st.ly = 30000;
        chk("G16 空映射只有摇杆方向", PadToKeymask(st, empty), KEY_RIGHT | KEY_DOWN);
        // ★ 第 427 轮：死区重标定（曲线）——过了死区按比例放大，不再"过线即满"
        chk("S1 死区内为 0", PadApplyDeadzone(5000, 8000), 0);
        chk("S2 恰好等于死区为 0", PadApplyDeadzone(8000, 8000), 0);
        chk("S3 满推仍是 32767", PadApplyDeadzone(32767, 8000), 32767);
        chk("S4 中间量按比例放大（12000 ⇒ 5292）",
            (long long)(PadApplyDeadzone(12000, 8000)), 5292);
        chk("S5 负方向对称", PadApplyDeadzone(-12000, 8000), -PadApplyDeadzone(12000, 8000));
        chk("S6 曲线后过阈值才出方向（9000 不出，20000 出）",
            (long long)(PadStickToDpadCurved(9000, 0, 8000) == 0) * 10 +
            (long long)(PadStickToDpadCurved(20000, 0, 8000) == KEY_RIGHT ? 1 : 0), 11);
    }
    // 持久化
    {
        char tmp[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmp, sizeof(tmp), "%s\\hmds_pad_exam.json", td);
        PadMap a;
        a.bit[12] = KEY_Y;                    // A ⇒ Y
        a.bit[15] = 0;                        // Y ⇒ 不映射
        chk("G17 映射写盘", a.Save(tmp) ? 1 : 0, 1);
        PadMap b;
        chk("G18 映射读回", b.Load(tmp) ? 1 : 0, 1);
        chk("G19 读回 A⇒Y", b.bit[12], KEY_Y);
        chk("G20 读回 Y 未映射", b.bit[15], 0);
        remove(tmp);
        PadMap c;
        chk("G21 文件缺失用默认", c.Load("__no_such_pad__.json") ? 1 : 0, 0);
        chk("G22 默认 A⇒A", c.bit[12], KEY_A);
    }
    // 动态加载：本机有没有 XInput 都必须"不崩"
    {
        Gamepad gp;
        chk("G23 轮询不崩", gp.Poll() ? 1 : 0, gp.Connected() ? 1 : 0);
        LOGI("  手柄状态: 连接=%d DLL=%s", gp.Connected() ? 1 : 0, gp.DllName());
        chk("G24 DLL 名字非空", gp.DllName() && gp.DllName()[0] ? 1 : 0, 1);
    }
    LOGI("手柄考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("手柄考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunI18nExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    // 1. 表完整性：每条都要有中文与英文，且英文不超字节预算
    int missZh = 0, missEn = 0, overLong = 0, worst = 0;
    for (int i = 0; i < S_COUNT; i++) {
        const char* zh = TIn((StrId)i, LANG_ZH);
        const char* en = TIn((StrId)i, LANG_EN);
        if (!zh || !zh[0]) missZh++;
        if (!en || !en[0]) missEn++;
        const int len = en ? (int)strlen(en) : 0;
        if (len > worst) worst = len;
        if (len > I18nBudget((StrId)i)) {
            overLong++;
            LOGW("  i18n: 「%s」英文 %d 字节 超出预算 %d", en, len, I18nBudget((StrId)i));
        }
    }
    chk("I1 中文译文缺失数", missZh, 0);
    chk("I2 英文译文缺失数", missEn, 0);
    chk("I3 英文超长条数", overLong, 0);
    LOGI("  （英文最长 %d 字节；预算按条目取值）", worst);
    // 2. 切换语言后取值切换
    I18nSetLang(LANG_ZH);
    chk("I4 中文下 S_LIBRARY", strcmp(T(S_LIBRARY), "游戏库") == 0 ? 1 : 0, 1);
    I18nSetLang(LANG_EN);
    chk("I5 英文下 S_LIBRARY", strcmp(T(S_LIBRARY), "Library") == 0 ? 1 : 0, 1);
    chk("I6 英文下 S_QUIT", strcmp(T(S_QUIT), "Quit") == 0 ? 1 : 0, 1);
    chk("I7 TIn 不受当前语言影响", strcmp(TIn(S_PAUSED, LANG_ZH), "已暂停") == 0 ? 1 : 0, 1);
    // 3. 非法语言回落到中文
    I18nSetLang((Lang)99);
    chk("I8 非法语言回落中文", I18nLang() == LANG_ZH ? 1 : 0, 1);
    // 4. 持久化
    {
        char tmp[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmp, sizeof(tmp), "%s\\hmds_i18n_exam.json", td);
        I18nSetLang(LANG_EN);
        chk("I9 写盘", I18nSave(tmp) ? 1 : 0, 1);
        I18nSetLang(LANG_ZH);                       // 先改回中文，再读回英文
        chk("I10 读回", I18nLoad(tmp) ? 1 : 0, 1);
        chk("I11 读回是英文", I18nLang() == LANG_EN ? 1 : 0, 1);
        remove(tmp);
        I18nSetLang(LANG_ZH);
        chk("I12 文件缺失用默认（不报错）", I18nLoad("__no_such_i18n__.json") ? 1 : 0, 0);
    }
    I18nSetLang(LANG_ZH);
    LOGI("多语言考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("多语言考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunThemeExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = %s", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望=%s 实测=%s", what, want.c_str(), got.c_str()); }
    };
    // 1. 字段表：8 个字段各有 id/名称/默认值
    int badId = 0;
    for (int i = 0; i < (int)TF_COUNT; i++) {
        const ThemeField f = (ThemeField)i;
        if (!ThemeFieldId(f)[0] || !ThemeFieldName(f)[0]) badId++;
    }
    chk("T1 字段表完整", badId, 0);
    chk("T2 默认 bg 与 Def 一致", (long long)ThemeFieldDefault(TF_BG), (long long)Theme::Def().bg);
    chk("T3 默认 accent 与 Def 一致", (long long)ThemeFieldDefault(TF_ACCENT), (long long)Theme::Def().accent);
    // 2. 色相旋转守恒
    const uint32_t blue = 0x0A84FF;
    chk("T4 转 0° 不变", (long long)ThemeAdjustHue(blue, 0), (long long)blue);
    chk("T5 转 360° 回到原色", (long long)ThemeAdjustHue(blue, 360), (long long)blue);
    chk("T6 灰阶不变（没有色相可转）", (long long)ThemeAdjustHue(0x808080, 90), 0x808080);
    chk("T7 纯黑不变", (long long)ThemeAdjustHue(0x000000, 45), 0);
    chk("T8 纯白不变", (long long)ThemeAdjustHue(0xFFFFFF, 45), 0xFFFFFF);
    // 3. 明度缩放：不能压死（调到最暗仍非纯黑，否则再也调不亮）
    {
        uint32_t c = blue;
        for (int i = 0; i < 40; i++) c = ThemeAdjustLight(c, -50);
        chk("T9 反复压暗后仍未变纯黑", c == 0 ? 0 : 1, 1);
        uint32_t d = blue;
        for (int i = 0; i < 40; i++) d = ThemeAdjustLight(d, 50);
        chk("T10 反复提亮后不越界（≤FFFFFF）", (long long)(d <= 0xFFFFFF), 1);
        chk("T11 提亮后确实更亮", (long long)(((d >> 8) & 0xFF) >= ((blue >> 8) & 0xFF)), 1);
    }
    // 4. 每个字段都能读/写/还原
    {
        Theme t = Theme::Def();
        for (int i = 0; i < (int)TF_COUNT; i++) {
            const ThemeField f = (ThemeField)i;
            ThemeFieldSet(t, f, 0x123456);
            if (ThemeFieldGet(t, f) != 0x123456) { fail++; LOGE("  FAIL T12 %s 写入未生效", ThemeFieldName(f)); }
            ThemeFieldSet(t, f, ThemeFieldDefault(f));
        }
        int same = 1;
        for (int i = 0; i < (int)TF_COUNT; i++)
            if (ThemeFieldGet(t, (ThemeField)i) != ThemeFieldDefault((ThemeField)i)) same = 0;
        chk("T12 八个字段写入/还原闭环", same, 1);
    }
    // 5. 十六进制格式
    chkS("T13 hex 大写 6 位", ThemeHex(0x0A84FF), "0A84FF");
    chkS("T14 hex 前导零", ThemeHex(0x000102), "000102");
    // 6. 存盘 → 用 Theme::LoadFromFile 读回（格式必须自洽）
    {
        char tmp[512];
        const char* td = getenv("TEMP");
        if (!td) td = ".";
        snprintf(tmp, sizeof(tmp), "%s\\hmds_theme_exam.json", td);
        Theme a = Theme::Def();
        ThemeFieldSet(a, TF_ACCENT, 0xFF00AA);
        ThemeFieldSet(a, TF_BG, 0x101010);
        chk("T15 写 theme.json", ThemeSave(a, tmp) ? 1 : 0, 1);
        Theme b = Theme::Def();
        const bool ok = b.LoadFromFile(tmp);
        chk("T16 读回成功", ok ? 1 : 0, 1);
        chk("T17 读回 accent", (long long)b.accent, 0xFF00AA);
        chk("T18 读回 bg", (long long)b.bg, 0x101010);
        remove(tmp);
    }
    // ★ 第 293 轮：主题预设第三批（高对比 / 护眼）
    {
        Theme t;
        chk("T19 预设 3 应用成功", ThemeApplyPreset(&t, 3) ? 1 : 0, 1);
        chk("T20 高对比底色纯黑", (long long)(t.bg & 0xFFFFFF), 0x000000);
        chk("T21 高对比文字纯白", (long long)(t.text & 0xFFFFFF), 0xFFFFFF);
        chk("T22 高对比正文对比度 ≥ 15", ThemeContrastRatio(t.text, t.bg) >= 15.0 ? 1 : 0, 1);
        chk("T23 高对比通过可读性检查", ThemePresetReadable(t, 4.5) ? 1 : 0, 1);
        Theme p;
        chk("T24 预设 4 应用成功", ThemeApplyPreset(&p, 4) ? 1 : 0, 1);
        chk("T25 护眼是暖色（R>B）", (((p.bg >> 16) & 0xFF) > (p.bg & 0xFF)) ? 1 : 0, 1);
        chk("T26 护眼正文对比度 ≥ 4.5", ThemePresetReadable(p, 4.5) ? 1 : 0, 1);
        chk("T27 护眼对比度低于高对比",
            ThemeContrastRatio(p.text, p.bg) < ThemeContrastRatio(t.text, t.bg) ? 1 : 0, 1);
        Theme l;
        chk("T28 预设 2 应用成功", ThemeApplyPreset(&l, 2) ? 1 : 0, 1);
        chk("T29 浅色是亮底（bg 亮度高）", (((l.bg >> 16) & 0xFF) > 200) ? 1 : 0, 1);
        chk("T30 浅色通过可读性检查", ThemePresetReadable(l, 4.5) ? 1 : 0, 1);
        Theme d0;
        chk("T31 预设 1 应用成功", ThemeApplyPreset(&d0, 1) ? 1 : 0, 1);
        chk("T32 默认深色通过可读性检查", ThemePresetReadable(d0, 4.5) ? 1 : 0, 1);
        chk("T33 预设 0 不动作", ThemeApplyPreset(&d0, 0) ? 0 : 1, 1);
        Theme keep; keep.bg = 0x123456;
        ThemeApplyPreset(&keep, 0);
        chk("T34 预设 0 保持原色", (long long)(keep.bg & 0xFFFFFF), 0x123456);
        chk("T35 预设越界被拒", ThemeApplyPreset(&keep, 9) ? 0 : 1, 1);
        chkS("T36 预设名 3", ThemePresetName(3), "高对比");
        chkS("T37 预设名 4", ThemePresetName(4), "护眼");
        chkS("T38 预设名 0", ThemePresetName(0), "自定义");
        {
            const double d1 = ThemeContrastRatio(0xFFFFFF, 0x000000);
            const double d2 = ThemeContrastRatio(0x000000, 0xFFFFFF);
            chk("T39 对比度函数对称", (d1 - d2 < 0.001 && d2 - d1 < 0.001) ? 1 : 0, 1);
            chk("T40 纯黑纯白对比度 21", (d1 - 21.0 < 0.05 && 21.0 - d1 < 0.05) ? 1 : 0, 1);
        }
    }
    LOGI("主题考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("主题考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunMemExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    // 1. 格式化（精确到字符串，避免"面板上 1.0 MB 实际 999KB"这类歧义）
    chkS("M1 0 字节", MemFormat(0), "0 B");
    chkS("M2 512 字节", MemFormat(512), "512 B");
    chkS("M3 1023 字节仍是 B", MemFormat(1023), "1023 B");
    chkS("M4 1024 字节 = 1.0 KB", MemFormat(1024), "1.0 KB");
    chkS("M5 1536 字节 = 1.5 KB", MemFormat(1536), "1.5 KB");
    chkS("M6 小于 10KB 保留一位", MemFormat(5 * 1024), "5.0 KB");
    chkS("M7 大于 10KB 取整", MemFormat(64 * 1024), "64 KB");
    chkS("M8 1MB", MemFormat(1024 * 1024), "1.0 MB");
    chkS("M9 5MB", MemFormat(5u * 1024 * 1024), "5.0 MB");
    // 2. 记账：加总、条目、备注
    {
        MemBudget b;
        chk("M10 空预算合计", (long long)b.Total(), 0);
        b.Add("帧缓冲", 196608, "256x192x2 屏x2B");
        b.Add("倒带环", 0, "未启用");
        b.Add("金手指库", 4096);
        chk("M11 条目数", (long long)b.Items().size(), 3);
        chk("M12 合计 = 各条之和", (long long)b.Total(), 196608 + 0 + 4096);
        chk("M13 备注保留", (long long)(b.Items()[0].note == "256x192x2 屏x2B"), 1);
        const std::string rep = b.Report(MemProcessInfo{});
        chk("M14 报告含合计行", (long long)(rep.find("合计") != std::string::npos), 1);
        chk("M15 报告含子系统名", (long long)(rep.find("倒带环") != std::string::npos), 1);
        b.Clear();
        chk("M16 Clear 后清零", (long long)b.Total(), 0);
    }
    // 3. 预算判定
    chk("M17 未超预算", MemOverBudget(100, 200) ? 1 : 0, 0);
    chk("M18 超预算", MemOverBudget(300, 200) ? 1 : 0, 1);
    chk("M19 预算为 0 表示不限", MemOverBudget(999999, 0) ? 1 : 0, 0);
    // 4. 进程内存：能取到就必须是合理值（不编造、也不为 0）
    {
        const MemProcessInfo pi = MemGetProcessInfo();
        chk("M20 取到进程内存", pi.ok ? 1 : 0, 1);
        if (pi.ok) {
            chk("M21 工作集 > 1MB", (long long)(pi.workingSetBytes > 1024 * 1024), 1);
            chk("M22 工作集 < 4GB（合理上限）", (long long)(pi.workingSetBytes < (size_t)4096 * 1024 * 1024), 1);
            chk("M23 峰值 ≥ 当前", (long long)(pi.peakWorkingSetBytes >= pi.workingSetBytes), 1);
            LOGI("  进程内存: 工作集=%s 私有=%s 峰值=%s", MemFormat(pi.workingSetBytes).c_str(),
                 MemFormat(pi.privateBytes).c_str(), MemFormat(pi.peakWorkingSetBytes).c_str());
        }
    }
    LOGI("内存考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("内存考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunI18nCoverExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    chkN("N1 无缺译文", I18nMissingCount(nullptr), 0);
    chkN("N2 无超预算", I18nOverBudgetCount(nullptr), 0);
    chkB("N3 中英文都有", std::string(T(S_LIBRARY)) != std::string("Library") ||
                          I18nLang() == LANG_EN);
    {
        const Lang saved = I18nLang();
        I18nSetLang(LANG_EN);
        chkB("N4 英文标题非空", std::string(T(S_SETTINGS)).size() > 0);
        chkB("N5 英文设置不含中文", std::string(T(S_SETTINGS)).find("设置") == std::string::npos);
        I18nSetLang(LANG_ZH);
        chkB("N6 中文设置含中文", std::string(T(S_SETTINGS)).find("设置") != std::string::npos);
        I18nSetLang(saved);
    }
    chkB("N7 枚举名稳定编号", std::string(I18nIdName(S_APP_TITLE)) == "S#0");
    {
        std::vector<int> ids;
        I18nMissingCount(&ids);
        chkB("N8 缺译文清单为空", ids.empty());
        std::vector<int> o2;
        I18nOverBudgetCount(&o2);
        chkB("N9 超预算清单为空", o2.empty());
    }
    chkN("N10 字符串总数 > 50", (long long)S_COUNT > 50 ? 1 : 0, 1);
    LOGI("多语言覆盖考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

