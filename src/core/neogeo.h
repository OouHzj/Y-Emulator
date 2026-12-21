// ============================================================================
// neogeo.h —— R1286: NeoGeo MVS/AES 内存映射骨架（阶段 H 第一步）
//
//   **这是脚手架，不是正式核**：
//     · 有内存映射 + 考卷
//     · **没有** 68000 执行（Musashi 是全局状态，需要先做回调路由层）
//     · **没有** LSPC 视频 / YM2610 音源
//   `--neogeo-status` 会把这些缺失逐条列出来。
// ============================================================================
#pragma once
#include "../common.h"
#include <vector>

class NeoGeo {
public:
    // ---- ROM ----
    std::vector<u8> prom;          // P ROM（程序，只读）
    std::vector<u8> promData;      // 备份一份原始（SaveState 用）

    // ---- RAM ----
    u8  workRam[0x10000] = {};     // 64KB，占满 0x100000–0x10FFFF（无镜像）
    u8  vram[0x10000] = {};        // 64KB
    u16 palette[0x1000] = {};      // 4096 色

    // ---- 统计（可观测） ----
    u64 reads = 0, writes = 0;
    u64 romWritesIgnored = 0;      // 写 P ROM 的次数（应被忽略）

    // ---- 加载 ----
    bool LoadProm(const std::vector<u8>& data);

    // ---- 总线 ----
    u8  Rd8(u32 a);
    void Wr8(u32 a, u8 v);
    u16 Rd16(u32 a);
    void Wr16(u32 a, u16 v);

    // ---- 32 位总线（Musashi 需要）----
    u32 Rd32(u32 a);
    void Wr32(u32 a, u32 v);

    // ---- 状态 ----
    int  PromSize() const { return (int)prom.size(); }
    void Reset();

    // ===== R1290: YM2610 ADPCM =====
    std::vector<u8> vrom;          // V ROM（采样数据）
    // ===== R1291: 卡带载入 =====
    std::vector<u8> mrom;          // M ROM（Z80 程序）
    std::vector<u8> srom;          // S ROM（固定层字符）
    enum RomKind { ROM_NONE = 0, ROM_P, ROM_M, ROM_V, ROM_C, ROM_S };
    // 按文件名判 ROM 类型（纯函数，可考卷）
    static RomKind KindForName(const std::string& name);
    // 按文件名取数字后缀（p1 -> 1, p10 -> 10, s1 -> 1）；无数字返回 0
    static int IndexForName(const std::string& name);
    // 载入 zip / 单文件；成功返回 true，失败写 err
    bool LoadCart(const std::string& path, std::string& err);
    u64 cartBytes = 0;             // 载入的 ROM 总字节（可观测）
    // ===== R1292: 接入 yeng 所需 =====
    u16 keymask = 0;               // 当前按键（InputState 的掩码）
    double lastFrameMs = 16.7;     // 上一帧耗时（外壳用）
    // 存档：固定长度头 + RAM/VRAM/调色板（**长度必须精确校验**）
    static const u32 kStateMagic = 0x4E454F47u;   // "NEOG"
    bool SaveState(std::vector<u8>& out) const;
    bool LoadState(const std::vector<u8>& in);
    static u32 StateSize();
    struct AdpcmCh {
        s32 prev = 0;              // 上一样本
        s32 step = 127;            // 步进（手册起始值）
        u32 pos = 0;               // 当前字节位置
        u32 end = 0;               // 结束位置（不含）
        bool playing = false;
        u32 rate = 1;              // B 通道用；A 固定 1
        u32 acc = 0;               // 速率累加器
        u64 samples = 0;           // 已输出样本数（可观测）
    };
    AdpcmCh adpcmA[6];
    AdpcmCh adpcmB;

    // ===== R1293: YM2610 FM（4 通道，独立实现，见 .cpp 头注释）=====
    // R1298: 真实 EG（四阶段）
    enum NeoEgState : u8 { NEG_OFF = 0, NEG_ATTACK = 1, NEG_DECAY1 = 2, NEG_DECAY2 = 3, NEG_RELEASE = 4 };
    struct NeoFmOp {
        u32 phase = 0;
        u8  tl = 0;                // 0 = 最大
        u8  mul = 1;
        u16 egLevel = 1023;        // 当前电平（0..1023）
        u8  egState = NEG_OFF;     // R1298: 阶段
    };
    struct NeoFmCh {
        NeoFmOp op[4];
        u16 fnum = 0x2A0;
        u8  block = 4;
        u8  algo = 7;
        u8  fb = 0;                // R1780: 0xB0..0xB2 bit3-5 自反馈强度 (0..7)
        bool keyOn = false;
        s32 fbLast = 0;
    };
    NeoFmCh fmCh[4];
    u8  fmReg[2][256] = {};        // 寄存器文件（0xB0/0xB4 等需要回读）
    bool panWritten[2][4] = {};   // R1317b: 该通道的 0xB4/0xB5 是否被写过
    u64 fmSamples = 0;             // 累计输出（可观测）

    static const s16* FmSine();
    void FmWriteReg(int part, u8 addr, u8 val);   // 写寄存器并同步到通道
    int  FmChannelOut(int ch) const;
    void FmStepChannel(int ch);
    void FmStepEg(int ch, int op);          // R1298
    void FmEgKeyOn(int ch);                 // R1298
    void FmEgKeyOff(int ch);                // R1298
    s32  FmMix();                                  // 4 通道混合（单声道，向后兼容）
    // R1317: 立体声混音 —— 0xB4/0xB5 的左右位真正参与
    void FmMixStereo(s32& outL, s32& outR);
    // 通道的左右使能（bit7=左 bit6=右，两位都 0 = 静音）
    void FmPan(int ch, bool& left, bool& right) const;

    // ===== R1294: 中断 + BIOS =====
    std::vector<u8> bios;          // BIOS（映射到 0xC00000）
    u8  regVBlank = 0;             // 0x3C0008：bit3 = VBlank 使能
    u8  regTimer  = 0;             // 0x3C000A：bit0-2 = 周期档，bit3 = 使能
    u8  irqPending = 0;            // 挂起的中断级（bit0=VBlank, bit1=Timer）
    u64 irqVblankCount = 0;        // VBlank 触发次数（可观测）
    u64 irqTimerCount = 0;         // Timer 触发次数（可观测）
    u64 irqAckCount = 0;           // 应答次数（可观测）

    bool LoadBios(const std::vector<u8>& data);
    // 每帧调用：按寄存器置挂起位并发出 68K IRQ
    void IrqTick();
    // 读 0x3C000C 清挂起（真机语义）
    void IrqAck();
    static const int kIrqVblank = 1;
    static const int kIrqTimer  = 2;

    bool LoadVrom(const std::vector<u8>& data);
    // 解一个 4 位 nibble（共享算法）；返回新样本
    static s32 AdpcmDecode(s32& prev, s32& step, u8 nibble);
    // 从通道取下一个样本（推进 pos / 按 rate 抽取）；不在播放返回 0
    s32   AdpcmNext(AdpcmCh& c);
    // 6 通道混合
    s32   AdpcmAMix();
    s32   AdpcmBMix();
    u64   adpcmTotal = 0;          // 累计输出（可观测）

    // ===== R1288: LSPC 固定层 =====
    std::vector<u8> crom;          // C ROM（4bpp tile 像素，线性布局）
    u16 fixLine[320 * 256] = {};   // 固定层输出（RGB565）
    u64 renderedFrames = 0;        // 已渲染帧数（可观测）
    bool usingBuiltinPattern = false;   // R1297: 当前画面是内置图案（非游戏画面）
    // VRAM 全空时填内置测试图案（棋盘 + 对角线 + 边框）
    void FillBuiltinPattern();

    bool LoadCrom(const std::vector<u8>& data);
    // R1289: 精灵层（简化布局，见 .cpp 头注释）
    static const int kMaxSprites = 384;        // 属性表容量
    static const int kSpritesPerLine = 96;     // 真机硬件限制
    int  SpriteCount() const;                   // 实际有属性的精灵数（遇到全 0 即止）
    void RenderSprites(u16* out, int w, int h); // 叠加到已有画面（在固定层之上）
    u64  spritesDrawn = 0;                      // 累计绘制数（可观测）
    u64  spritesDropped = 0;                    // 因 96 限制被丢弃的次数（可观测）
    // 渲染固定层 40×32 到 fixLine（320×256）；背景色 = palette[0]
    void RenderFix();
    // 取一个 tile 的一个像素（4bpp）：tileNo 从 0 起，返回 0..15
    u8   FixPixel(int tileNo, int px, int py) const;

    // ===== R1287: 68000（复用 Musashi，经 g_m68kAlt 路由）=====
    void AttachM68k();       // 把 68K 回调切到本核总线；**必须**与 Detach 成对
    void DetachM68k();
    void RunFrame();         // 执行一帧的 68000 周期
    u64  frameCount = 0;     // 已执行帧数（可观测）
    u64  cyclesRun = 0;      // 累计 68K 周期（可观测）
};
