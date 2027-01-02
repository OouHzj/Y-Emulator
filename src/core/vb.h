// ============================================================================
// vb.h —— 自研 Nintendo Virtual Boy（VB · .vb）核心
//
// 架构要点（100% 原创 C++20，零外部模拟核依赖）：
//   · CPU ：NEC V810 32-bit RISC（32 通用寄存器 + EIPC/EIPSW/ECR/PSW/PIR/CHCW 系统寄存器 +
//           Format I–VII 全整数/位串/乘除/FPU-S 指令 + 硬件定时器/VIP 中断）
//   · 图形：VIP（Virtual Image Processor）384×224 双目立体引擎（2048 字符 2bpp 字模 + 14 张 64×64 BG 图 +
//           32 世界 Normal/H-Bias/Affine/OBJ + 1024 精灵 + 视差 GP/MP/JP + 红黑/红青 3D 渲染模式）
//   · 音频：VSU（Virtual Sound Unit）6 通道立体声（4 波形表 + 1 扫频调制 + 1 LFSR 噪声，44.1 kHz）
//   · 存档：64 KB 卡带电池 SRAM + 确定性即时存档
// ============================================================================
#pragma once

#include "../common.h"
#include <string>
#include <vector>

struct VB {
    static constexpr int kScreenW = 384;
    static constexpr int kScreenH = 224;
    static constexpr int kSndRate = 44100;

    // 配色模式：0=经典红黑（默认，按 BRTA/BRTB/BRTC 映射 4 级亮度），1=红青 3D 立体，2=护眼灰度
    enum PaletteMode : u8 {
        PAL_RED_BLACK = 0,
        PAL_ANAGLYPH  = 1,
        PAL_GRAYSCALE = 2,
    };

    // ---- NEC V810 CPU 状态 ----
    struct Cpu {
        u32  r[32]   = {};         // 32 通用寄存器（r[0] 恒为 0）
        u32  sreg[32]= {};         // 系统寄存器（0=EIPC, 1=EIPSW, 2=FEPC, 3=FEPSW, 4=ECR, 5=PSW, 6=PIR, 7=TKCW, 24=CHCW）
        u32  pc      = 0xFFFFFFF0u;
        bool halted  = false;
        u64  cycles  = 0;
    } cpu;

    // ---- VIP（Virtual Image Processor）内存与寄存器 ----
    //   $00000..$3FFFF：256 KB 统一 VIP RAM（包含双目 FB0/FB1、4 组 CHR、14 张 BGMap、32 世界、1024 OAM）
    u8   vipRam[0x40000] = {};
    u16  vipReg[0x40]    = {};     // $0005F800..$0005F87F（步长 2 字节，共 64 个 16 位寄存器）
    u8   eyeL[kScreenW * kScreenH] = {}; // 左目 2-bit 亮度缓存（0..3）
    u8   eyeR[kScreenW * kScreenH] = {}; // 右目 2-bit 亮度缓存（0..3）
    u8   palMode = PAL_RED_BLACK;

    // ---- VSU（6 声道波形表/扫频/噪声）----
    struct VsuCh {
        u8  intl   = 0;            // SxINT
        u8  lrv    = 0;            // SxLRV (hi4=L, lo4=R)
        u16 freq   = 0;            // 11-bit 频率寄存器
        u8  ev0    = 0;            // 初始包络
        u8  ev1    = 0;            // 包络控制 / Ch5 噪声抽头
        u8  ramIdx = 0;            // 波形表号 0..4
        u8  swp    = 0;            // Ch4 扫频控制
        int phase  = 0;            // 32 采样相位索引
        int cnt    = 0;            // 分频计数器
        u8  envVol = 0;            // 当前包络 0..15
        int envCnt = 0;
        u16 lfsr   = 0x7FFFu;      // Ch5 15-bit LFSR
    };
    struct VsuState {
        u8     waveRam[5][32] = {}; // 5 张 32 点 6-bit 波形表
        s8     modRam[32]     = {}; // 32 点调制表
        VsuCh  ch[6]          = {};
        double sampleAcc      = 0.0;
    } vsu;

    // ---- 主内存、硬件定时/手柄、卡带 SRAM ----
    u8   wram[0x10000]  = {};      // $05000000..$0500FFFF 64 KB 主 RAM
    u8   sram[0x10000]  = {};      // $06000000..$0600FFFF 64 KB 电池 SRAM
    u8   hwReg[0x10]    = {};      // $02000000..$0200003C（步长 4 字节）
    u16  timerReload    = 0;
    u16  timerCounter   = 0;
    u32  timerPrescale  = 0;
    u16  padButtons     = 0x0002u; // 16-bit VB 手柄（bit1 恒 1 标识手柄就绪）
    u32  frameCount     = 0;
    bool vipIrqPending  = false;
    bool timIrqPending  = false;

    // ---- 只读 ROM 元数据与电池脏标志（不入即时存档）----
    struct RomMeta {
        u32  romMask    = 0;
        bool sramDirty  = false;
    } romMeta;
    std::vector<u8> rom;
    std::string romPath;
    std::string cartTitle;

    // ---- 输出缓冲（瞬态音频环不入即时存档）----
    u16 fb[kScreenW * kScreenH] = {};
    struct AudioBuf {
        short out[8192 * 2] = {};
        int   rd = 0, wr    = 0;
        u64   total         = 0;
    } audio;

    // ---- 生命周期 ----
    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();

    // ---- 32-bit V810 总线 ----
    u8   Rd8(u32 a);
    u16  Rd16(u32 a);
    u32  Rd32(u32 a);
    void Wr8(u32 a, u8 v);
    void Wr16(u32 a, u16 v);
    void Wr32(u32 a, u32 v);

    // ---- VIP / VSU / 存档 ----
    void RenderVip();
    void CompositeEyes();
    void AudioStep(int cpuCycles);
    bool SerializeState(std::vector<u8>& buf, bool saving);
    bool ExportBattery(std::vector<u8>& out) const;
    bool ImportBattery(const std::vector<u8>& in);
    void ClearBatteryDirty() { romMeta.sramDirty = false; }

private:
    int  StepCpu();
    void StepTimer(int cyc);
    void CheckInterrupts();
    void RaiseException(u32 vectorAddr, u32 code);
    bool EvalCond(int cond) const;
    u32  AddFlags(u32 a, u32 b);
    u32  SubFlags(u32 a, u32 b);
    void SetLogicFlags(u32 v);
    void ExecFpuExt(u16 hw1, u16 hw2);
    void RenderWorld(int worldIdx, int eye);
};

// 全局 Virtual Boy 配色模式接口（0=经典红黑, 1=红青 3D 立体, 2=护眼灰度）
void VbSetPaletteMode(int mode);
int  VbGetPaletteMode();
