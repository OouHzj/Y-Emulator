// ============================================================================
// pce.h —— ★ 第 101 轮：PCE（PC Engine / TurboGrafx-16）核心（多机种第六核）
//
// CPU = HuC6280A（65C02 子集 + Hudson 扩展）：
//   · 基础 = 6502 表驱动语义（与 NES 核同源思路），65C02 增补：BIT imm/STZ/TRB/TSB/
//     多形态 NOP/JMP (ind,X)
//   · Hudson 扩展：TAM0-7/TMA0-7（MPR 传输）、TST、CLA/CLX/CLY、CSH/SEL（双速
//     7.16/1.79 MHz）、BSR
// MMU：64KB 逻辑空间 = 8 × 8KB 段，MPR0-7 各映射物理 8KB（物理 2MB）
// 内存图（物理）：$000000-0F0000 卡带 ROM/HUCARD、$F80000-FFFFFF RAM 8KB、$FF0000 IO
// 本轮（R101）：CPU + MMR + 考卷（HuC6280 指令差异 + MMR 语义）；VDC 渲染与 PSG 在 R102。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"                // ★ 第 103 轮：金手指流水线（与 NDS/GBA 共用 CheatEngine）
#include <string>
#include <vector>

class PCE {
public:
    // HuC6280 寄存器
    u8 a = 0, x = 0, y = 0, s = 0xFF, p = 0x20;
    u16 pc = 0;
    // ★ 第 129 轮：逐核即时存档（口径见 pce.cpp；ROM 不入档，只校验尺寸）
    bool SerializeState(std::vector<u8>& buf, bool saving);
    u8 mpr[8] = {};                 // MPR0-7（物理 8KB 段号）
    bool speedHigh = true;          // CSH/SEL：true = 7.16MHz
    u8  ioPorts[0x400] = {};        // $FF0000 逻辑（MMR7 常映射 IO 区）
    u64 cyc = 0;                    // 累计 CPU 时钟
    u64 instrCount = 0;
    int frame = 0;

    // 物理内存：卡带 2MB 窗 + 8KB RAM
    std::vector<u8> rom;            // 卡带（HuCard，$000000 起）
    u8  ram[0x2000] = {};           // $F80000（8KB，常映射 MPR1）
    // R846: 电池存挡 SRAM（8KB，HuCard/BRAM 口径）
    u8   sram[0x2000] = {};
    bool PceSaveSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) return false;
        const size_t n = std::fwrite(sram, 1, sizeof(sram), f);
        std::fclose(f);
        return n == sizeof(sram);
    }
    bool PceLoadSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        const size_t n = std::fread(sram, 1, sizeof(sram), f);
        std::fclose(f);
        return n == sizeof(sram);
    }
    static std::string PceSramPathFor(const std::string& romPath) {
        const size_t dot = romPath.find_last_of('.');
        const size_t sep = romPath.find_last_of("/\\");
        if (dot == std::string::npos || (sep != std::string::npos && dot < sep)) return romPath + ".sav";
        return romPath.substr(0, dot) + ".sav";
    }
    bool PceAutoLoadSram(const std::string& romPath) { return PceLoadSram(PceSramPathFor(romPath)); }   // R847
    bool PceSaveSramFor(const std::string& romPath) { return PceSaveSram(PceSramPathFor(romPath)); }
    u8  vram[0x10000] = {};         // ★ 第 102 轮：VDC VRAM 64KB
    u8  vce[0x400] = {};            // ★ 第 125 轮修正：512 色 9bit = 1024 字节（原来只有 0x200，
                                    //   VceColor 里 `(idx & 0x1FF) * 2 + 1` 最高摸到 1023 ⇒ 越界读）
    u16 vdcData = 0;                // ★ 第 125 轮：IO $0002/$0003 的 16 位数据拼装
    u16 vceAddr = 0;                // ★ 第 125 轮：VCE 调色板地址（$0400/$0401）
    u16 vceData = 0;                // ★ 第 125 轮：VCE 颜色数据拼装（$0402/$0403）
    u8  satb[0x100] = {};           // ★ 第 102 轮：SATB（64 精灵 × 4 字节）
    // ★ 第 145 轮：手柄（IO $1000-$17FF；写 bit0=SEL bit1=CLR，读 4 位**低有效**）
    u16 padState = 0;               // KEY_* 掩码（P1）
    u8  joySel = 0;                 // SEL 线（0=方向，1=I/II/Select/Run）
    u8  JoypadRead() const;         // 按当前 SEL 线返回 4 位（低有效，高位恒 1）
    u16 fbPce[256 * 224] = {};      // ★ 第 102 轮：帧缓冲（RGB565）
    // VDC 寄存器（R101 骨架的 ST0/1/2 通路：ioPorts[vr]=0 选号、$02/$03 写数据）
    u16 vdcReg[32] = {};            // VDC 寄存器文件（经 ST0 选号 / ST1 低 / ST2 高）
    int vdcSel = 0;
    u16 vdcWidth = 256, vdcHeight = 224;
    u16 bgX = 0, bgY = 0;           // BG 滚动
    bool bgEnabled = true, sprEnabled = true;
    bool vramWritePending = false;  // VRAM 写自动递增（MAWR $00）

    std::string romPath, title;

    // ---- 金手指（★ 第 103 轮：CheatEngine 复用；码地址 = HuC6280 **逻辑** 16 位地址，经 MMR）----
    // 应用点在 PCE::RunFrame 尾部；适配器 PceCheatMem（pce.cpp）。
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;
    struct PceCheatMem* cheatMem = nullptr;   // 惰性创建（pce.cpp）
    ~PCE();                                   // 释放适配器

    // ================= ★ 第 102c 轮：PSG（6 通道 wavetable，HuC6280 内建）=================
    // 寄存器（IO 页 $0800-080A，物理 $FF0800+）：
    //   $0800 SELECT：D0-1=通道 0-5、D2-3=频率字节选择(0=lo/1=mid/2=hi)
    //   $0801 主幅度：D0=ch4 噪声使能、D1=ch5 噪声使能、D4-7=主音量
    //   $0802 频率数据：写入 SELECT 所选通道的 lo/mid/hi 字节（12bit 有效，周期 = freq+1 PSG时钟）
    //   $0803 通道幅度：D0-4=音量 0-31、D6=左声道、D7=右声道
    //   $0804 噪声控制：D0-4=噪声频率、D5-7=噪声音量
    //   $0809/$080A 通道1 波形表低/高半区（16 字节自动递增）
    // 采样率 = 35795 Hz；idx 步进率 = 1789772.5/(freq+1) Hz（每 32 步一个波形周期）。
    struct PsgCh {
        u16 freq = 0;            // 12bit
        u8  vol = 0;             // $0803 D0-4
        u8  bal = 0;             // D6=左 D7=右
        u8  wave[32] = {};       // 波形表（0-31）
        u16 cnt = 0;             // 相位计数器
        u8  idx = 0;             // 波形索引 0-31
    };
    PsgCh psgCh[6];
    u8 psgSelect = 0;            // $0800
    u8 psgMain = 0xFF;           // $0801
    u8 psgNoise = 0;             // $0804
    // ★ R1358：LFO 真正生效（原来只存不用，是死字段）
    //   $0805 = 频率（bit0-4）、$0806 = 控制（bit0-1 模式、bit7 重载）
    u8 psgLfoF = 0, psgLfoC = 0;
    u32 psgLfoPhase = 0;         // 三角波相位（0..31）
    u32 psgLfoAcc = 0;           // 分频累加器
    int LfoDelta() const;        // 当前 LFO 调制量（−16..+16）
    u8 psgWaveIdx = 0;           // 波形表写指针（$0809/$080A）
    u32 psgNoiseLfsr = 1;        // 噪声 LFSR
    double psgNAcc = 0;          // 噪声分频累加器
    short psgOut[8192 * 2] = {}; // 输出环（立体声对）
    int psgWr = 0, psgRd = 0;
    long psgTotal = 0;           // 累计产样数（诊断/考卷用）
    double psgAccum = 0;         // 降采样累加器
    static const int kPsgRate = 35795;   // 输出采样率（与 MD 同基 3579545/100）

    void PsgWrite(int reg, u8 v);        // reg = $0800+reg（0x00-0x0A）
    void PsgStep(int clocks);            // 推进 PSG 时钟（1789772.5 Hz 基）
    void PsgEmit();                      // 混合当前状态 → 输出环

    // ================= ★ R1364：中断（此前 IRQ 出现次数为 0）=================
    //   $1402 使能：bit0 IRQ1(VDC) / bit1 IRQ2(定时器) / bit2 TIMER
    //   $1403 挂起：bit0/1/2 同上（写 1 清零）
    // ================= ★ R1393：HuC6280 定时器（$0C00/$0C01）=================
    u8  timerReload = 0;            // $0C00 装填值
    u8  timerCounter = 0;           // 当前递减计数
    u8  timerCtrl = 0;              // $0C01：bit0 启动 / bit2 中断使能 / bit7 请求（写 1 清）
    int timerAcc = 0;               // 周期累加（每 1024 CPU 周期递减一次）
    void TimerTick(int cycles);     // ★ 每个指令边界推进

    u8 irqEnable = 0;
    u8 irqPending = 0;
    int vdcStatus = 0;               // bit5 = VBLANK、bit7 = VDC 中断挂起
    void IrqRaise(int bit) { irqPending |= (u8)(1u << bit); }
    void IrqAck(u8 bits) { irqPending &= (u8)~(bits & 7); }
    bool IrqActive() const;   // 实现在 pce.cpp（FI 标志不在头文件可见）
    // 检查并进入中断（在指令边界调用）；返回 true = 进了中断
    bool IrqCheck();

    // ================= ★ R1352：ADPCM（OKI MSM5205 风格 4 位）=================
    //   口径：这是**解码器 + 播放引擎**，不是完整 CD-ROM；数据由考卷/宿主灌入。
    //   输出混进 psgOut 环，PopAudio 语义不变。
    static const int kAdpcmBufSize = 65536;
    u8   adpcmBuf[kAdpcmBufSize] = {};
    int  adpcmLen = 0;            // 有效字节数
    int  adpcmPos = 0;            // 当前字节位置
    int  adpcmNib = 0;            // 0=高半字节 1=低半字节
    int  adpcmAcc = 0;            // 12 位累加器（0..4095，中心 2048）
    int  adpcmStepIdx = 0;        // 步进表索引 0..48
    bool adpcmPlay = false;
    bool adpcmLoop = false;
    bool adpcmHalf = false;       // 半速（每字节只出一个样本）
    int  adpcmVol = 0;            // 0..15
    int  adpcmOut = 0;            // 最近一次解码值（考卷断言用）
    long adpcmDecoded = 0;        // 累计解码样本数

    void AdpcmLoad(const u8* data, int n);   // 灌入缓冲区（考卷/宿主）
    void AdpcmReset();                       // 复位解码器状态
    void AdpcmSetCtrl(u8 v);                 // 控制寄存器
    int  AdpcmDecodeNibble(u8 nib);          // 解一个 4 位样本，返回新电平
    void AdpcmStep();                        // 解码一个样本（含播放推进）


    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunCycles(u64 n);          // 推进 n 个 CPU 时钟
    void RunFrame();                // ≈ 7.16MHz/60（高速档 119472 时钟/帧）
    void VdcWrite(int reg, u16 v);  // ★ 第 102 轮：VDC 寄存器写
    u16  VdcRead(int reg);
    void RenderLine(int y);         // ★ 第 102 轮：VDC 行渲染（BG + SPR）
    void RenderFrame();             // 整帧渲染到 fbPce
    u16  VceColor(int idx) const;   // VCE 调色板 9bit → RGB565

    u8  Rd(u16 a);                  // 逻辑地址（经 MMR）
    void Wr(u16 a, u8 v);
    u16 Rd16(u16 a) { return (u16)(Rd(a) | (Rd((u16)(a + 1)) << 8)); }

    // 考卷
    bool examDone = false;
    u32 examResult[16] = {};
    int examCount = 0;
    static const int kExamBase = 0x1E00;   // 逻辑 $1E00 起的邮箱（R1 映射 RAM 的约定下）
};
