#pragma once
// ============================================================================
// R1006: PS1 GPU —— GP0 命令解析（只解析，不画）
//   规格：PSX-SPX 的 GPU 命令表（0xE1..0xE6）
//   本轮范围：绘制环境/绘制区域/绘制偏移/纹理窗口/掩码位的解码与回读
//   未实现（明确记录）：光栅化、纹理采样、DMA 链、显示输出
// ============================================================================
#include <cstdint>
#include <vector>
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint16_t u16;
typedef int64_t  s64;

struct Gpu {
    // GP0 收字状态：一条命令先收 opcode，再收 need-1 个参数
    u32 fifo[16] = {};
    int n = 0;
    int need = 1;
    u32 lastCmd = 0;
    u32 unknown = 0;      // 未实现的命令计数（可观测，不静默）

    // 绘制环境（GP0 0xE1）
    u32 texPageX = 0, texPageY = 0;
    u32 semiTrans = 0, texDepth = 0, dither = 0, drawToDisplay = 0;
    bool semiOn = false;        // R1014d: 只有 0xE1 打开半透明位才混合，默认不透明
    u32 texDisable = 0;

    // 绘制区域（0xE3/0xE4）与偏移（0xE5）
    u32 areaX1 = 0, areaY1 = 0, areaX2 = 0, areaY2 = 0;
    s32 offX = 0, offY = 0;

    // 纹理窗口（0xE2）与掩码位（0xE6）
    u32 twMaskX = 0, twMaskY = 0, twOffX = 0, twOffY = 0;
    u32 maskSet = 0, maskCheck = 0;

    // 填充矩形（0x02）—— 只记录参数
    u32 fillColor = 0, fillX = 0, fillY = 0, fillW = 0, fillH = 0;
    u32 irqRequest = 0;
    u32 gp1 = 0;
    u32 displayDepth24 = 0;   // R1116: GP1(0x08) bit4 —— 24bit 显示（仅记录，不渲染）
    // R1008: 多边形命令解析结果（只解析顶点与包围盒，不画像素）
    s32 tri[3][2] = {};
    s32 quad[4][2] = {};
    int quadCount = 0;          // 最近一次四边形命令的顶点数（4）
    int triCount = 0;           // 最近一次三角形命令的顶点数（3）
    s32 bboxX1 = 0, bboxY1 = 0, bboxX2 = 0, bboxY2 = 0;
    u32 polyCount = 0;          // R1008: 已解析的多边形命令数
    // R1011: 光栅化目标（320x240，RGB565 近似）
    // R1016: 显存 1MB（1024x512x16bpp）与纹理采样
    u16 vram[1024 * 512] = {};
    u32 clutX = 0, clutY = 0;         // 4bpp 调色板起点（PSX 由 CLUT 命令给，这里先可直设）

    void PutTexel(int x, int y, u16 c) { if (x >= 0 && x < 1024 && y >= 0 && y < 512) vram[y * 1024 + x] = c; }
    u16  GetTexel(int x, int y) const { return vram[(y & 511) * 1024 + (x & 1023)]; }
    u16  SampleTex(int u, int v, int depth);          // depth: 0=4bpp 1=8bpp 2=15bpp
    void FillTexturedRect(int x, int y, int w, int h, int u0, int v0, int u1, int v1, int depth);

    // R1017: 带纹理的三角形（重心坐标插值 UV + 最近邻采样）
    //   注意：0x24 命令的 v1/v2 坐标仍未解析（混合字布局未定），所以这条 API
    //   目前由考卷直接驱动；等命令层能给出完整顶点后再接上。
    void FillTexturedTriangle(int x0, int y0, int u0, int v0,
                              int x1, int y1, int u1, int v1,
                              int x2, int y2, int u2, int v2, int depth);

    u16 fb[320 * 240] = {};
    u32 drawnPixels = 0;
    u32 spritesDrawn = 0;      // R1018: 已绘制的精灵数

    // R1036: 半透明多边形延后绘制 —— 命令流里先画不透明的，最后统一混上去
    struct Deferred { int n; s32 vx[4], vy[4]; u32 rgb; };
    std::vector<Deferred> deferred;
    u32 deferredDrawn = 0;

    // R1056: 抗锯齿（2×2 子采样）—— **非硬件特性**，默认关闭的可选增强
    bool aaOn = false;
    u32 aaPixels = 0;      // 部分覆盖的像素数（覆盖率 1..3）
    void FlushDeferred();

    void Clear(u32 rgb);
    // R1014: semiMode 0=半透明 1=相加 2=相减 3=加 1/4
    void FillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, u32 rgb, int semiMode = 0);
    static u16 Blend565(u16 back, u16 fore, int mode);
    static u16 To565(u32 rgb) {
        const u32 r = (rgb >> 0) & 0xFF, g = (rgb >> 8) & 0xFF, b = (rgb >> 16) & 0xFF;
        return (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));   // R1014b: 绿是 6 位，必须 >>2
    }
    // R1009: 带纹理/带着色多边形的附加字段
    s32 uv[3][2] = {};          // 纹理坐标（每顶点 u,v）
    u32 vcol[3] = {};           // 顶点颜色（RGB）
    int uvCount = 0;

    void Reset() {
        for (int i = 0; i < 16; i++) fifo[i] = 0;
        n = 0; need = 1; lastCmd = 0; unknown = 0;
        texPageX = texPageY = semiTrans = texDepth = dither = drawToDisplay = texDisable = 0;
        displayDepth24 = 0;
        areaX1 = areaY1 = areaX2 = areaY2 = 0;
        offX = offY = 0;
        twMaskX = twMaskY = twOffX = twOffY = 0;
        maskSet = maskCheck = 0;
        fillColor = fillX = fillY = fillW = fillH = 0;
        irqRequest = 0;
        // R1008c: 多边形状态也要清零（漏这一句会让 T12 数到 4 条命令）
        polyCount = 0; triCount = 0; quadCount = 0;
        for (int y = 0; y < 3; y++) { tri[y][0] = tri[y][1] = 0; }
        for (int y = 0; y < 4; y++) { quad[y][0] = quad[y][1] = 0; }
        bboxX1 = bboxY1 = bboxX2 = bboxY2 = 0;
        uvCount = 0;
        drawnPixels = 0;
        spritesDrawn = 0;
        deferred.clear();
        deferredDrawn = 0;
        aaPixels = 0;
        semiOn = false;
        clutX = clutY = 0;
        for (int y = 0; y < 3; y++) { uv[y][0] = uv[y][1] = 0; vcol[y] = 0; }
        ResetExtra();
    }

    // 写一个 GP0 字；参数收齐后执行
    void Gp0(u32 w);
    void ResetExtra();
    bool IsVramWriteActive() const;
    u32  ReadGpuRead();

    // 命令需要几个字（含 opcode）
    static int WordsFor(u32 op);
};

extern Gpu g_gpu;

// 文件静态真 2x (640x480) 内部分辨率 3D 光栅化控制（零新增 struct Gpu 存档字段）
void PsxSetGpuScale(int scale);
int  PsxGetGpuScale();
const u16* PsxGetHiResFb(int& w, int& h);
void PsxSyncHiResTo1x();
void PsxSync1xToHiRes();
