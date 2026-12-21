// ============================================================================
// cps2.h —— R1296: CPS2（Capcom System 2，街机）**骨架**
//
//   **这是脚手架，不是正式核**：
//     · 有加密 ROM 检测 + 解密表校验 + 载入结论
//     · **没有** 68K 执行、QSound、图形层
//   `--cps2-status` 会把这些缺失逐条列出来。
//
//   **明确不做加密破解**：只做"解密后的 ROM 可直接跑"。
//   CPS2 的 68K ROM 用每游戏独有密钥加密（"SUICIDE" 电池），
//   猜密钥不在本项目范围内 —— 与手机端 INTERNET 决策同类的**边界**。
// ============================================================================
#pragma once
#include "../common.h"
#include <string>
#include <vector>

class CPS2 {
public:
    std::vector<u8> rom;          // 68K 程序 ROM（原样）
    bool encrypted = false;       // 载入时判定的结果
    std::string romPath;

    // ---- 载入 ----
    bool LoadRom(const std::vector<u8>& data, std::string& err);

    // ===== R1299: 总线 + 68K =====
    u8  mainRam[0x10000] = {};    // 0x900000 起 64KB
    // ===== R1310: CPS-B 寄存器（0x800100-0x80017F，真实地址）=====
    u8  cpsB[0x80] = {};
    // 层滚动（从 cpsB 解出的便捷访问）
    int CpsScrollX(int layer) const;
    int CpsScrollY(int layer) const;
    u32 CpsLayerBase(int layer) const;
    // R1311: 优先级（0 = 最上，3 = 最下）
    int CpsLayerPriority(int layer) const;
    int CpsSpritePriority() const;
    // R1312: 位定义精确化
    int  CpsScrollMode(int layer) const;    // bit10-15：0=普通，1=行滚动
    int  CpsRowScroll(int layer, int sy) const;   // 该扫描线的额外 X 偏移
    // R1316: 逐行优先级（返回 true = 该行精灵在此层之上）
    bool CpsRowSpriteOnTop(int layer, int sy) const;
    // R1316b: 单扫描线渲染（逐行优先级与整层渲染共用同一套像素逻辑）
    void RenderLayerLine(int layer, int sy);
    void RenderSpritesLine(int sy);
    u64 reads = 0, writes = 0;
    u64 romWritesIgnored = 0;

    u8  Rd8(u32 a);
    void Wr8(u32 a, u8 v);
    u16 Rd16(u32 a);
    void Wr16(u32 a, u16 v);
    u32 Rd32(u32 a);
    void Wr32(u32 a, u32 v);

    void Reset();                 // 清 RAM + 统计 + frameCount（R1297 的教训）

    // ===== R1301: 图形层（三层 + 精灵，独立实现）=====
    u8  gfxRam[0x30000] = {};     // 192KB：调色板/OBJ/层图（简化布局）
    u16 fbCps2[384 * 224] = {};   // 帧缓冲 RGB565
    u16 pal565[0x1000] = {};      // 4096 项（已转 RGB565）
    u64 renderedFrames = 0;
    bool usingBuiltinPattern = false;   // R1307: 当前画面是内置图案（非游戏画面）
    void FillBuiltinPattern();          // gfxRam 全空时用

    void BuildPalette();          // gfxRam 前 0x2000 → pal565
    void RenderFrame();           // 三层 + 精灵
    // 从瓦片取一个像素（4bpp，CPS 的平面打包格式）
    u8   TilePix(int layer, u16 code, int px, int py) const;
    // ===== R1303: QSound（16 通道 ADPCM）=====
    std::vector<u8> qsRom;         // QSound 采样 ROM
    struct QsCh {
        s32 prev = 0;
        s32 step = 127;
        u32 pos = 0;
        u32 end = 0;
        u32 rate = 1;              // 播放速率（1 = 原速）
        u32 acc = 0;
        u8  volL = 0;              // 0..63
        u8  volR = 0;
        bool playing = false;
        u64 samples = 0;
    };
    QsCh qsCh[16];
    u64 qsTotal = 0;

    bool LoadQsRom(const std::vector<u8>& data);
    void QsStart(int ch, u32 pos, u32 len, u32 rate, u8 volL, u8 volR);
    void QsStop(int ch);
    // 取一个通道的下一样本（**复用 NeoGeo::AdpcmDecode**）
    s32 QsNext(QsCh& c);
    // 混合 16 通道，返回 (L, R)
    void QsMix(s32& outL, s32& outR);

    // R1302: 精灵层
    void RenderSprites();

    // ===== R1304: 中断 + 存档 =====
    u16  keymask = 0;             // R1781: 当前按键掩码（接入 SetInput 与 SaveState）
    u8   regVBlank = 0;           // gfxRam[0x2100] 的镜像（bit0 = 使能）
    u8   irqPending = 0;
    u64  irqVblankCount = 0;
    u64  irqAckCount = 0;
    void IrqTick();               // 每帧调用
    void IrqAck();
    static const int kIrqVblank = 1;

    // 存档（固定长度，**精确校验**）
    static const u32 kStateMagic = 0x43505332u;   // "CPS2"
    static u32 StateSize();
    bool SaveState(std::vector<u8>& out) const;
    bool LoadState(const std::vector<u8>& in);
    // R1302d: 精灵瓦片用独立区域 0x20000（与层 1 的 0x10000 分开）
    u8   SpriteTilePix(u16 code, int px, int py) const;
    u64  spritesDrawn = 0;
    u64  spritesDropped = 0;
    static const int kMaxSprites = 256;
    void AttachM68k();            // **必须**与 DetachM68k 成对（g_m68kAlt 是单指针）
    void DetachM68k();
    void RunFrame();
    u64  frameCount = 0;
    u64  cyclesRun = 0;

    // ---- 加密判定（纯函数，可考卷）----
    //   CPS2 加密 ROM 的特征：复位向量指向的地址处**不是合法指令**，
    //   且整段呈现高熵。本实现用两条判据的组合（见 .cpp 注释）。
    static bool IsEncrypted(const std::vector<u8>& data);
    //   解密表校验：给定 16 字节的"已知明文对"（加密值 → 明文值），
    //   检查 table 能否把每个加密值映射到明文。**不生成密钥，只校验。**
    static bool VerifyTable(const u8* table, int tableLen,
                            const u8* enc, const u8* plain, int pairs);
};
